import json
import pathlib
import tempfile
import unittest
from audit_book_project import digest_file
from book_acceptance_report import acceptance
from test_audit_book_project import fixture_png
from test_audit_book_export import make_docx
from test_validate_book_benchmark import report


class AcceptanceTests(unittest.TestCase):
    def test_combined_gate(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            (root/'source.pdf').write_bytes(b'synthetic')
            manifest = {'schema': 1, 'pageCount': 1, 'sha256': digest_file(root/'source.pdf')[0]}
            (root/'book.json').write_text(json.dumps(manifest))
            record = {'index': 0, 'text': 'edited', 'originalText': 'correct', 'reviewed': False}
            (root/'page-000001.json').write_text(json.dumps(record))
            (root/'page-000001.png').write_bytes(fixture_png())
            path = root/'book.docx'
            make_docx(path)
            result = acceptance(root, {'1': 'correct'}, [path], 1, 1, 0, 0, benchmark=report())
            self.assertTrue(result['passed'])
            self.assertNotIn('private content', json.dumps(result))
            self.assertFalse(acceptance(root, {'1': 'correct'}, [path], 200, 1, 0, 0)['passed'])
            self.assertFalse(acceptance(root, {'1': 'wrong'}, [path], 1, 1, 0, 0)['passed'])
            self.assertFalse(acceptance(root, {'1': 'correct'}, [path], 1, 1, 0, 0, require_reviewed=True)['passed'])
            self.assertFalse(acceptance(root, {'1': 'correct'}, [], 1, 1, 0, 0)['passed'])


if __name__ == '__main__':
    unittest.main()
