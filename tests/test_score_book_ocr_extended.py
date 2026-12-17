"""Regression tests for OCR accuracy resource and acceptance gates."""
import itertools
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from score_book_ocr import distance, distance_trimmed, load, normalize, score


class ExtendedScoreTests(unittest.TestCase):
    def test_trim_preserves_exact_distance(self):
        samples = [''.join(x) for n in range(5) for x in itertools.product('ab', repeat=n)]
        for left in samples:
            for right in samples:
                self.assertEqual(distance(left, right), distance_trimmed(left, right))
        self.assertEqual(distance('a' * 15000 + 'x', 'a' * 15000 + 'y'), 1)
        self.assertEqual(distance(['a', 'b', 'c'], ['a', 'x', 'c']), 1)
        with self.assertRaises(ValueError):
            distance('a' * 6000, 'b' * 6000)

    def test_bounded_json_and_unicode(self):
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / 'input.json'
            for value in ('{"a":NaN}', '{"a":Infinity}', '{"a":-Infinity}', '{"a":1,"a":2}'):
                path.write_text(value, encoding='utf-8')
                with self.assertRaises(ValueError):
                    load(path)
            path.write_bytes(b'{} ' * 10)
            with patch('score_book_ocr.MAX_JSON', 10):
                with self.assertRaises(ValueError):
                    load(path)
            path.write_bytes(b'\xef\xbb\xbf{"a":1}')
            self.assertEqual(load(path), {'a': 1})
        with self.assertRaises(ValueError):
            normalize('\ud800')
        self.assertEqual(normalize('مرحبا WORLD'), 'مرحبا world')

    def test_coverage_and_cli_gates(self):
        with tempfile.TemporaryDirectory() as folder:
            project = pathlib.Path(folder)
            def write(name, data):
                (project / name).write_text(json.dumps(data), encoding='utf-8')
            write('book.json', {'schema': True, 'pageCount': 4})
            with self.assertRaises(ValueError):
                score(project, {'1': 'a'})
            write('book.json', {'schema': 1, 'pageCount': 4})
            write('page-000001.json', {'index': 0, 'originalText': 'a' * 100, 'text': 'private edit'})
            write('page-000002.json', {'index': 1, 'originalText': 'xxxx'})
            reference = {'1': 'a' * 100, '2': 'z'}
            write('reference.json', reference)
            report = score(project, reference)
            self.assertEqual(report['referenceCoverage'], 0.5)
            self.assertEqual(report['worstPageCharacterErrorRate'], 4)
            self.assertEqual(report['worstPageWordErrorRate'], 1)
            self.assertLess(report['characterErrorRate'], 0.05)
            def cli(*flags):
                return subprocess.run([sys.executable, str(pathlib.Path(__file__).with_name('score_book_ocr.py')),
                                       str(project), str(project / 'reference.json'), *flags],
                                      capture_output=True, text=True, check=False)
            for flags, gate in [(('--min-reference-pages', '3'), 'minimumReferencePages'),
                                (('--min-reference-coverage', '0.75'), 'minimumReferenceCoverage'),
                                (('--max-page-cer', '1'), 'maximumPageCER'),
                                (('--max-page-wer', '0.5'), 'maximumPageWER')]:
                result = cli(*flags)
                self.assertEqual(result.returncode, 1)
                self.assertFalse(json.loads(result.stdout)['checks'][gate])
            good = cli('--max-cer', '0.05', '--max-page-cer', '4', '--min-reference-pages', '2')
            self.assertEqual(good.returncode, 0, good.stderr)
            self.assertNotIn('private edit', good.stdout)
            self.assertNotIn(str(project), good.stdout)
            for flags in (('--max-cer', 'nan'), ('--max-page-cer', 'inf'), ('--min-reference-coverage', '-1')):
                self.assertEqual(cli(*flags).returncode, 2)


if __name__ == '__main__':
    unittest.main()
