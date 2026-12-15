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

rels = "{http://schemas.openxmlformats.org/package/2006/relationships}"
ct = "{http://schemas.openxmlformats.org/package/2006/content-types}"
with zipfile.ZipFile(root / "publication.docx") as z:
    assert z.testzip() is None
    doc = ET.fromstring(z.read("word/document.xml"))
    sect = doc.find(".//" + w + "sectPr")
    assert sect.find(w + "headerReference") is not None and sect.find(w + "footerReference") is not None
    num = sect.find(w + "pgNumType")
    assert num.get(w + "start") == "7" and num.get(w + "fmt") == "upperRoman"
    header = ET.fromstring(z.read("word/header1.xml"))
    footer = ET.fromstring(z.read("word/footer1.xml"))
    assert "Book & header" in "".join(header.itertext())
    assert header.find(".//" + w + "jc").get(w + "val") == "right"
    assert footer.find(".//" + w + "jc").get(w + "val") == "left"
    assert footer.find(".//" + w + "fldSimple").get(w + "instr").strip() == "PAGE"
    targets = {x.get("Target") for x in ET.fromstring(z.read("word/_rels/document.xml.rels")).iter(rels + "Relationship")}
    assert {"header1.xml", "footer1.xml"} <= targets
    parts = {x.get("PartName") for x in ET.fromstring(z.read("[Content_Types].xml")).iter(ct + "Override")}
    assert {"/word/header1.xml", "/word/footer1.xml"} <= parts
published = ET.parse(root / "publication.html").getroot()
assert published.get("lang") == "ar" and published.get("dir") == "rtl"
nav = published.find(".//" + xhtml + "nav")
assert nav is not None and nav.get("id") == "contents"
ids = {e.get("id") for e in published.iter() if e.get("id")}
assert all(a.get("href")[1:] in ids for a in nav.iter(xhtml + "a"))
assert any(p.get("class") == "source-page" for p in published.iter(xhtml + "p"))
with zipfile.ZipFile(root / "publication.epub") as z:
    package = ET.fromstring(z.read("OEBPS/package.opf"))
    assert package.find(".//" + dc + "language").text == "ar"
    assert package.find(".//{http://www.idpf.org/2007/opf}spine").get("page-progression-direction") == "rtl"
    assert ET.fromstring(z.read("OEBPS/book.xhtml")).get("lang") == "ar"
print("PASS publication headers, page fields, linked contents, source labels, language and direction")

# Verify real editable table appearance properties in the generated packages.
with zipfile.ZipFile(root / "editable.docx") as z:
    tree = ET.fromstring(z.read("word/document.xml"))
    table = tree.find(".//" + w + "tbl")
    assert table.find(".//" + w + "tblW").get(w + "w") == "4000"
    assert table.find(".//" + w + "tblBorders/" + w + "top").get(w + "sz") == "8"
    assert table.find(".//" + w + "tblBorders/" + w + "top").get(w + "color") == "445566"
    first_cell = table.find(".//" + w + "tc")
    assert first_cell.find(".//" + w + "shd").get(w + "fill") == "DCEEFF"
    assert first_cell.find(".//" + w + "vAlign").get(w + "val") == "center"
    assert first_cell.find(".//" + w + "sz").get(w + "val") == "26"
    assert first_cell.find(".//" + w + "color").get(w + "val") == "123456"
    assert first_cell.find(".//" + w + "jc").get(w + "val") == "center"
html_table = ET.parse(root / "editable.html").getroot().find(".//" + xhtml + "table")
assert "width:80%" in html_table.get("style")
html_cell = html_table.find(".//" + xhtml + "th")
for css in ("background-color:#DCEEFF", "font-size:13pt", "color:#123456", "vertical-align:middle", "text-align:center"):
    assert css in html_cell.get("style")
print("PASS editable table width, cell font, alignment, colors and borders")

# Inline emphasis must be a genuine editable run, not an image or whole-paragraph style.
with zipfile.ZipFile(root / "inline.docx") as z:
    doc = ET.fromstring(z.read("word/document.xml"))
    run = next(r for r in doc.iter(w + "r") if "".join(r.itertext()) == "beta")
    assert run.find(".//" + w + "b") is not None and run.find(".//" + w + "u") is not None
    assert "Alpha beta gamma" in "".join(doc.itertext())
for name in ("inline.html", "inline.epub"):
    if name.endswith(".epub"):
        with zipfile.ZipFile(root / name) as z:
            book = ET.fromstring(z.read("OEBPS/book.xhtml"))
    else:
        book = ET.parse(root / name).getroot()
    span = next(s for s in book.iter(xhtml + "span") if s.text == "beta")
    assert "font-weight:bold" in span.get("style") and "underline" in span.get("style")
    assert "Alpha beta gamma" in "".join(book.itertext())
with zipfile.ZipFile(root / "inline.odt") as z:
    book = ET.fromstring(z.read("content.xml"))
    assert "Alpha beta gamma" in "".join(book.itertext())
