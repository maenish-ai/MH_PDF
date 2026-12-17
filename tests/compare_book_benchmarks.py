"""Compare accepted reports for the same synthetic fixture and page count."""
import argparse
import json
import pathlib
import sys

from score_book_ocr import load
from validate_book_benchmark import validate, finite


def compare(before, after, pages, max_slowdown=0.20, max_peak_growth=0.20):
    if not finite(max_slowdown) or not finite(max_peak_growth):
        raise ValueError('invalid regression tolerance')
    old, new = validate(before, pages), validate(after, pages)
    checks = {'acceptedReports': old['passed'] and new['passed']}
    deltas = {}
    for key in ('importMs', 'ocrMs', 'exportMs', 'sampledAppPeakWorkingSetBytes'):
        a, b = old[key], new[key]
        if a is None or b is None or a <= 0:
            deltas[key] = None
            checks[key] = False
            continue
        delta = (b-a)/a
        deltas[key] = delta
        checks[key] = delta <= (max_peak_growth if key == 'sampledAppPeakWorkingSetBytes' else max_slowdown)
    for key in ('characterErrorRate', 'wordErrorRate'):
        deltas[key] = new[key] - old[key]
        checks[key] = deltas[key] <= 0
    return {'pages': pages, 'checks': checks, 'deltas': deltas, 'passed': all(checks.values()),
            'comparableHardwareNotVerified': True, 'includesChildProcesses': False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=pathlib.Path)
    parser.add_argument('candidate', type=pathlib.Path)
    parser.add_argument('--pages', type=int, required=True)
    parser.add_argument('--max-slowdown', type=float, default=0.20)
    parser.add_argument('--max-peak-growth', type=float, default=0.20)
    args = parser.parse_args()
    try:
        result = compare(load(args.baseline), load(args.candidate), args.pages, args.max_slowdown, args.max_peak_growth)
    except (OSError, ValueError, OverflowError, RecursionError):
        print('Invalid benchmark comparison', file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    return 0 if result['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
