"""Combine local project, reference OCR and editable export checks into one limited report."""
import argparse
import json
import math
import pathlib
import sys
import xml.etree.ElementTree as ET
import zipfile

from audit_book_project import audit, backup
from audit_book_export import audit_export
from score_book_ocr import load, score
from validate_book_benchmark import validate


def acceptance(project, reference, exports, min_pages, min_coverage, max_cer, max_wer,
               require_reviewed=False, verify_backup=False, benchmark=None):
    if (type(min_pages) is not int or min_pages < 1 or not 0 < min_coverage <= 1
            or not all(math.isfinite(n) and n >= 0 for n in (max_cer, max_wer))):
        raise ValueError('invalid acceptance policy')
    integrity = audit(project)
    accuracy = score(project, reference)
    packages = [audit_export(path) for path in exports]
    kinds = {p['format'] for p in packages}
    checks = {'project': integrity['passed'], 'minimumProjectPages': integrity['pages'] >= min_pages,
              'allPagesExported': integrity['excludedExportPages'] == 0,
              'review': not require_reviewed or integrity['unreviewedPages'] == 0,
              'referenceCoverage': accuracy['referenceCoverage'] >= min_coverage,
              'completeReference': accuracy['missingPages'] == 0 and accuracy['emptyPages'] == 0,
              'cer': accuracy['characterErrorRate'] <= max_cer, 'wer': accuracy['wordErrorRate'] <= max_wer,
              'editablePackages': 'docx' in kinds and all(p['passed'] for p in packages)}
    result = {'checks': checks, 'project': integrity, 'ocr': accuracy, 'exports': packages,
              'scope': 'limited local checks; not final GOAL acceptance or proof of export text equivalence'}
    if verify_backup:
        result['backup'] = backup(project)
        checks['backup'] = result['backup']['passed']
    if benchmark is not None:
        result['benchmark'] = validate(benchmark, 200)
        checks['benchmark'] = result['benchmark']['passed']
    result['passed'] = all(checks.values())
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('project', type=pathlib.Path)
    parser.add_argument('reference', type=pathlib.Path)
    parser.add_argument('--export', type=pathlib.Path, action='append', required=True)
    parser.add_argument('--min-pages', type=int, default=200)
    parser.add_argument('--min-coverage', type=float, required=True)
    parser.add_argument('--max-cer', type=float, required=True)
    parser.add_argument('--max-wer', type=float, required=True)
    parser.add_argument('--require-reviewed', action='store_true')
    parser.add_argument('--verify-backup', action='store_true')
    parser.add_argument('--benchmark', type=pathlib.Path)
    args = parser.parse_args()
    if len(args.export) > 10:
        parser.error('maximum ten exports')
    try:
        result = acceptance(args.project, load(args.reference), args.export, args.min_pages, args.min_coverage,
                            args.max_cer, args.max_wer, args.require_reviewed, args.verify_backup,
                            load(args.benchmark) if args.benchmark else None)
    except (OSError, ValueError, KeyError, RuntimeError, OverflowError, RecursionError, NotImplementedError, ET.ParseError, zipfile.BadZipFile):
        print('Invalid acceptance input or exceeded resource budget', file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    return 0 if result['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
