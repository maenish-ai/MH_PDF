"""Synthetic regression checks for the independent OCR scoring tool."""
import json
import pathlib
import tempfile
import unittest
from score_book_ocr import distance, load, normalize, score


class ScoreTests(unittest.TestCase):
    def test_distance(self):
        self.assertEqual(distance("kitten", "sitting"), 3)
        self.assertEqual(distance("", "abc"), 3)
        self.assertEqual(distance(["a"], ["a", "b"]), 1)

    def test_normalization(self):
        self.assertEqual(normalize("مرحبا  WORLD"), "مرحبا world")
        self.assertNotEqual(normalize("عَلَم"), normalize("علم"))

    def test_project(self):
        with tempfile.TemporaryDirectory() as directory:
            project = pathlib.Path(directory)
            def write(name, data):
                (project / name).write_text(json.dumps(data), encoding="utf-8")
            write("book.json", {"schema": 1, "pageCount": 3})
            write("page-000001.json", {"index": 0, "originalText": "مرحبا  WORLD", "text": "edited"})
            write("page-000002.json", {"index": 1, "originalText": "cat"})
            report = score(project, {"1": "مرحبا world", "2": "bat", "3": "abc"})
            self.assertEqual(report["missingPages"], 1)
            self.assertEqual(report["totals"]["characterErrors"], 4)
            self.assertEqual(report["totals"]["wordErrors"], 2)
            self.assertEqual(score(project, {"1": "مرحبا world"})["characterErrorRate"], 0)
            write("page-000002.json", {"index": 1, "originalText": "cat", "textSource": "embedded"})
            with self.assertRaises(ValueError):
                score(project, {"2": "cat"})
            write("page-000002.json", {"index": 1, "originalText": "cat"})
            write("book.json", {"schema": 1, "pageCount": 3, "languages": "embedded"})
            with self.assertRaises(ValueError):
                score(project, {"1": "مرحبا world"})
            write("book.json", {"schema": 1, "pageCount": 3})
            for invalid in ({"01": "x"}, {"4": "x"}, {"1": ""}):
                with self.assertRaises(ValueError):
                    score(project, invalid)
            write("page-000002.json", {"index": 0, "originalText": "cat"})
            with self.assertRaises(ValueError):
                score(project, {"2": "cat"})
            (project / "duplicate.json").write_text('{"1":"a","1":"b"}', encoding="utf-8")
            with self.assertRaises(ValueError):
                load(project / "duplicate.json")


if __name__ == "__main__":
    unittest.main()
