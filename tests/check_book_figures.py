"""Validate independently embedded illustrations, not rasterized document pages."""
import base64
import pathlib
import sys
import xml.etree.ElementTree as ET
import zipfile

root = pathlib.Path(sys.argv[1])
png_magic = b"\x89PNG\r\n\x1a\n"
with zipfile.ZipFile(root / "illustrated.docx") as z:
    assert z.testzip() is None
    assert z.read("word/media/figure-1.png").startswith(png_magic)
    xml = ET.fromstring(z.read("word/document.xml"))
    w = "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}"
    assert len(list(xml.iter(w + "drawing"))) == 1
    assert "MaenPDF edited text" in "".join(xml.itertext())
    rel = ET.fromstring(z.read("word/_rels/document.xml.rels"))
    assert any(x.get("Target") == "media/figure-1.png" for x in rel)
xhtml = "{http://www.w3.org/1999/xhtml}"
html = ET.parse(root / "illustrated.html").getroot()
img = html.find(".//" + xhtml + "img")
assert base64.b64decode(img.get("src").split(",", 1)[1]).startswith(png_magic)
with zipfile.ZipFile(root / "illustrated.epub") as z:
    assert z.testzip() is None
    assert z.read("OEBPS/figure-1.png").startswith(png_magic)
    assert ET.fromstring(z.read("OEBPS/book.xhtml")).find(".//" + xhtml + "img").get("src") == "figure-1.png"
    opf = ET.fromstring(z.read("OEBPS/package.opf"))
    assert any(x.get("href") == "figure-1.png" for x in opf.iter())
with zipfile.ZipFile(root / "illustrated.odt") as z:
    assert z.testzip() is None
    xml = ET.fromstring(z.read("content.xml"))
    assert list(xml.iter("{urn:oasis:names:tc:opendocument:xmlns:drawing:1.0}image"))
with zipfile.ZipFile(root / "flow.docx") as z:
    doc = ET.fromstring(z.read("word/document.xml"))
    assert not any(b.get(w + "type") == "page" for b in doc.iter(w + "br"))
    assert list(doc.iter(w + "t"))
flow_html = ET.parse(root / "flow.html").getroot()
assert "break-before:page" not in flow_html.find(".//" + xhtml + "style").text
assert "\f" not in (root / "flow.txt").read_text(encoding="utf-8")
print("PASS standalone figure packaging and continuous flow")
