"""Local, text-free OCR accuracy report for explicitly transcribed source pages."""
import argparse
import json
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
    with path.open(encoding="utf-8-sig") as stream:
        return json.load(stream, object_pairs_hook=unique)


def normalize(text):
    if not isinstance(text, str) or len(text) > MAX_TEXT:
        raise ValueError("invalid or oversized transcription")
    value = " ".join(unicodedata.normalize("NFKC", text).casefold().split())
    if len(value) > MAX_TEXT:
        raise ValueError("oversized normalized transcription")
    return value


def distance(a, b):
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
    if type(count) is not int or not 1 <= count <= 100000 or manifest.get("schema") != 1:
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
        work += len(expected) * len(actual) + len(words) * len(actual.split())
        if work > MAX_TOTAL_WORK:
            raise ValueError("evaluation exceeds aggregate work budget; use a smaller sample")
        row = {"page": page, "missing": missing, "empty": not actual,
               "characters": len(expected), "words": len(words),
               "characterErrors": distance(expected, actual),
               "wordErrors": distance(words, actual.split())}
        rows.append(row)
    totals = {key: sum(row[key] for row in rows) for key in
              ("characters", "words", "characterErrors", "wordErrors")}
    return {"normalization": "NFKC, casefold, whitespace collapse; Unicode code points",
            "projectPages": count, "referencePages": len(rows),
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
    args = parser.parse_args()
    for threshold in (args.max_cer, args.max_wer):
        if threshold is not None and not 0 <= threshold <= 1:
            parser.error("threshold must be between zero and one")
    try:
        report = score(args.project, load(args.reference))
    except (OSError, ValueError, UnicodeError, RecursionError):
        print("Invalid evaluation input or exceeded resource budget", file=sys.stderr)
        return 2
    passed = (not report["missingPages"] and not report["emptyPages"]
              and (args.max_cer is None or report["characterErrorRate"] <= args.max_cer)
              and (args.max_wer is None or report["wordErrorRate"] <= args.max_wer))
    report["passed"] = bool(passed)
    print(json.dumps(report, indent=2))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
