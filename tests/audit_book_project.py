"""Read-only local checks for book source, page records and backup checksums."""
import argparse
import hashlib
import json
import pathlib
import re
import struct
import sys
import unicodedata
import zlib

from score_book_ocr import load

MAX_FILE = 8 * 1024**3
MAX_BACKUP = 32 * 1024**3
DIGEST = re.compile(r'[a-f0-9]{64}')
VERSION = re.compile(r'source-[a-f0-9-]{36}\.pdf')


def safe_file(root, name):
    parts = name.split('/')
    reserved = {'con', 'prn', 'aux', 'nul', *(f'com{n}' for n in range(1, 10)),
                *(f'lpt{n}' for n in range(1, 10)), 'com¹', 'com²', 'com³', 'lpt¹', 'lpt²', 'lpt³'}
    if any(not p or p in ('.', '..') or p.endswith(('.', ' ')) or
           p.split('.')[0].casefold() in reserved or
           any(ord(c) < 32 or ord(c) == 127 or c in '\\:<>|?*"' for c in p) for p in parts):
        raise ValueError('invalid relative path')
    path = root
    for index, part in enumerate(parts):
        path = path / part
        if path.is_symlink() or (index < len(parts)-1 and not path.is_dir()):
            raise ValueError('invalid path component')
    if not path.is_file():
        raise ValueError('missing regular file')
    return path


def digest_file(path, limit=MAX_FILE):
    size = path.stat().st_size
    if not 0 < size <= limit:
        raise ValueError('invalid file size')
    digest = hashlib.sha256()
    total = 0
    with path.open('rb') as stream:
        while chunk := stream.read(1024**2):
            total += len(chunk)
            if total > size:
                raise ValueError('file grew during read')
            digest.update(chunk)
    if total != size:
        raise ValueError('file size changed')
    return digest.hexdigest(), total


def manifest(root):
    if root.is_symlink() or not root.is_dir():
        raise ValueError('invalid project folder')
    data = load(safe_file(root, 'book.json'))
    if not isinstance(data, dict) or type(data.get('schema')) is not int or data['schema'] != 1:
        raise ValueError('invalid manifest')
    count = data.get('pageCount')
    if type(count) is not int or not 1 <= count <= 100000:
        raise ValueError('invalid page count')
    order = data.get('exportPageOrder', list(range(count)))
    if (not isinstance(order, list) or not 1 <= len(order) <= count or
            any(type(n) is not int or not 0 <= n < count for n in order) or len(set(order)) != len(order)):
        raise ValueError('invalid export order')
    return data, count, order


def source_ok(root, data):
    name = data.get('sourceVersion', 'source.pdf')
    expected = data.get('sha256')
    if (not isinstance(name, str) or (not VERSION.fullmatch(name) if 'sourceVersion' in data else name != 'source.pdf') or
            not isinstance(expected, str) or not DIGEST.fullmatch(expected)):
        return False
    try:
        return digest_file(safe_file(root, name))[0] == expected
    except (OSError, ValueError):
        return False


def png_header_ok(path):
    # Validate bounded PNG container integrity, not decoded pixel content.
    if not 45 <= path.stat().st_size <= 256 * 1024**2:
        return False
    with path.open('rb') as stream:
        if stream.read(8) != b'\x89PNG\r\n\x1a\n':
            return False
        remaining = path.stat().st_size - 8
        first, image_data = True, False
        chunks = 0
        while remaining >= 12 and chunks < 100000:
            header = stream.read(8)
            if len(header) != 8:
                return False
            length, kind = struct.unpack('>I4s', header)
            if length > remaining - 12 or (first and (kind != b'IHDR' or length != 13)):
                return False
            if not first and kind == b'IHDR':
                return False
            crc = zlib.crc32(kind)
            if first:
                data = stream.read(length)
                if len(data) != 13:
                    return False
                width, height = struct.unpack('>II', data[:8])
                if not (width and height and width * height <= 64000000):
                    return False
                crc = zlib.crc32(data, crc)
            else:
                left = length
                while left:
                    data = stream.read(min(left, 1024**2))
                    if not data:
                        return False
                    left -= len(data)
                    crc = zlib.crc32(data, crc)
            saved = stream.read(4)
            if len(saved) != 4 or struct.unpack('>I', saved)[0] != crc:
                return False
            remaining -= length + 12
            chunks += 1
            first = False
            if kind == b'IDAT' and length:
                image_data = True
            if kind == b'IEND':
                return length == 0 and image_data and remaining == 0 and not stream.read(1)
    return False


