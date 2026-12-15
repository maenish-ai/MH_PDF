"""Validate synthetic book benchmark evidence without claiming device-wide memory use."""
import argparse
import json
import math
import pathlib
import sys

from score_book_ocr import load

FIXTURE = 'repeated synthetic bilingual photograph'


def finite(value, minimum=0):
    return type(value) in (int, float) and math.isfinite(value) and value >= minimum


def validate(data, pages, max_peak=None, max_ocr_ms=None):
    if not isinstance(data, dict) or data.get('fixture') != FIXTURE or type(pages) is not int or not 2 <= pages <= 1000:
        raise ValueError('invalid benchmark identity')
    for key in ('requestedPages', 'recognizedPages', 'bilingualPages', 'checkpointPages'):
        if type(data.get(key)) is not int or not 0 <= data[key] <= 1000:
            raise ValueError('invalid page counts')
    for key in ('characterErrorRate', 'wordErrorRate', 'importMs', 'ocrMs', 'exportMs'):
        if not finite(data.get(key)):
            raise ValueError('invalid benchmark metric')
    peak = data.get('sampledAppPeakWorkingSetBytes')
    if peak is not None and (type(peak) is not int or peak <= 0 or data.get('memoryScope') != 'MaenPDF process only; excludes child OCR processes'):
        raise ValueError('invalid sampled memory evidence')
    if not isinstance(data.get('passed'), bool) or not isinstance(data.get('checkpointEditPreserved'), bool):
        raise ValueError('invalid benchmark flags')
    checks = {'pageCount': data['requestedPages'] == pages == data['recognizedPages'] == data['bilingualPages'],
              'checkpoint': data['checkpointPages'] == min(10, pages//2) and data['checkpointEditPreserved'],
              'cer': data['characterErrorRate'] <= 0.30, 'wer': data['wordErrorRate'] <= 0.50,
              'nativePassed': data['passed'],
              'memoryBudget': max_peak is None or (peak is not None and peak <= max_peak),
              'ocrTimeBudget': max_ocr_ms is None or data['ocrMs'] <= max_ocr_ms}
    return {'fixture': FIXTURE, 'pages': pages, 'checks': checks, 'passed': all(checks.values()),
            'sampledAppPeakWorkingSetBytes': peak, 'includesChildProcesses': False,
            'characterErrorRate': data['characterErrorRate'], 'wordErrorRate': data['wordErrorRate'],
            'importMs': data['importMs'], 'ocrMs': data['ocrMs'], 'exportMs': data['exportMs']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=pathlib.Path)
    parser.add_argument('--pages', required=True, type=int)
    parser.add_argument('--max-peak-bytes', type=int)
    parser.add_argument('--max-ocr-ms', type=int)
    args = parser.parse_args()
    if any(v is not None and v <= 0 for v in (args.max_peak_bytes, args.max_ocr_ms)):
        parser.error('budgets must be positive')
    try:
        result = validate(load(args.report), args.pages, args.max_peak_bytes, args.max_ocr_ms)
    except (OSError, ValueError, OverflowError, RecursionError):
        print('Invalid benchmark evidence', file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    return 0 if result['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
