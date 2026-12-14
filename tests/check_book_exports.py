"""Verify generated export packages, content and editable table cells."""
import pathlib
import sys
import xml.etree.ElementTree as ET
import zipfile

root = pathlib.Path(sys.argv[1])
edited = "MaenPDF edited text"
xhtml = "{http://www.w3.org/1999/xhtml}"
html = ET.parse(root / "editable.html").getroot()
assert edited in "".join(html.itertext())
assert len(list(html.iter(xhtml + "td"))) == 4
with zipfile.ZipFile(root / "editable.epub") as epub:
    assert epub.testzip() is None
    assert epub.infolist()[0].filename == "mimetype"
    assert epub.infolist()[0].compress_type == zipfile.ZIP_STORED
    assert epub.read("mimetype") == b"application/epub+zip"
    for name in ["META-INF/container.xml", "OEBPS/package.opf", "OEBPS/nav.xhtml"]:
        ET.fromstring(epub.read(name))
    book = ET.fromstring(epub.read("OEBPS/book.xhtml"))
    assert edited in "".join(book.itertext())
    assert len(list(book.iter(xhtml + "td"))) == 4
with zipfile.ZipFile(root / "editable.odt") as odt:
    assert odt.testzip() is None
    assert odt.read("mimetype") == b"application/vnd.oasis.opendocument.text"
    content = ET.fromstring(odt.read("content.xml"))
    assert edited in "".join(content.itertext())
    assert len(list(content.iter("{urn:oasis:names:tc:opendocument:xmlns:table:1.0}table-cell"))) == 4
print("PASS HTML/EPUB/ODT export contents and editable tables")
