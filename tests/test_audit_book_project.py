import hashlib
import json
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from audit_book_project import audit, backup, safe_file, digest_file, png_header_ok


def fixture_png():
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 1, 1, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(b'\x00\xff\x00\x00')) + chunk(b'IEND', b''))


class AuditTests(unittest.TestCase):
    def test_png_container(self):
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / 'page.png'
            data = fixture_png()
            path.write_bytes(data)
            self.assertTrue(png_header_ok(path))
            for bad in (data[:-1], data + b'x', data[:45] + bytes([data[45] ^ 1]) + data[46:]):
                path.write_bytes(bad)
                self.assertFalse(png_header_ok(path))

    def test_project_and_backup(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            def write(name, data):
                (root / name).write_text(json.dumps(data), encoding='utf-8')
            (root / 'source.pdf').write_bytes(b'synthetic source')
            data = {'schema': 1, 'pageCount': 2, 'sha256': digest_file(root/'source.pdf')[0]}
            write('book.json', data)
            self.assertEqual(audit(root)['counts']['missing'], 2)
            header = fixture_png()
            for n in (1, 2):
                prefix = f'page-{n:06d}'
                write(prefix+'.json', {'index': n-1, 'text': 'private', 'reviewed': n==1})
                for ext in ('.png', '.clean.png'):
                    (root/(prefix+ext)).write_bytes(header)
            self.assertTrue(audit(root)['passed'])
            self.assertEqual(audit(root)['counts']['reviewed'], 1)
            self.assertEqual(audit(root)['reviewQueue'], [2])
            data['exportPageOrder'] = [0]
            write('book.json', data)
            cli = [sys.executable, str(pathlib.Path(__file__).with_name('audit_book_project.py')), str(root)]
            result = subprocess.run(cli + ['--require-reviewed', '--require-all-exported'], capture_output=True, text=True)
            self.assertEqual(result.returncode, 1)
            self.assertEqual(json.loads(result.stdout)['policyChecks'], {'review': False, 'exportCoverage': False})
            del data['exportPageOrder']
            write('book.json', data)
            self.assertNotIn('private', json.dumps(audit(root)))
            (root/'page-000001.clean.png').unlink()
            write('page-000001.json', {'index': 0, 'text': 'private', 'reviewed': True, 'processedFile': ''})
            self.assertTrue(audit(root)['passed'])
            data['sourceVersion'] = 'source.pdf'
            write('book.json', data)
            self.assertFalse(audit(root)['sourceDigestMatches'])
            del data['sourceVersion']
            data['exportPageOrder'] = [1, 1]
            write('book.json', data)
            with self.assertRaises(ValueError):
                audit(root)
            del data['exportPageOrder']
            write('book.json', data)
            files = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in root.iterdir()}
            write('backup-index.json', {'schema': 1, 'files': files, 'bytes': sum((root/n).stat().st_size for n in files)})
            self.assertTrue(backup(root)['passed'])
            removed = files.pop('source.pdf')
            write('backup-index.json', {'schema': 1, 'files': files, 'bytes': sum((root/n).stat().st_size for n in files)})
            self.assertEqual(backup(root)['missingIndexedFiles'], 1)
            self.assertFalse(backup(root)['passed'])
            files['source.pdf'] = removed
            write('backup-index.json', {'schema': 1, 'files': files, 'bytes': sum((root/n).stat().st_size for n in files)})
            (root/'page-000001.png').write_bytes(b'broken')
            self.assertFalse(audit(root)['passed'])
            self.assertFalse(backup(root)['passed'])
            (root/'source.pdf').write_bytes(b'changed')
            self.assertFalse(audit(root)['sourceDigestMatches'])
            for name in ('../source.pdf', '/source.pdf', 'a\\b', 'a:source.pdf', 'source.pdf.', 'CON.txt', 'sub/LPT1.png', 'bad\x7f.png'):
                with self.assertRaises(ValueError):
                    safe_file(root, name)
            with self.assertRaises(ValueError):
                digest_file(root/'source.pdf', 1)

    def test_invalid_record_and_processed_path(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            (root/'book.json').write_text('{"schema":1,"pageCount":1}')
            path = root/'page-000001.json'
            path.write_text('{"index":true,"text":"x"}')
            self.assertEqual(audit(root)['counts']['invalid'], 1)
            path.write_text('{"index":0,"text":"x","processedFile":"../x"}')
            self.assertEqual(audit(root)['counts']['missingProcessed'], 1)


if __name__ == '__main__':
    unittest.main()