def audit(root):
    data, count, order = manifest(root)
    counts = dict(missing=0, invalid=0, valid=0, reviewed=0, missingPreview=0, missingProcessed=0)
    issues = []
    review = []
    def issue(page, kind):
        counts[kind] += 1
        if len(issues) < 500:
            issues.append({'page': page, 'kind': kind})
    for page in range(1, count+1):
        prefix = f'page-{page:06d}'
        record = root / (prefix + '.json')
        if not record.exists() and not record.is_symlink():
            issue(page, 'missing')
            continue
        try:
            value = load(safe_file(root, prefix + '.json'))
            if (not isinstance(value, dict) or type(value.get('index')) is not int or
                    value['index'] != page-1 or not isinstance(value.get('text'), str)):
                raise ValueError('invalid record')
        except (OSError, ValueError, UnicodeError, RecursionError):
            issue(page, 'invalid')
            continue
        counts['valid'] += 1
        counts['reviewed'] += value.get('reviewed') is True
        if value.get('reviewed') is not True and len(review) < 500:
            review.append(page)
        processed = value.get('processedFile', '')
        pattern = re.escape(prefix) + r'\.processed-[a-f0-9-]{36}\.png'
        previews = [(prefix + '.png', 'missingPreview')]
        legacy = root / (prefix + '.clean.png')
        if processed == '':
            if legacy.exists() or legacy.is_symlink():
                previews.append((legacy.name, 'missingProcessed'))
        else:
            previews.append((processed, 'missingProcessed'))
        for name, kind in previews:
            try:
                if not isinstance(name, str) or (kind == 'missingProcessed' and
                        name != prefix + '.clean.png' and not re.fullmatch(pattern, name)):
                    raise ValueError('invalid preview name')
                if not png_header_ok(safe_file(root, name)):
                    raise ValueError('invalid PNG container')
            except (OSError, ValueError):
                issue(page, kind)
    source = source_ok(root, data)
    return {'sourceDigestMatches': source, 'pages': count, 'exportPages': len(order),
            'counts': counts, 'unreviewedPages': counts['valid'] - counts['reviewed'],
            'reviewQueue': review, 'reviewQueueTruncated': counts['valid'] - counts['reviewed'] > len(review),
            'excludedExportPages': count - len(order), 'issues': issues, 'issuesTruncated': sum(counts[k] for k in
                ('missing', 'invalid', 'missingPreview', 'missingProcessed')) > len(issues),
            'passed': source and not any(counts[k] for k in ('missing', 'invalid', 'missingPreview', 'missingProcessed'))}


