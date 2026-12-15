"""Compare local OCR projects against the same explicit reference, without printing text."""
import argparse
import json
import pathlib
import re
import sys

from score_book_ocr import load, score


def identity(project):
    if project.is_symlink() or not project.is_dir():
        raise ValueError('invalid project directory')
    manifest = load(project / 'book.json')
    if not isinstance(manifest, dict):
        raise ValueError('invalid project manifest')
    digest = manifest.get('sha256')
    count = manifest.get('pageCount')
    if (not isinstance(digest, str) or not re.fullmatch('[0-9a-f]{64}', digest)
            or type(count) is not int or not 1 <= count <= 100000):
        raise ValueError('missing recorded source identity')
    return digest, count


def compare(baseline, candidate, reference):
    if baseline.resolve() == candidate.resolve() or identity(baseline) != identity(candidate):
        raise ValueError('projects must be distinct and record the same source identity')
    before, after = score(baseline, reference), score(candidate, reference)
    rows = []
    for left, right in zip(before['pages'], after['pages']):
        if left['page'] != right['page'] or left['characters'] != right['characters'] or left['words'] != right['words']:
            raise ValueError('reference mismatch')
        rows.append({'page': left['page'],
                     'characterErrorDelta': right['characterErrors'] - left['characterErrors'],
                     'wordErrorDelta': right['wordErrors'] - left['wordErrors'],
                     'baselineMissingOrEmpty': left['missing'] or left['empty'],
                     'candidateMissingOrEmpty': right['missing'] or right['empty']})
    def tally(key):
        return {'improved': sum(row[key] < 0 for row in rows),
                'unchanged': sum(row[key] == 0 for row in rows),
                'regressed': sum(row[key] > 0 for row in rows)}
    complete = not any(row['baselineMissingOrEmpty'] or row['candidateMissingOrEmpty'] for row in rows)
    return {'identityBasis': 'matching recorded source SHA-256 and page count; source bytes not independently verified',
            'referencePages': before['referencePages'], 'referenceCoverage': before['referenceCoverage'],
            'completeSample': complete,
            'characterErrorRateDelta': after['characterErrorRate'] - before['characterErrorRate'],
            'wordErrorRateDelta': after['wordErrorRate'] - before['wordErrorRate'],
            'characterPages': tally('characterErrorDelta'), 'wordPages': tally('wordErrorDelta'),
            'baseline': before, 'candidate': after, 'pages': rows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=pathlib.Path)
    parser.add_argument('candidate', type=pathlib.Path)
    parser.add_argument('reference', type=pathlib.Path)
    parser.add_argument('--no-page-regressions', action='store_true')
    args = parser.parse_args()
    try:
        report = compare(args.baseline, args.candidate, load(args.reference))
    except (OSError, ValueError, UnicodeError, RecursionError, RuntimeError):
        print('Invalid comparison input or exceeded resource budget', file=sys.stderr)
        return 2
    # Compare integer totals to avoid rounding changing the gate.
    old, new = report['baseline']['totals'], report['candidate']['totals']
    report['passed'] = (report['completeSample'] and new['characterErrors'] <= old['characterErrors']
                        and new['wordErrors'] <= old['wordErrors']
                        and (not args.no_page_regressions or not (report['characterPages']['regressed']
                                                                or report['wordPages']['regressed'])))
    print(json.dumps(report, indent=2))
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
