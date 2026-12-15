"""Verify generated export packages, content and editable table cells."""
import pathlib
import sys
import xml.etree.ElementTree as ET
import zipfile

root = pathlib.Path(sys.argv[1])
edited = "MaenPDF edited text"
xhtml = "{http://www.w3.org/1999/xhtml}"
w = "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}"
with zipfile.ZipFile(root / "editable.docx") as docx:
    document = ET.fromstring(docx.read("word/document.xml"))
    paragraph = next(p for p in document.iter(w + "p") if edited in "".join(p.itertext()))
    assert paragraph.find(".//" + w + "b") is not None
    assert paragraph.find(".//" + w + "i") is not None
    assert paragraph.find(".//" + w + "u") is not None
    assert paragraph.find(".//" + w + "sz").attrib[w + "val"] == "36"
    assert paragraph.find(".//" + w + "jc").attrib[w + "val"] == "center"
    assert paragraph.find(".//" + w + "color").attrib[w + "val"] == "174EA6"
    spacing = paragraph.find(".//" + w + "spacing").attrib
    assert spacing[w + "line"] == "360" and spacing[w + "lineRule"] == "auto"
    assert spacing[w + "after"] == "240" and spacing[w + "before"] == "120"
    ppr = paragraph.find(w + "pPr")
    assert ppr.find(w + "bidi") is not None
    assert ppr.find(w + "keepLines") is not None
    assert ppr.find(w + "pageBreakBefore") is not None
    indent = ppr.find(w + "ind").attrib
    assert indent[w + "left"] == "160" and indent[w + "right"] == "200" and indent[w + "hanging"] == "80"
    rpr = paragraph.find(".//" + w + "rPr")
    assert rpr.find(w + "strike") is not None
    assert rpr.find(w + "shd").get(w + "fill") == "FFF59D"
    assert rpr.find(w + "spacing").get(w + "val") == "20"
    table = document.find(".//" + w + "tbl")
    assert table.find(".//" + w + "tblHeader") is not None
    assert table.find(".//" + w + "bidiVisual") is not None
    assert table.find(".//" + w + "tblBorders/" + w + "top").get(w + "val") == "nil"
    assert table.find(".//" + w + "tblCellMar/" + w + "left").get(w + "w") == "100"
dc = "{http://purl.org/dc/elements/1.1/}"
with zipfile.ZipFile(root / "editable.docx") as z:
    core = ET.fromstring(z.read("docProps/core.xml"))
    assert core.find(dc + "title").text == "MaenPDF & test book"
    assert core.find(dc + "creator").text == "Test author"
    assert core.find(dc + "subject").text == "Test subject"
with zipfile.ZipFile(root / "clean-print.docx") as z:
    clean = ET.fromstring(z.read("word/document.xml"))
    pg = clean.find(".//" + w + "pgSz")
    assert int(pg.get(w + "w")) > int(pg.get(w + "h"))
    assert pg.get(w + "orient") == "landscape"
    assert clean.find(".//" + w + "shd") is None
html = ET.parse(root / "editable.html").getroot()
assert html.find(".//" + xhtml + "title").text == "MaenPDF & test book"
assert edited in "".join(html.itertext())
assert len(list(html.iter(xhtml + "td"))) == 2
assert len(list(html.iter(xhtml + "th"))) == 2
table = html.find(".//" + xhtml + "table")
assert table.get("dir") == "rtl" and "margin-left:auto" in table.get("style")
assert table.find(".//" + xhtml + "th").get("scope") == "col"
assert "border:none" in table.find(".//" + xhtml + "td").get("style")
assert "padding:5pt" in table.find(".//" + xhtml + "td").get("style")
styled = next(p for p in html.iter(xhtml + "p") if edited in "".join(p.itertext()))
assert "font-size:18pt" in styled.attrib["style"]
assert "text-align:center" in styled.attrib["style"]
assert "line-height:150%" in styled.attrib["style"]
assert "margin-bottom:12pt" in styled.attrib["style"]
assert styled.attrib["dir"] == "rtl"
for token in ["margin-top:6pt", "margin-left:8pt", "margin-right:10pt", "text-indent:-4pt",
              "line-through", "background-color:#FFF59D", "break-inside:avoid", "break-before:page", "letter-spacing:1pt"]:
    assert token in styled.attrib["style"], token
with zipfile.ZipFile(root / "editable.epub") as epub:
    assert epub.testzip() is None
    assert epub.infolist()[0].filename == "mimetype"
    assert epub.infolist()[0].compress_type == zipfile.ZIP_STORED
    assert epub.read("mimetype") == b"application/epub+zip"
    for name in ["META-INF/container.xml", "OEBPS/package.opf", "OEBPS/nav.xhtml"]:
        ET.fromstring(epub.read(name))
    metadata = ET.fromstring(epub.read("OEBPS/package.opf"))
    assert metadata.find(".//" + dc + "title").text == "MaenPDF & test book"
    assert metadata.find(".//" + dc + "creator").text == "Test author"
    book = ET.fromstring(epub.read("OEBPS/book.xhtml"))
    assert edited in "".join(book.itertext())
    assert len(list(book.iter(xhtml + "td"))) == 2
    assert len(list(book.iter(xhtml + "th"))) == 2
with zipfile.ZipFile(root / "editable.odt") as odt:
    assert odt.testzip() is None
    assert odt.read("mimetype") == b"application/vnd.oasis.opendocument.text"
    content = ET.fromstring(odt.read("content.xml"))
    assert edited in "".join(content.itertext())
    assert len(list(content.iter("{urn:oasis:names:tc:opendocument:xmlns:table:1.0}table-cell"))) == 4
with zipfile.ZipFile(root / "new-regions.docx") as z:
    doc = ET.fromstring(z.read("word/document.xml"))
    heading = next(p for p in doc.iter(w + "p") if "Inserted paragraph" in "".join(p.itertext()))
    assert heading.find(".//" + w + "pStyle").get(w + "val") == "Heading1"
    assert heading.find(".//" + w + "outlineLvl").get(w + "val") == "0"
    styles = ET.fromstring(z.read("word/styles.xml"))
    assert len(list(styles.iter(w + "style"))) == 6
with zipfile.ZipFile(root / "new-regions.epub") as z:
    book = ET.fromstring(z.read("OEBPS/book.xhtml"))
    nav = ET.fromstring(z.read("OEBPS/nav.xhtml"))
    heading = next(h for h in book.iter(xhtml + "h1") if h.text == "Inserted paragraph")
    assert any(a.get("href") == "book.xhtml#" + heading.get("id") and a.text == "Inserted paragraph"
               for a in nav.iter(xhtml + "a"))
print("PASS HTML/EPUB/ODT export contents, editable tables and heading navigation")

# Image archives contain only ordered, actual PNG files, not document metadata.
for archive in ("ordered-images.zip", "mono-images.zip"):
    with zipfile.ZipFile(root / archive) as z:
        assert z.namelist() == ["page-000001.png"]
        assert z.testzip() is None
        assert z.read("page-000001.png").startswith(b"\x89PNG\r\n\x1a\n")
