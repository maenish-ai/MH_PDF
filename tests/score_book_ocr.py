"""Local, text-free OCR accuracy report for explicitly transcribed source pages."""
import argparse
import json
import math
import pathlib
import sys
import unicodedata

MAX_JSON = 32 * 1024 * 1024
MAX_TEXT = 16000
MAX_WORK = 25_000_000
MAX_TOTAL_WORK = 100_000_000


def load(path):
    if path.is_symlink() or not path.is_file() or path.stat().st_size > MAX_JSON:
        raise ValueError("invalid or oversized JSON input")
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError("duplicate JSON key")
            result[key] = value
        return result
    def reject_constant(_value):
        raise ValueError("non-finite JSON number")
    with path.open("rb") as stream:
        data = stream.read(MAX_JSON + 1)
    if len(data) > MAX_JSON:
        raise ValueError("oversized JSON input")
    return json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique,
                      parse_constant=reject_constant)


def normalize(text):
    if not isinstance(text, str) or len(text) > MAX_TEXT:
        raise ValueError("invalid or oversized transcription")
    if any(0xD800 <= ord(char) <= 0xDFFF for char in text):
        raise ValueError("invalid Unicode transcription")
    value = " ".join(unicodedata.normalize("NFKC", text).casefold().split())
    if len(value) > MAX_TEXT:
        raise ValueError("oversized normalized transcription")
    return value


def trim_equal_edges(a, b):
    """Remove identical edges without changing Levenshtein distance."""
    prefix = 0
    limit = min(len(a), len(b))
    while prefix < limit and a[prefix] == b[prefix]:
        prefix += 1
    suffix = 0
    while suffix < limit - prefix and a[len(a) - 1 - suffix] == b[len(b) - 1 - suffix]:
        suffix += 1
    return a[prefix:len(a) - suffix], b[prefix:len(b) - suffix]


def distance(a, b):
    a, b = trim_equal_edges(a, b)
    return distance_trimmed(a, b)


def distance_trimmed(a, b):
    if not a or not b:
        return max(len(a), len(b))
    if len(a) * len(b) > MAX_WORK:
        raise ValueError("comparison exceeds work budget; use shorter pages")
    if len(b) > len(a):
        a, b = b, a
    previous = list(range(len(b) + 1))
    for i, left in enumerate(a, 1):
        current = [i]
        for j, right in enumerate(b, 1):
            current.append(min(previous[j] + 1, current[-1] + 1,
                               previous[j-1] + (left != right)))
        previous = current
    return previous[-1]


def score(project, reference):
    if project.is_symlink() or not project.is_dir():
        raise ValueError("invalid project directory")
    manifest = load(project / "book.json")
    count = manifest.get("pageCount") if isinstance(manifest, dict) else None
    if (type(count) is not int or not 1 <= count <= 100000
            or type(manifest.get("schema")) is not int or manifest["schema"] != 1):
        raise ValueError("invalid project manifest")
    if not isinstance(reference, dict) or not 1 <= len(reference) <= min(count, 1000):
        raise ValueError("reference must map 1-based source pages to transcriptions")
    rows = []
    work = 0
    if manifest.get("languages") == "embedded":
        raise ValueError("manual/existing-text project is not OCR evidence")
    for key, truth in reference.items():
        if not isinstance(key, str) or not key.isascii() or not key.isdecimal() or len(key) > 6:
            raise ValueError("invalid reference page")
        page = int(key)
        if str(page) != key or not 1 <= page <= count:
            raise ValueError("reference page outside manifest")
        expected = normalize(truth)
        if not expected:
            raise ValueError("empty reference transcription")
        path = project / f"page-{page:06d}.json"
        missing = not path.exists() and not path.is_symlink()
        if missing:
            actual = ""
        else:
            record = load(path)
            if (not isinstance(record, dict) or type(record.get("index")) is not int
                    or record["index"] != page - 1 or "originalText" not in record):
                raise ValueError("invalid OCR record identity or missing originalText")
            if record.get("textSource") == "embedded":
                raise ValueError("existing PDF text is not OCR evidence")
            actual = normalize(record["originalText"])
        words = expected.split()
        chars_a, chars_b = trim_equal_edges(expected, actual)
        words_a, words_b = trim_equal_edges(words, actual.split())
        work += len(chars_a) * len(chars_b) + len(words_a) * len(words_b)
        if work > MAX_TOTAL_WORK:
            raise ValueError("evaluation exceeds aggregate work budget; use a smaller sample")
        row = {"page": page, "missing": missing, "empty": not actual,
               "characters": len(expected), "words": len(words),
               "characterErrors": distance_trimmed(chars_a, chars_b),
               "wordErrors": distance_trimmed(words_a, words_b)}
        row["characterErrorRate"] = row["characterErrors"] / row["characters"]
        row["wordErrorRate"] = row["wordErrors"] / row["words"]
        rows.append(row)
    totals = {key: sum(row[key] for row in rows) for key in
              ("characters", "words", "characterErrors", "wordErrors")}
    return {"normalization": "NFKC, casefold, whitespace collapse; Unicode code points",
            "projectPages": count, "referencePages": len(rows),
            "referenceCoverage": len(rows) / count,
            "worstPageCharacterErrorRate": max(row["characterErrorRate"] for row in rows),
            "worstPageWordErrorRate": max(row["wordErrorRate"] for row in rows),
            "missingPages": sum(row["missing"] for row in rows),
            "emptyPages": sum(row["empty"] for row in rows),
            "characterErrorRate": totals["characterErrors"] / totals["characters"],
            "wordErrorRate": totals["wordErrors"] / totals["words"],
            "totals": totals, "pages": sorted(rows, key=lambda row: row["page"])}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=pathlib.Path)
    parser.add_argument("reference", type=pathlib.Path)
    parser.add_argument("--max-cer", type=float)
    parser.add_argument("--max-wer", type=float)
    parser.add_argument("--max-page-cer", type=float)
    parser.add_argument("--max-page-wer", type=float)
    parser.add_argument("--min-reference-pages", type=int, default=1)
    parser.add_argument("--min-reference-coverage", type=float, default=0)
    args = parser.parse_args()
    for threshold in (args.max_cer, args.max_wer, args.max_page_cer, args.max_page_wer):
        if threshold is not None and (not math.isfinite(threshold) or threshold < 0):
            parser.error("error threshold must be finite and nonnegative")
    if not 1 <= args.min_reference_pages <= 1000:
        parser.error("minimum reference pages must be between 1 and 1000")
    if not 0 <= args.min_reference_coverage <= 1:
        parser.error("minimum reference coverage must be between zero and one")
    try:
        report = score(args.project, load(args.reference))
    except (OSError, ValueError, UnicodeError, RecursionError):
        print("Invalid evaluation input or exceeded resource budget", file=sys.stderr)
        return 2
    checks = {
        "completeSample": not report["missingPages"] and not report["emptyPages"],
        "minimumReferencePages": report["referencePages"] >= args.min_reference_pages,
        "minimumReferenceCoverage": report["referenceCoverage"] >= args.min_reference_coverage,
        "maximumCER": args.max_cer is None or report["characterErrorRate"] <= args.max_cer,
        "maximumWER": args.max_wer is None or report["wordErrorRate"] <= args.max_wer,
        "maximumPageCER": args.max_page_cer is None or report["worstPageCharacterErrorRate"] <= args.max_page_cer,
        "maximumPageWER": args.max_page_wer is None or report["worstPageWordErrorRate"] <= args.max_page_wer,
    }
    report["checks"] = checks
    passed = all(checks.values())
    report["passed"] = passed
    print(json.dumps(report, indent=2))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