def backup_inventory(root, data, count):
    """Reconstruct the active project inventory, excluding stale exports and versions."""
    names = set()
    def add(name, optional=False):
        path = root / name
        if optional and not path.exists() and not path.is_symlink():
            return False
        safe_file(root, name)
        if name in names or len(names) >= 30000:
            raise ValueError('invalid inventory')
        names.add(name)
        return True
    add('book.json')
    source = data.get('sourceVersion', 'source.pdf')
    if not isinstance(source, str) or ('sourceVersion' in data and not VERSION.fullmatch(source)):
        raise ValueError('invalid retained source')
    add(source)
    add('dictionary.json', optional=True)
    for page in range(1, count+1):
        prefix = f'page-{page:06d}'
        has_record = add(prefix + '.json', optional=True)
        add(prefix + '.png', optional=True)
        if not has_record:
            continue
        record = load(safe_file(root, prefix + '.json'))
        if not isinstance(record, dict) or type(record.get('index')) is not int or record['index'] != page-1:
            raise ValueError('invalid page identity')
        processed = record.get('processedFile', '')
        if processed == '':
            add(prefix + '.clean.png', optional=True)
        elif isinstance(processed, str) and re.fullmatch(re.escape(prefix) + r'\.processed-[a-f0-9-]{36}\.png', processed):
            add(processed)
        else:
            raise ValueError('invalid processed image name')
    def photos(base):
        index = base + '/index.json'
        add(index)
        value = load(safe_file(root, index))
        entries = value.get('photos') if isinstance(value, dict) else None
        if not isinstance(entries, list) or not 1 <= len(entries) <= 10000:
            raise ValueError('invalid photo index')
        for n, entry in enumerate(entries, 1):
            name = entry.get('file') if isinstance(entry, dict) else None
            if not isinstance(name, str) or not re.fullmatch(f'photo-{n:06d}\\.[a-z0-9]{{1,8}}', name):
                raise ValueError('invalid indexed photo')
            add(base + '/' + name)
    original = root / 'originals'
    if original.exists() or original.is_symlink() or data.get('retainedPhotos') is True or 'photoIndexSha256' in data:
        photos('originals')
    batches = data.get('appendedPhotoBatches', [])
    if not isinstance(batches, list) or len(batches) > 10000:
        raise ValueError('invalid appended batches')
    for batch in batches:
        folder = batch.get('folder') if isinstance(batch, dict) else None
        if not isinstance(folder, str) or not re.fullmatch(r'photos-[A-Za-z0-9]{6}', folder):
            raise ValueError('invalid appended folder')
        photos(folder + '/originals')
    return names


def backup(root):
    data, count, _ = manifest(root)
    inventory = backup_inventory(root, data, count)
    index = load(safe_file(root, 'backup-index.json'))
    if not isinstance(index, dict) or type(index.get('schema')) is not int or index['schema'] != 1:
        raise ValueError('invalid backup index')
    files, expected_bytes = index.get('files'), index.get('bytes')
    if (not isinstance(files, dict) or not 1 <= len(files) <= 30000 or 'book.json' not in files or
            type(expected_bytes) is not int or not 0 < expected_bytes <= MAX_BACKUP):
        raise ValueError('invalid backup inventory')
    missing = len(inventory - files.keys())
    unexpected = len(files.keys() - inventory)
    total, bad = 0, 0
    seen = set()
    for name, expected in files.items():
        key = unicodedata.normalize('NFC', name).casefold()
        if key in seen or key == 'backup-index.json' or not isinstance(expected, str) or not DIGEST.fullmatch(expected):
            raise ValueError('invalid backup entry')
        seen.add(key)
        try:
            actual, size = digest_file(safe_file(root, name), min(MAX_FILE, expected_bytes-total))
            total += size
            bad += actual != expected
        except (OSError, ValueError):
            bad += 1
    return {'indexedFiles': len(files), 'verifiedBytes': total, 'badFiles': bad,
            'missingIndexedFiles': missing, 'unexpectedIndexedFiles': unexpected,
            'passed': bad == 0 and total == expected_bytes and not missing and not unexpected}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('project', type=pathlib.Path)
    parser.add_argument('--backup', action='store_true')
    parser.add_argument('--require-reviewed', action='store_true')
    parser.add_argument('--require-all-exported', action='store_true')
    args = parser.parse_args()
    try:
        result = audit(args.project)
        result['policyChecks'] = {
            'review': not args.require_reviewed or result['unreviewedPages'] == 0,
            'exportCoverage': not args.require_all_exported or result['excludedExportPages'] == 0,
        }
        result['passed'] = result['passed'] and all(result['policyChecks'].values())
        if args.backup:
            result['backup'] = backup(args.project)
            result['passed'] = result['passed'] and result['backup']['passed']
    except (OSError, ValueError, UnicodeError, RecursionError):
        print('Invalid audit input or resource limit exceeded', file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    return 0 if result['passed'] else 1


if __name__ == '__main__':
    sys.exit(main())
