import pathlib
import tempfile
import unittest
import zipfile
from audit_book_export import audit_export, FORMATS, MIME


def make_docx(path, text='private content', extra=None):
    with zipfile.ZipFile(path, 'w') as z:
        for name in FORMATS['.docx'][3]:
            z.writestr(name, '<root/>')
        z.writestr('word/document.xml', '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body><w:p><w:r><w:t>' + text + '</w:t></w:r></w:p></w:body></w:document>')
        if extra:
            z.writestr(extra, 'unsafe')


class ExportTests(unittest.TestCase):
    def test_formats_and_rejections(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            path = root/'book.docx'
            make_docx(path)
            result = audit_export(path)
            self.assertTrue(result['passed'])
            self.assertEqual(result['editableTextCharacters'], 15)
            self.assertNotIn('private content', str(result))
            make_docx(path, '')
            self.assertFalse(audit_export(path)['passed'])
            make_docx(path, extra='../x')
            with self.assertRaises(ValueError):
                audit_export(path)
            make_docx(path, extra='WORD/DOCUMENT.XML')
            with self.assertRaises(ValueError):
                audit_export(path)
            for kind, body in [('.epub', '<html xmlns="http://www.w3.org/1999/xhtml"><body><p>مرحبا</p><table><tr><td>1</td><th>2</th></tr></table></body></html>'),
                               ('.odt', '<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"><text:p>مرحبا</text:p></office:document-content>')]:
                path = root/('book'+kind)
                with zipfile.ZipFile(path, 'w') as z:
                    z.writestr('mimetype', MIME[kind])
                    for name in FORMATS[kind][3]:
                        z.writestr(name, '<root/>')
                    z.writestr(FORMATS[kind][0], body)
                self.assertTrue(audit_export(path)['passed'])
                if kind == '.epub':
                    self.assertEqual(audit_export(path)['tableCells'], 2)


if __name__ == '__main__':
    unittest.main()
