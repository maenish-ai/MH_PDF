"""Local structural checks for editable book exports; no extraction or private text output."""
import argparse
import json
import pathlib
import re
import stat
import sys
import unicodedata
import xml.etree.ElementTree as ET
import zipfile

MAX_PACKAGE = 512 * 1024**2
MAX_XML = 32 * 1024**2
FORMATS = {
    '.docx': ('word/document.xml', '{http://schemas.openxmlformats.org/wordprocessingml/2006/main}t',
              '{http://schemas.openxmlformats.org/wordprocessingml/2006/main}tc', ('[Content_Types].xml', '_rels/.rels')),
    '.odt': ('content.xml', '{urn:oasis:names:tc:opendocument:xmlns:text:1.0}p',
             '{urn:oasis:names:tc:opendocument:xmlns:table:1.0}table-cell', ('META-INF/manifest.xml',)),
    '.epub': ('OEBPS/book.xhtml', '{http://www.w3.org/1999/xhtml}p', '{http://www.w3.org/1999/xhtml}td',
              ('META-INF/container.xml', 'OEBPS/package.opf', 'OEBPS/nav.xhtml')),
}
MIME = {'.odt': b'application/vnd.oasis.opendocument.text', '.epub': b'application/epub+zip'}


def xml_part(package, name):
    entry = package.getinfo(name)
    if not 0 < entry.file_size <= MAX_XML:
        raise ValueError('invalid XML size')
    with package.open(entry) as stream:
        raw = stream.read(MAX_XML + 1)
    if len(raw) != entry.file_size or b'\x00' in raw or re.search(br'<!\s*(?:DOCTYPE|ENTITY)', raw, re.I):
        raise ValueError('unsupported XML declaration')
    return ET.fromstring(raw)


def audit_export(path):
    kind = path.suffix.lower()
    if kind not in FORMATS or path.is_symlink() or not path.is_file() or not 0 < path.stat().st_size <= MAX_PACKAGE:
        raise ValueError('unsupported or oversized export')
    content, text_tag, cell_tag, required = FORMATS[kind]
    with zipfile.ZipFile(path) as package:
        entries = package.infolist()
        if not 1 <= len(entries) <= 10000 or sum(e.file_size for e in entries) > MAX_PACKAGE:
            raise ValueError('invalid package inventory')
        names = set()
        for entry in entries:
            name = entry.filename
            parts = name.rstrip('/').split('/')
            key = unicodedata.normalize('NFC', name.rstrip('/')).casefold()
            if (key in names or any(not p or p in ('.', '..') or '\\' in p or ':' in p for p in parts)
                    or stat.S_ISLNK(entry.external_attr >> 16) or entry.flag_bits & 1):
                raise ValueError('unsafe package entry')
            names.add(key)
            if not entry.is_dir():
                with package.open(entry) as stream:
                    count = 0
                    while chunk := stream.read(1024**2):
                        count += len(chunk)
                        if count > entry.file_size:
                            raise ValueError('entry exceeds advertised size')
                    if count != entry.file_size:
                        raise ValueError('incomplete entry')
        mime_ok = True
        if kind in MIME:
            mime_ok = (entries[0].filename == 'mimetype' and entries[0].compress_type == zipfile.ZIP_STORED
                       and entries[0].file_size == len(MIME[kind]) and package.read('mimetype') == MIME[kind])
        for name in required:
            xml_part(package, name)
        tree = xml_part(package, content)
        if kind == '.docx':
            text = sum(len((element.text or '').strip()) for element in tree.iter(text_tag))
        elif kind == '.epub':
            body = tree.find('.//{http://www.w3.org/1999/xhtml}body')
            text = sum(len(t.strip()) for t in body.itertext()) if body is not None else 0
        else:
            text = sum(len(''.join(element.itertext()).strip()) for tag in (text_tag, '{urn:oasis:names:tc:opendocument:xmlns:text:1.0}h') for element in tree.iter(tag))
        cells = sum(1 for _ in tree.iter(cell_tag))
        if kind == '.epub':
            cells += sum(1 for _ in tree.iter('{http://www.w3.org/1999/xhtml}th'))
        return {'format': kind[1:], 'entries': len(entries), 'editableTextCharacters': text,
                'tableCells': cells, 'mimeValid': mime_ok, 'passed': mime_ok and text > 0}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('export', type=pathlib.Path)
    args = parser.parse_args()
    try:
        result = audit_export(args.export)
    except (OSError, ValueError, KeyError, RuntimeError, NotImplementedError, ET.ParseError, zipfile.BadZipFile):
        print('Invalid or unsupported export package', file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    return 0 if result['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
