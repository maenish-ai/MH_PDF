"""Synthetic paired OCR comparison tests."""
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

from compare_book_ocr import compare


class CompareTests(unittest.TestCase):
    def test_pairing_and_regressions(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            old, new = root / 'old', root / 'new'
            old.mkdir()
            new.mkdir()
            def write(project, name, value):
                (project / name).write_text(json.dumps(value), encoding='utf-8')
            def manifest(project, digest='a' * 64):
                write(project, 'book.json', {'schema': 1, 'pageCount': 2, 'sha256': digest})
            def page(project, number, value):
                write(project, f'page-{number:06d}.json', {'index': number - 1, 'originalText': value})
            manifest(old)
            manifest(new)
            page(old, 1, 'wrong sentence')
            page(old, 2, 'مرحبا')
            page(new, 1, 'correct sentence')
            page(new, 2, 'مرحباا')
            reference = {'1': 'correct sentence', '2': 'مرحبا'}
            write(root, 'reference.json', reference)
            report = compare(old, new, reference)
            self.assertTrue(report['completeSample'])
            self.assertEqual(report['characterPages'], {'improved': 1, 'unchanged': 0, 'regressed': 1})
            self.assertLess(report['characterErrorRateDelta'], 0)
            def cli(*flags):
                return subprocess.run([sys.executable, str(pathlib.Path(__file__).with_name('compare_book_ocr.py')),
                                       str(old), str(new), str(root / 'reference.json'), *flags],
                                      capture_output=True, text=True, check=False)
            good = cli()
            self.assertEqual(good.returncode, 0, good.stderr)
            self.assertNotIn('correct sentence', good.stdout)
            self.assertNotIn(str(root), good.stdout)
            self.assertEqual(cli('--no-page-regressions').returncode, 1)
            (new / 'page-000002.json').unlink()
            self.assertFalse(compare(old, new, reference)['completeSample'])
            self.assertEqual(cli().returncode, 1)
            manifest(new, 'b' * 64)
            self.assertEqual(cli().returncode, 2)
            with self.assertRaises(ValueError):
                compare(old, old, reference)


if __name__ == '__main__':
    unittest.main()
