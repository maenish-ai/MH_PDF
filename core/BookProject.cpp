#include "BookProject.h"
#include "BookLayout.h"
#include <QCryptographicHash>
#include <QByteArrayView>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <QPdfWriter>
#include <QPdfDocument>
#include <QPageSize>
#include <QPageLayout>
#include <QTextDocument>
#include <QTextDocumentWriter>
#include <QRegularExpression>
#include <QUuid>
#include <QTextCursor>
#include <QTextBlockFormat>
#include <QTextTable>
#include <QTextTableFormat>
#include <QTextCharFormat>
#include <QTextImageFormat>
#include <QImageReader>
#include <QColor>
#include <QTransform>
#include <QPolygonF>
#include <QLineF>
#include <QBuffer>
#include <QDateTime>
#include <QSet>
#include <QUrl>
#include <QXmlStreamWriter>
#include <QVector>
#include <QPainter>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr qint64 maxPageBytes = 32 * 1024 * 1024;
constexpr qint64 maxBookText = 64 * 1024 * 1024;
struct ExportFigure { QByteArray png; QSize pixels; };
bool figureRect(const QJsonArray &values, QRectF &rect) {
    if (values.size() != 4) return false;
    for (const QJsonValue &value : values)
        if (!value.isDouble() || !std::isfinite(value.toDouble())) return false;
    const double x = values.at(0).toDouble(), y = values.at(1).toDouble();
    const double w = values.at(2).toDouble(), h = values.at(3).toDouble();
    if (x < 0 || y < 0 || w < 0.01 || h < 0.01 || x + w > 1.000001 || y + h > 1.000001) return false;
    rect = QRectF(x, y, w, h);
    return true;
}
QString figureName(int index) { return QStringLiteral("figure-%1.png").arg(index + 1); }
struct ExportSettings {
    int first = 1;
    int last = 1;
    QSizeF paperMm{210, 297};
    double margin = 18;
    bool monochrome = false;
    bool pageBreaks = true;
    bool cleanEdition = false;
    bool requireReviewed = false;
    QString title = QStringLiteral("MaenPDF book");
    QString author, subject;
    bool runningHeader=false, pageNumbers=false, contents=false, sourceLabels=false, omitMargins=false;
    int pageStart=1;
    QString numberFormat=QStringLiteral("decimal"), headerAlign=QStringLiteral("center"), footerAlign=QStringLiteral("center");
    QString headerText, readingDirection=QStringLiteral("auto"), documentLanguage=QStringLiteral("auto"), languageTag=QStringLiteral("und");
    QList<int> sourcePages;
};
bool validBookMetadata(const QJsonObject &metadata) {
    for (auto it=metadata.begin(); it!=metadata.end(); ++it) {
        const QString key=it.key();
        if (key!=QStringLiteral("title") && key!=QStringLiteral("author") && key!=QStringLiteral("subject")) return false;
        if (!it.value().isString()) return false;
        const QString value=it.value().toString();
        if (value.size()>(key==QStringLiteral("subject")?512:160)) return false;
        for (QChar c:value)
            if (c.unicode()<32 || c.unicode()==0xfffe || c.unicode()==0xffff) return false;
    }
    return true;
}
bool parseExportSettings(const QVariantMap &options, int count, ExportSettings &settings) {
    const QJsonObject values=QJsonObject::fromVariantMap(options);
    for (const QString &key:{QStringLiteral("first"),QStringLiteral("last"),QStringLiteral("pageStart")}) {
        if (!values.contains(key)) continue;
        const QJsonValue v=values.value(key);
        if (!v.isDouble() || v.toDouble()!=v.toInt()) return false;
    }
    for (const QString &key:{QStringLiteral("monochrome"),QStringLiteral("pageBreaks"),QStringLiteral("cleanEdition"),
        QStringLiteral("runningHeader"),QStringLiteral("pageNumbers"),QStringLiteral("contents"),QStringLiteral("sourceLabels"),
        QStringLiteral("omitMargins"),QStringLiteral("processedImages"),QStringLiteral("requireReviewed")})
        if (values.contains(key) && !values.value(key).isBool()) return false;
    settings.requireReviewed=values.value(QStringLiteral("requireReviewed")).toBool();
    bool okFirst = false, okLast = false, okMargin = false;
    settings.first = options.value(QStringLiteral("first"), 1).toInt(&okFirst);
    settings.last = options.value(QStringLiteral("last"), count).toInt(&okLast);
    settings.margin = options.value(QStringLiteral("margin"), 18).toDouble(&okMargin);
    if (!okFirst || !okLast || !okMargin || settings.first < 1 || settings.last > count ||
        settings.last < settings.first || !std::isfinite(settings.margin) ||
        settings.margin < 5 || settings.margin > 40) return false;
    const QString paper = options.value(QStringLiteral("paper"), QStringLiteral("A4")).toString();
    if (paper == QStringLiteral("A3")) settings.paperMm = QSizeF(297, 420);
    else if (paper == QStringLiteral("A5")) settings.paperMm = QSizeF(148, 210);
    else if (paper == QStringLiteral("custom")) {
        bool okW = false, okH = false;
        const double w = options.value(QStringLiteral("width")).toDouble(&okW);
        const double h = options.value(QStringLiteral("height")).toDouble(&okH);
        if (!okW || !okH || !std::isfinite(w) || !std::isfinite(h) ||
            w < 100 || h < 100 || w > 500 || h > 700) return false;
        settings.paperMm = QSizeF(w, h);
    } else if (paper != QStringLiteral("A4")) return false;
    const QString orientation = options.value(QStringLiteral("orientation"),QStringLiteral("portrait")).toString();
    if (orientation == QStringLiteral("landscape")) {
        if (settings.paperMm.width() < settings.paperMm.height()) settings.paperMm.transpose();
    } else if (orientation != QStringLiteral("portrait")) return false;
    if (settings.paperMm.width() - 2 * settings.margin < 40 ||
        settings.paperMm.height() - 2 * settings.margin < 40) return false;
    settings.monochrome = options.value(QStringLiteral("monochrome"), false).toBool();
    settings.pageBreaks = options.value(QStringLiteral("pageBreaks"), true).toBool();
    settings.cleanEdition = options.value(QStringLiteral("cleanEdition"), false).toBool();
    settings.runningHeader=options.value(QStringLiteral("runningHeader"),false).toBool();
    settings.pageNumbers=options.value(QStringLiteral("pageNumbers"),false).toBool();
    settings.contents=options.value(QStringLiteral("contents"),false).toBool();
    settings.sourceLabels=options.value(QStringLiteral("sourceLabels"),false).toBool();
    settings.omitMargins=options.value(QStringLiteral("omitMargins"),false).toBool();
    bool okStart=false;
    settings.pageStart=options.value(QStringLiteral("pageStart"),1).toInt(&okStart);
    settings.numberFormat=options.value(QStringLiteral("numberFormat"),QStringLiteral("decimal")).toString();
    settings.headerAlign=options.value(QStringLiteral("headerAlign"),QStringLiteral("center")).toString();
    settings.footerAlign=options.value(QStringLiteral("footerAlign"),QStringLiteral("center")).toString();
    settings.headerText=options.value(QStringLiteral("headerText")).toString();
    settings.readingDirection=options.value(QStringLiteral("readingDirection"),QStringLiteral("auto")).toString();
    settings.documentLanguage=options.value(QStringLiteral("documentLanguage"),QStringLiteral("auto")).toString();
    const QStringList aligns{QStringLiteral("left"),QStringLiteral("center"),QStringLiteral("right")};
    const QStringList formats{QStringLiteral("decimal"),QStringLiteral("lowerRoman"),QStringLiteral("upperRoman")};
    const QStringList directions{QStringLiteral("auto"),QStringLiteral("rtl"),QStringLiteral("ltr")};
    const QStringList langs{QStringLiteral("auto"),QStringLiteral("ar"),QStringLiteral("en"),QStringLiteral("und")};
    if (!okStart || settings.pageStart<1 || settings.pageStart>9999 ||
        !formats.contains(settings.numberFormat) || !aligns.contains(settings.headerAlign) ||
        !aligns.contains(settings.footerAlign) || settings.headerText.size()>160 ||
        ((settings.runningHeader || settings.pageNumbers) && settings.margin<12) ||
        !directions.contains(settings.readingDirection) || !langs.contains(settings.documentLanguage)) return false;
    for (QChar c:settings.headerText)
        if (c.unicode()<32 || c.unicode()==0xfffe || c.unicode()==0xffff) return false;
    return true;
}
int twips(double mm) { return qRound(mm * 1440.0 / 25.4); }
bool writeBytes(const QString &path, const QByteArray &data) {
    if (QFileInfo(path).isSymLink()) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
quint32 crc32(const QByteArray &bytes) {
    quint32 crc = 0xffffffffU;
    for (unsigned char ch : bytes) {
        crc ^= ch;
        for (int i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xedb88320U : 0U);
    }
    return ~crc;
}
struct ZipEntry { QByteArray name, data; quint32 crc = 0, offset = 0; };
// Small bounded uncompressed ZIP32 writer for generated document packages.
bool writeStoredZip(const QString &output, QVector<ZipEntry> entries) {
    qint64 totalBytes = 0;
    if (entries.isEmpty() || entries.size() > 65535) return false;
    for (const ZipEntry &entry : entries) {
        if (entry.name.isEmpty() || entry.name.size() > 65535) return false;
        totalBytes += entry.data.size() + entry.name.size() * 2 + 76;
        if (totalBytes > 256LL * 1024 * 1024) return false;
    }
    QSaveFile file(output);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    for (ZipEntry &entry : entries) {
        entry.crc = crc32(entry.data);
        entry.offset = quint32(file.pos());
        const quint32 size = quint32(entry.data.size());
        stream << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0)
               << quint16(0) << quint16(33) << entry.crc << size << size
               << quint16(entry.name.size()) << quint16(0);
        if (file.write(entry.name) != entry.name.size() || file.write(entry.data) != entry.data.size()) return false;
    }
    const quint32 centralOffset = quint32(file.pos());
    for (const ZipEntry &entry : entries) {
        const quint32 size = quint32(entry.data.size());
        stream << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0) << quint16(0)
               << quint16(0) << quint16(33) << entry.crc << size << size
               << quint16(entry.name.size()) << quint16(0) << quint16(0) << quint16(0)
               << quint16(0) << quint32(0) << entry.offset;
        if (file.write(entry.name) != entry.name.size()) return false;
    }
    const quint32 centralSize = quint32(file.pos()) - centralOffset;
    stream << quint32(0x06054b50) << quint16(0) << quint16(0)
           << quint16(entries.size()) << quint16(entries.size()) << centralSize << centralOffset << quint16(0);
    return stream.status() == QDataStream::Ok && file.commit();
}
// All entry names are constants; no archive extraction or user-controlled paths.
QJsonObject effectiveStyle(const QJsonObject &item) {
    QJsonObject style = item.value(QStringLiteral("style")).toObject();
    const bool heading = item.value(QStringLiteral("type")).toString() == QStringLiteral("heading");
    if (!style.contains(QStringLiteral("size"))) style.insert(QStringLiteral("size"), heading ? 15 : 11);
    if (!style.contains(QStringLiteral("bold"))) style.insert(QStringLiteral("bold"), heading);
    return style;
}
bool styleRtl(const QJsonObject &style, const QString &text) {
    const QString direction = style.value(QStringLiteral("direction")).toString();
    return direction == QStringLiteral("rtl") || (direction != QStringLiteral("ltr") && text.isRightToLeft());
}
QString styleAlignment(const QJsonObject &style, const QString &text) {
    const QString alignment = style.value(QStringLiteral("alignment")).toString();
    return alignment.isEmpty() || alignment == QStringLiteral("auto")
        ? (styleRtl(style,text) ? QStringLiteral("right") : QStringLiteral("left")) : alignment;
}
int headingLevel(const QJsonObject &item) {
    return item.value(QStringLiteral("type")).toString() == QStringLiteral("heading") ?
        qBound(1, item.value(QStringLiteral("headingLevel")).toInt(2), 6) : 0;
}
QString headingAnchor(qsizetype page, qsizetype region) {
    return QStringLiteral("heading-%1-%2").arg(page+1).arg(region+1);
}
// Partition validated, disjoint inline ranges into plain and emphasized text.
// Preserve all characters and inherit the paragraph style for every segment.
void forInlineRuns(const QString &text,const QJsonArray &runs,
                   const std::function<void(const QString &,const QJsonObject &)> &emitRun) {
    qsizetype cursor=0;
    for (const QJsonValue &v:runs) {
        const QJsonObject run=v.toObject();
        const int start=run.value(QStringLiteral("start")).toInt(), length=run.value(QStringLiteral("length")).toInt();
        if (start>cursor) emitRun(text.mid(cursor,start-cursor),{});
        emitRun(text.mid(start,length),run);
        cursor=start+length;
    }
    if (cursor<text.size() || text.isEmpty()) emitRun(text.mid(cursor),{});
}
void writeParagraph(QXmlStreamWriter &xml, const QString &text, const QJsonObject &baseStyle = QJsonObject(), int level = 0,
                    const QJsonArray &runs = {}) {
    const QJsonObject style=baseStyle;
    xml.writeStartElement(QStringLiteral("w:p"));
    xml.writeStartElement(QStringLiteral("w:pPr"));
    if (level) {
        xml.writeEmptyElement(QStringLiteral("w:pStyle"));
        xml.writeAttribute(QStringLiteral("w:val"), QStringLiteral("Heading%1").arg(level));
    }
    if (style.value(QStringLiteral("keepLines")).toBool()) xml.writeEmptyElement(QStringLiteral("w:keepLines"));
    if (style.value(QStringLiteral("pageBreakBefore")).toBool()) xml.writeEmptyElement(QStringLiteral("w:pageBreakBefore"));
    if (styleRtl(style,text)) xml.writeEmptyElement(QStringLiteral("w:bidi"));
    if (style.contains(QStringLiteral("linePercent")) || style.contains(QStringLiteral("afterPt")) ||
        style.contains(QStringLiteral("beforePt"))) {
        xml.writeEmptyElement(QStringLiteral("w:spacing"));
        if (style.contains(QStringLiteral("linePercent"))) {
            xml.writeAttribute(QStringLiteral("w:line"), QString::number(qRound(style.value(QStringLiteral("linePercent")).toInt() * 2.4)));
            xml.writeAttribute(QStringLiteral("w:lineRule"), QStringLiteral("auto"));
        }
        if (style.contains(QStringLiteral("afterPt")))
            xml.writeAttribute(QStringLiteral("w:after"), QString::number(style.value(QStringLiteral("afterPt")).toInt() * 20));
        if (style.contains(QStringLiteral("beforePt")))
            xml.writeAttribute(QStringLiteral("w:before"), QString::number(style.value(QStringLiteral("beforePt")).toInt() * 20));
    }
    if (style.contains(QStringLiteral("leftPt")) || style.contains(QStringLiteral("rightPt")) || style.contains(QStringLiteral("firstPt"))) {
        xml.writeEmptyElement(QStringLiteral("w:ind"));
        if (style.contains(QStringLiteral("leftPt")))
            xml.writeAttribute(QStringLiteral("w:left"),QString::number(style.value(QStringLiteral("leftPt")).toInt()*20));
        if (style.contains(QStringLiteral("rightPt")))
            xml.writeAttribute(QStringLiteral("w:right"),QString::number(style.value(QStringLiteral("rightPt")).toInt()*20));
        if (style.contains(QStringLiteral("firstPt"))) {
            const int first = style.value(QStringLiteral("firstPt")).toInt();
            xml.writeAttribute(first < 0 ? QStringLiteral("w:hanging") : QStringLiteral("w:firstLine"),QString::number(qAbs(first)*20));
        }
    }
    xml.writeEmptyElement(QStringLiteral("w:jc"));
    const QString alignment = styleAlignment(style, text);
    xml.writeAttribute(QStringLiteral("w:val"), alignment == QStringLiteral("justify") ? QStringLiteral("both") : alignment);
    if (level) {
        xml.writeEmptyElement(QStringLiteral("w:outlineLvl"));
        xml.writeAttribute(QStringLiteral("w:val"), QString::number(level-1));
    }
    xml.writeEndElement();
    forInlineRuns(text,runs,[&](const QString &segment,const QJsonObject &run) {
    QJsonObject runStyle=style;
    for (const QString &key:{QStringLiteral("bold"),QStringLiteral("italic"),QStringLiteral("underline"),QStringLiteral("strike")})
        if (run.value(key).toBool()) runStyle.insert(key,true);
    const QJsonObject &style=runStyle;
    xml.writeStartElement(QStringLiteral("w:r"));
    if (!style.isEmpty()) {
        xml.writeStartElement(QStringLiteral("w:rPr"));
        const QString family = style.value(QStringLiteral("family")).toString();
        if (!family.isEmpty()) {
            xml.writeEmptyElement(QStringLiteral("w:rFonts"));
            for (const QString &key : {QStringLiteral("ascii"), QStringLiteral("hAnsi"), QStringLiteral("cs")})
                xml.writeAttribute(QStringLiteral("w:") + key, family);
        }
        if (style.value(QStringLiteral("bold")).toBool()) {
            xml.writeEmptyElement(QStringLiteral("w:b"));
            xml.writeEmptyElement(QStringLiteral("w:bCs"));
        }
        if (style.value(QStringLiteral("italic")).toBool()) {
            xml.writeEmptyElement(QStringLiteral("w:i"));
            xml.writeEmptyElement(QStringLiteral("w:iCs"));
        }
        if (style.value(QStringLiteral("strike")).toBool()) xml.writeEmptyElement(QStringLiteral("w:strike"));
        const QString color = style.value(QStringLiteral("color")).toString();
        if (!color.isEmpty()) {
            xml.writeEmptyElement(QStringLiteral("w:color"));
            xml.writeAttribute(QStringLiteral("w:val"), color.mid(1).toUpper());
        }
        if (style.contains(QStringLiteral("letterSpacingPt"))) {
            xml.writeEmptyElement(QStringLiteral("w:spacing"));
            xml.writeAttribute(QStringLiteral("w:val"),QString::number(style.value(QStringLiteral("letterSpacingPt")).toInt()*20));
        }
        const QString size = QString::number(qRound(style.value(QStringLiteral("size")).toDouble() * 2));
        for (const QString &key : {QStringLiteral("sz"), QStringLiteral("szCs")}) {
            xml.writeEmptyElement(QStringLiteral("w:") + key);
            xml.writeAttribute(QStringLiteral("w:val"), size);
        }
        if (style.value(QStringLiteral("underline")).toBool()) {
            xml.writeEmptyElement(QStringLiteral("w:u"));
            xml.writeAttribute(QStringLiteral("w:val"), QStringLiteral("single"));
        }
        const QString highlight = style.value(QStringLiteral("highlight")).toString();
        if (highlight.startsWith(QLatin1Char('#'))) {
            xml.writeEmptyElement(QStringLiteral("w:shd"));
            xml.writeAttribute(QStringLiteral("w:val"),QStringLiteral("clear"));
            xml.writeAttribute(QStringLiteral("w:color"),QStringLiteral("auto"));
            xml.writeAttribute(QStringLiteral("w:fill"),highlight.mid(1).toUpper());
        }
        if (styleRtl(style,text)) xml.writeEmptyElement(QStringLiteral("w:rtl"));
        xml.writeEndElement();
    }
    const QStringList lines = segment.split(QLatin1Char('\n'));
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (i) xml.writeEmptyElement(QStringLiteral("w:br"));
        xml.writeStartElement(QStringLiteral("w:t"));
        xml.writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
        xml.writeCharacters(lines.at(i));
        xml.writeEndElement();
    }
    xml.writeEndElement();
    });
    xml.writeEndElement();
}
QString tableFill(const QJsonObject &style,qsizetype row) {
    const bool header=style.value(QStringLiteral("header")).toBool();
    if (header && row==0 && style.contains(QStringLiteral("headerFill")))
        return style.value(QStringLiteral("headerFill")).toString();
    if ((row-(header?1:0))%2==1 && style.contains(QStringLiteral("alternateFill")))
        return style.value(QStringLiteral("alternateFill")).toString();
    return style.value(QStringLiteral("bodyFill")).toString();
}
QJsonObject tableTextStyle(const QJsonObject &style,bool header) {
    QJsonObject text;
    if (header || style.contains(QStringLiteral("fontSize")) || style.contains(QStringLiteral("textColor")) ||
        style.contains(QStringLiteral("cellAlignment"))) {
        text.insert(QStringLiteral("size"),style.value(QStringLiteral("fontSize")).toInt(11));
        if (header) text.insert(QStringLiteral("bold"),true);
        if (style.contains(QStringLiteral("textColor"))) text.insert(QStringLiteral("color"),style.value(QStringLiteral("textColor")));
        if (style.contains(QStringLiteral("cellAlignment"))) text.insert(QStringLiteral("alignment"),style.value(QStringLiteral("cellAlignment")));
    }
    return text;
}
void writeTable(QXmlStreamWriter &xml, const QJsonArray &rows, int contentWidth, const QJsonObject &style) {
    xml.writeStartElement(QStringLiteral("w:tbl"));
    xml.writeStartElement(QStringLiteral("w:tblPr"));
    if (style.value(QStringLiteral("direction")).toString()==QStringLiteral("rtl"))
        xml.writeEmptyElement(QStringLiteral("w:bidiVisual"));
    if (style.contains(QStringLiteral("widthPercent"))) {
        xml.writeEmptyElement(QStringLiteral("w:tblW"));
        xml.writeAttribute(QStringLiteral("w:type"),QStringLiteral("pct"));
        xml.writeAttribute(QStringLiteral("w:w"),QString::number(style.value(QStringLiteral("widthPercent")).toInt()*50));
        contentWidth=contentWidth*style.value(QStringLiteral("widthPercent")).toInt()/100;
    }
    if (style.contains(QStringLiteral("alignment"))) {
        xml.writeEmptyElement(QStringLiteral("w:jc"));
        xml.writeAttribute(QStringLiteral("w:val"),style.value(QStringLiteral("alignment")).toString());
    }
    xml.writeStartElement(QStringLiteral("w:tblBorders"));
    for (const QString &edge : {QStringLiteral("top"), QStringLiteral("left"), QStringLiteral("bottom"),
         QStringLiteral("right"), QStringLiteral("insideH"), QStringLiteral("insideV")}) {
        xml.writeEmptyElement(QStringLiteral("w:") + edge);
        xml.writeAttribute(QStringLiteral("w:val"), style.value(QStringLiteral("borders")).toBool(true) ? QStringLiteral("single") : QStringLiteral("nil"));
        xml.writeAttribute(QStringLiteral("w:sz"), QString::number(style.value(QStringLiteral("borderEighthPt")).toInt(4)));
        if (style.contains(QStringLiteral("borderColor")))
            xml.writeAttribute(QStringLiteral("w:color"),style.value(QStringLiteral("borderColor")).toString().mid(1).toUpper());
    }
    xml.writeEndElement();
    if (style.contains(QStringLiteral("padding"))) {
        xml.writeStartElement(QStringLiteral("w:tblCellMar"));
        for (const QString &side : {QStringLiteral("top"),QStringLiteral("left"),QStringLiteral("bottom"),QStringLiteral("right")}) {
            xml.writeEmptyElement(QStringLiteral("w:")+side);
            xml.writeAttribute(QStringLiteral("w:w"),QString::number(style.value(QStringLiteral("padding")).toInt()*20));
            xml.writeAttribute(QStringLiteral("w:type"),QStringLiteral("dxa"));
        }
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("w:tblGrid"));
    const int columns = int(rows.first().toArray().size());
    for (int i = 0; i < columns; ++i) {
        xml.writeEmptyElement(QStringLiteral("w:gridCol"));
        xml.writeAttribute(QStringLiteral("w:w"), QString::number(contentWidth / columns));
    }
    xml.writeEndElement();
    for (qsizetype r=0;r<rows.size();++r) {
        const QJsonArray row=rows.at(r).toArray();
        const bool header=r==0 && style.value(QStringLiteral("header")).toBool();
        xml.writeStartElement(QStringLiteral("w:tr"));
        if (header) {
            xml.writeStartElement(QStringLiteral("w:trPr"));
            xml.writeEmptyElement(QStringLiteral("w:tblHeader"));
            xml.writeEndElement();
        }
        for (const QJsonValue &cell : row) {
            xml.writeStartElement(QStringLiteral("w:tc"));
            const QString fill=tableFill(style,r);
            if (!fill.isEmpty() || style.contains(QStringLiteral("verticalAlignment"))) {
                xml.writeStartElement(QStringLiteral("w:tcPr"));
                if (!fill.isEmpty()) {
                    xml.writeEmptyElement(QStringLiteral("w:shd"));
                    xml.writeAttribute(QStringLiteral("w:val"),QStringLiteral("clear"));
                    xml.writeAttribute(QStringLiteral("w:fill"),fill.mid(1).toUpper());
                }
                if (style.contains(QStringLiteral("verticalAlignment"))) {
                    xml.writeEmptyElement(QStringLiteral("w:vAlign"));
                    xml.writeAttribute(QStringLiteral("w:val"),style.value(QStringLiteral("verticalAlignment")).toString());
                }
                xml.writeEndElement();
            }
            writeParagraph(xml,cell.toString(),tableTextStyle(style,header));
            xml.writeEndElement();
        }
        xml.writeEndElement();
    }
    xml.writeEndElement();
}
void writeDocxFigure(QXmlStreamWriter &xml, int index, const ExportFigure &figure, const ExportSettings &settings) {
    const double mm = qMin(settings.paperMm.width() - 2 * settings.margin,
        qMin(figure.pixels.width() * 25.4 / 150.0,
             (settings.paperMm.height() - 2 * settings.margin - 12) * figure.pixels.width() / figure.pixels.height()));
    const QString cx = QString::number(qRound64(mm * 36000.0));
    const QString cy = QString::number(qRound64(mm * 36000.0 * figure.pixels.height() / figure.pixels.width()));
    const QString id = QString::number(index + 1), name = figureName(index);
    xml.writeStartElement(QStringLiteral("w:p"));
    xml.writeStartElement(QStringLiteral("w:r"));
    xml.writeStartElement(QStringLiteral("w:drawing"));
    xml.writeStartElement(QStringLiteral("wp:inline"));
    xml.writeEmptyElement(QStringLiteral("wp:extent"));
    xml.writeAttribute(QStringLiteral("cx"), cx); xml.writeAttribute(QStringLiteral("cy"), cy);
    xml.writeEmptyElement(QStringLiteral("wp:docPr"));
    xml.writeAttribute(QStringLiteral("id"), id); xml.writeAttribute(QStringLiteral("name"), name);
    xml.writeStartElement(QStringLiteral("a:graphic"));
    xml.writeStartElement(QStringLiteral("a:graphicData"));
    xml.writeAttribute(QStringLiteral("uri"), QStringLiteral("http://schemas.openxmlformats.org/drawingml/2006/picture"));
    xml.writeStartElement(QStringLiteral("pic:pic"));
    xml.writeStartElement(QStringLiteral("pic:nvPicPr"));
    xml.writeEmptyElement(QStringLiteral("pic:cNvPr"));
    xml.writeAttribute(QStringLiteral("id"), id); xml.writeAttribute(QStringLiteral("name"), name);
    xml.writeEmptyElement(QStringLiteral("pic:cNvPicPr"));
    xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("pic:blipFill"));
    xml.writeEmptyElement(QStringLiteral("a:blip"));
    xml.writeAttribute(QStringLiteral("r:embed"), QStringLiteral("rId") + id);
    xml.writeStartElement(QStringLiteral("a:stretch"));
    xml.writeEmptyElement(QStringLiteral("a:fillRect"));
    xml.writeEndElement(); xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("pic:spPr"));
    xml.writeStartElement(QStringLiteral("a:xfrm"));
    xml.writeEmptyElement(QStringLiteral("a:off"));
    xml.writeAttribute(QStringLiteral("x"), QStringLiteral("0")); xml.writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
    xml.writeEmptyElement(QStringLiteral("a:ext"));
    xml.writeAttribute(QStringLiteral("cx"), cx); xml.writeAttribute(QStringLiteral("cy"), cy);
    xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("a:prstGeom"));
    xml.writeAttribute(QStringLiteral("prst"), QStringLiteral("rect"));
    xml.writeEmptyElement(QStringLiteral("a:avLst"));
    xml.writeEndElement(); xml.writeEndElement();
    xml.writeEndElement(); xml.writeEndElement(); xml.writeEndElement();
    xml.writeEndElement(); xml.writeEndElement(); xml.writeEndElement(); xml.writeEndElement();
}
QByteArray runningPart(const ExportSettings &settings,bool footer) {
    QByteArray data;
    QXmlStreamWriter xml(&data);
    xml.writeStartDocument();
    xml.writeStartElement(footer?QStringLiteral("w:ftr"):QStringLiteral("w:hdr"));
    xml.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/wordprocessingml/2006/main"),QStringLiteral("w"));
    xml.writeStartElement(QStringLiteral("w:p"));
    xml.writeStartElement(QStringLiteral("w:pPr"));
    xml.writeEmptyElement(QStringLiteral("w:jc"));
    xml.writeAttribute(QStringLiteral("w:val"),footer?settings.footerAlign:settings.headerAlign);
    xml.writeEndElement();
    if (footer) {
        xml.writeStartElement(QStringLiteral("w:fldSimple"));
        xml.writeAttribute(QStringLiteral("w:instr"),QStringLiteral(" PAGE "));
    }
    xml.writeStartElement(QStringLiteral("w:r"));
    xml.writeStartElement(QStringLiteral("w:rPr"));
    xml.writeEmptyElement(QStringLiteral("w:sz"));
    xml.writeAttribute(QStringLiteral("w:val"),QStringLiteral("18"));
    xml.writeEndElement();
    xml.writeTextElement(QStringLiteral("w:t"),footer?QString::number(settings.pageStart):
        (settings.headerText.isEmpty()?settings.title:settings.headerText));
    xml.writeEndElement();
    if (footer) xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    return xml.hasError()?QByteArray():data;
}
bool writeDocx(const QString &output, const QList<QJsonArray> &pages, const ExportSettings &settings, const QList<ExportFigure> &figures) {
    QByteArray document;
    QXmlStreamWriter xml(&document);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("w:document"));
    xml.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/wordprocessingml/2006/main"), QStringLiteral("w"));
    xml.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"), QStringLiteral("wp"));
    xml.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/drawingml/2006/main"), QStringLiteral("a"));
    xml.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/drawingml/2006/picture"), QStringLiteral("pic"));
    xml.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships"), QStringLiteral("r"));
    xml.writeStartElement(QStringLiteral("w:body"));
    for (qsizetype index = 0; index < pages.size(); ++index) {
        if (index && settings.pageBreaks) {
            xml.writeStartElement(QStringLiteral("w:p"));
            xml.writeStartElement(QStringLiteral("w:r"));
            xml.writeEmptyElement(QStringLiteral("w:br"));
            xml.writeAttribute(QStringLiteral("w:type"), QStringLiteral("page"));
            xml.writeEndElement();
            xml.writeEndElement();
        }
        for (const QJsonValue &value : pages.at(index)) {
            const QJsonObject item = value.toObject();
            const QString type = item.value(QStringLiteral("type")).toString();
            if (type == QStringLiteral("figure")) {
                const int i = item.value(QStringLiteral("figureIndex")).toInt();
                writeDocxFigure(xml, i, figures.at(i), settings);
            } else if (type == QStringLiteral("table"))
                writeTable(xml, item.value(QStringLiteral("rows")).toArray(), twips(settings.paperMm.width() - 2 * settings.margin),item.value(QStringLiteral("tableStyle")).toObject());
            else
                writeParagraph(xml, item.value(QStringLiteral("text")).toString(), effectiveStyle(item), headingLevel(item), item.value(QStringLiteral("inlineRuns")).toArray());
        }
    }
    xml.writeStartElement(QStringLiteral("w:sectPr"));
    for (bool footer:{false,true}) {
        if (footer?!settings.pageNumbers:!settings.runningHeader) continue;
        xml.writeEmptyElement(footer?QStringLiteral("w:footerReference"):QStringLiteral("w:headerReference"));
        xml.writeAttribute(QStringLiteral("w:type"),QStringLiteral("default"));
        xml.writeAttribute(QStringLiteral("r:id"),footer?QStringLiteral("rIdPageFooter"):QStringLiteral("rIdRunningHeader"));
    }
    xml.writeEmptyElement(QStringLiteral("w:pgSz"));
    xml.writeAttribute(QStringLiteral("w:w"), QString::number(twips(settings.paperMm.width())));
    xml.writeAttribute(QStringLiteral("w:h"), QString::number(twips(settings.paperMm.height())));
    if (settings.paperMm.width()>settings.paperMm.height())
        xml.writeAttribute(QStringLiteral("w:orient"),QStringLiteral("landscape"));
    xml.writeEmptyElement(QStringLiteral("w:pgMar"));
    for (const QString &side : {QStringLiteral("top"), QStringLiteral("right"), QStringLiteral("bottom"), QStringLiteral("left")})
        xml.writeAttribute(QStringLiteral("w:") + side, QString::number(twips(settings.margin)));
    xml.writeAttribute(QStringLiteral("w:header"),QString::number(settings.runningHeader?twips(settings.margin/2):0));
    xml.writeAttribute(QStringLiteral("w:footer"),QString::number(settings.pageNumbers?twips(settings.margin/2):0));
    xml.writeAttribute(QStringLiteral("w:gutter"), QStringLiteral("0"));
    if (settings.pageNumbers) {
        xml.writeEmptyElement(QStringLiteral("w:pgNumType"));
        xml.writeAttribute(QStringLiteral("w:start"),QString::number(settings.pageStart));
        xml.writeAttribute(QStringLiteral("w:fmt"),settings.numberFormat);
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) return false;
    QVector<ZipEntry> entries{
        {"[Content_Types].xml", R"(<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Default Extension="png" ContentType="image/png"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/><Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/><Override PartName="/docProps/core.xml" ContentType="application/vnd.openxmlformats-package.core-properties+xml"/></Types>)"},
        {"_rels/.rels", R"(<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/><Relationship Id="rIdCore" Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="docProps/core.xml"/></Relationships>)"},
        {"word/document.xml", document}
    };
    for (bool footer:{false,true}) {
        if (footer?!settings.pageNumbers:!settings.runningHeader) continue;
        const QByteArray name=footer?"footer1.xml":"header1.xml";
        const QByteArray type=footer?"footer":"header";
        const QByteArray data=runningPart(settings,footer);
        if (data.isEmpty()) return false;
        entries[0].data.replace("</Types>","<Override PartName=\"/word/"+name+
            "\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml."+type+"+xml\"/></Types>");
        entries.append({"word/"+name,data});
    }
    QByteArray core;
    QXmlStreamWriter properties(&core);
    properties.writeStartDocument();
    properties.writeStartElement(QStringLiteral("cp:coreProperties"));
    properties.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/metadata/core-properties"),QStringLiteral("cp"));
    properties.writeNamespace(QStringLiteral("http://purl.org/dc/elements/1.1/"),QStringLiteral("dc"));
    properties.writeTextElement(QStringLiteral("dc:title"),settings.title);
    if (!settings.author.isEmpty()) properties.writeTextElement(QStringLiteral("dc:creator"),settings.author);
    if (!settings.subject.isEmpty()) properties.writeTextElement(QStringLiteral("dc:subject"),settings.subject);
    properties.writeEndElement();
    properties.writeEndDocument();
    if (properties.hasError()) return false;
    entries.append({"docProps/core.xml",core});
    QByteArray styles;
    QXmlStreamWriter st(&styles);
    st.writeStartDocument();
    st.writeStartElement(QStringLiteral("w:styles"));
    st.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/wordprocessingml/2006/main"), QStringLiteral("w"));
    for (int level = 1; level <= 6; ++level) {
        st.writeStartElement(QStringLiteral("w:style"));
        st.writeAttribute(QStringLiteral("w:type"), QStringLiteral("paragraph"));
        st.writeAttribute(QStringLiteral("w:styleId"), QStringLiteral("Heading%1").arg(level));
        st.writeEmptyElement(QStringLiteral("w:name"));
        st.writeAttribute(QStringLiteral("w:val"), QStringLiteral("heading %1").arg(level));
        st.writeEmptyElement(QStringLiteral("w:qFormat"));
        st.writeStartElement(QStringLiteral("w:pPr"));
        st.writeEmptyElement(QStringLiteral("w:outlineLvl"));
        st.writeAttribute(QStringLiteral("w:val"), QString::number(level-1));
        st.writeEndElement();
        st.writeEndElement();
    }
    st.writeEndElement();
    st.writeEndDocument();
    if (st.hasError()) return false;
    entries.append({"word/styles.xml", styles});
    {
        QByteArray relationships;
        QXmlStreamWriter rel(&relationships);
        rel.writeStartDocument();
        rel.writeStartElement(QStringLiteral("Relationships"));
        rel.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships"));
        rel.writeEmptyElement(QStringLiteral("Relationship"));
        rel.writeAttribute(QStringLiteral("Id"), QStringLiteral("rIdStyles"));
        rel.writeAttribute(QStringLiteral("Type"), QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles"));
        rel.writeAttribute(QStringLiteral("Target"), QStringLiteral("styles.xml"));
        for (bool footer:{false,true}) {
            if (footer?!settings.pageNumbers:!settings.runningHeader) continue;
            rel.writeEmptyElement(QStringLiteral("Relationship"));
            rel.writeAttribute(QStringLiteral("Id"),footer?QStringLiteral("rIdPageFooter"):QStringLiteral("rIdRunningHeader"));
            rel.writeAttribute(QStringLiteral("Type"),QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships/")+
                (footer?QStringLiteral("footer"):QStringLiteral("header")));
            rel.writeAttribute(QStringLiteral("Target"),footer?QStringLiteral("footer1.xml"):QStringLiteral("header1.xml"));
        }
        for (int i = 0; i < figures.size(); ++i) {
            const QString name = figureName(i);
            rel.writeEmptyElement(QStringLiteral("Relationship"));
            rel.writeAttribute(QStringLiteral("Id"), QStringLiteral("rId%1").arg(i + 1));
            rel.writeAttribute(QStringLiteral("Type"), QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships/image"));
            rel.writeAttribute(QStringLiteral("Target"), QStringLiteral("media/") + name);
            entries.append({(QStringLiteral("word/media/") + name).toUtf8(), figures.at(i).png});
        }
        rel.writeEndElement();
        rel.writeEndDocument();
        if (rel.hasError()) return false;
        entries.append({"word/_rels/document.xml.rels", relationships});
    }
    return writeStoredZip(output, entries);
}

QByteArray bookXhtml(const QList<QJsonArray> &pages, bool epub, const QList<ExportFigure> &figures, const ExportSettings &settings) {
    const bool pageBreaks=settings.pageBreaks;
    QByteArray output;
    QXmlStreamWriter xml(&output);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("html"));
    xml.writeDefaultNamespace(QStringLiteral("http://www.w3.org/1999/xhtml"));
    xml.writeAttribute(QStringLiteral("lang"),settings.languageTag);
    if (settings.readingDirection!=QStringLiteral("auto")) xml.writeAttribute(QStringLiteral("dir"),settings.readingDirection);
    xml.writeStartElement(QStringLiteral("head"));
    xml.writeTextElement(QStringLiteral("title"), settings.title);
    for (const auto &pair : QList<QPair<QString,QString>>{{QStringLiteral("author"),settings.author},{QStringLiteral("description"),settings.subject}}) {
        if (pair.second.isEmpty()) continue;
        xml.writeEmptyElement(QStringLiteral("meta"));
        xml.writeAttribute(QStringLiteral("name"),pair.first);
        xml.writeAttribute(QStringLiteral("content"),pair.second);
    }
    xml.writeEmptyElement(QStringLiteral("meta"));
    xml.writeAttribute(QStringLiteral("charset"), QStringLiteral("utf-8"));
    xml.writeTextElement(QStringLiteral("style"), QStringLiteral(
        "body{font-family:serif;line-height:1.5;margin:1.5em} "
        "p,h1,h2,h3,h4,h5,h6,td{white-space:pre-wrap;overflow-wrap:break-word} "
        "table{border-collapse:collapse;width:100%}td{border:1px solid #888;padding:.4em} ") +
        (pageBreaks ? QStringLiteral("section{break-before:page}section:first-child{break-before:auto}") : QString()));
    xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("body"));
    const bool ar=settings.languageTag==QStringLiteral("ar");
    auto pageLabel=[&](qsizetype page) {
        return (ar?QStringLiteral("الصفحة الأصلية %1"):QStringLiteral("Source page %1")).arg(settings.sourcePages.value(page,int(page+1)));
    };
    if (!epub && settings.contents) {
        xml.writeStartElement(QStringLiteral("nav"));
        xml.writeAttribute(QStringLiteral("id"),QStringLiteral("contents"));
        xml.writeTextElement(QStringLiteral("h1"),ar?QStringLiteral("المحتويات"):QStringLiteral("Contents"));
        xml.writeStartElement(QStringLiteral("ol"));
        for (qsizetype i=0;i<pages.size();++i) {
            bool found=false;
            auto link=[&](const QString &anchor,const QString &label) {
                xml.writeStartElement(QStringLiteral("li"));
                xml.writeStartElement(QStringLiteral("a"));
                xml.writeAttribute(QStringLiteral("href"),QStringLiteral("#")+anchor);
                xml.writeCharacters(label);
                xml.writeEndElement();
                xml.writeEndElement();
            };
            for (qsizetype j=0;j<pages.at(i).size();++j) {
                const QJsonObject item=pages.at(i).at(j).toObject();
                const QString label=item.value(QStringLiteral("text")).toString().simplified().left(256);
                if (!headingLevel(item) || label.isEmpty()) continue;
                link(headingAnchor(i,j),label);
                found=true;
            }
            if (!found) link(QStringLiteral("page-%1").arg(i+1),settings.sourceLabels?pageLabel(i):
                    (ar?QStringLiteral("صفحة %1"):QStringLiteral("Page %1")).arg(i+1));
        }
        xml.writeEndElement();
        xml.writeEndElement();
    }
    auto textElement = [&xml](const QString &tag, const QString &text, const QJsonObject &style = QJsonObject(), const QString &anchor = QString(), const QJsonArray &runs = {}) {
        xml.writeStartElement(tag);
        if (!anchor.isEmpty()) xml.writeAttribute(QStringLiteral("id"), anchor);
        xml.writeAttribute(QStringLiteral("dir"), styleRtl(style,text) ? QStringLiteral("rtl") : QStringLiteral("ltr"));
        if (!style.isEmpty()) {
            QString css = QStringLiteral("font-size:%1pt;text-align:%2;")
                .arg(style.value(QStringLiteral("size")).toDouble()).arg(styleAlignment(style, text));
            if (style.contains(QStringLiteral("linePercent")))
                css += QStringLiteral("line-height:%1%;").arg(style.value(QStringLiteral("linePercent")).toInt());
            if (style.contains(QStringLiteral("afterPt")))
                css += QStringLiteral("margin-bottom:%1pt;").arg(style.value(QStringLiteral("afterPt")).toInt());
            const QString family = style.value(QStringLiteral("family")).toString();
            if (!family.isEmpty()) css += QStringLiteral("font-family:'%1';").arg(family);
            const QString color = style.value(QStringLiteral("color")).toString();
            if (!color.isEmpty()) css += QStringLiteral("color:%1;").arg(color);
            if (style.value(QStringLiteral("bold")).toBool()) css += QStringLiteral("font-weight:bold;");
            if (style.value(QStringLiteral("italic")).toBool()) css += QStringLiteral("font-style:italic;");
            QStringList decorations;
            if (style.value(QStringLiteral("underline")).toBool()) decorations << QStringLiteral("underline");
            if (style.value(QStringLiteral("strike")).toBool()) decorations << QStringLiteral("line-through");
            if (!decorations.isEmpty()) css += QStringLiteral("text-decoration:%1;").arg(decorations.join(QLatin1Char(' ')));
            const QString highlight = style.value(QStringLiteral("highlight")).toString();
            if (highlight.startsWith(QLatin1Char('#'))) css += QStringLiteral("background-color:%1;").arg(highlight);
            const QList<QPair<QString,QString>> lengths{
                {QStringLiteral("beforePt"),QStringLiteral("margin-top")},
                {QStringLiteral("leftPt"),QStringLiteral("margin-left")},
                {QStringLiteral("rightPt"),QStringLiteral("margin-right")},
                {QStringLiteral("firstPt"),QStringLiteral("text-indent")},
                {QStringLiteral("letterSpacingPt"),QStringLiteral("letter-spacing")}};
            for (const auto &pair : lengths)
                if (style.contains(pair.first)) css += QStringLiteral("%1:%2pt;").arg(pair.second).arg(style.value(pair.first).toInt());
            if (style.value(QStringLiteral("keepLines")).toBool()) css += QStringLiteral("break-inside:avoid;");
            if (style.value(QStringLiteral("pageBreakBefore")).toBool()) css += QStringLiteral("break-before:page;");
            xml.writeAttribute(QStringLiteral("style"), css);
        }
        forInlineRuns(text,runs,[&](const QString &segment,const QJsonObject &run) {
            if (run.isEmpty()) { xml.writeCharacters(segment); return; }
            xml.writeStartElement(QStringLiteral("span"));
            QString css;
            if (run.value(QStringLiteral("bold")).toBool()) css+=QStringLiteral("font-weight:bold;");
            if (run.value(QStringLiteral("italic")).toBool()) css+=QStringLiteral("font-style:italic;");
            QStringList decorations;
            if (run.value(QStringLiteral("underline")).toBool() || style.value(QStringLiteral("underline")).toBool()) decorations<<QStringLiteral("underline");
            if (run.value(QStringLiteral("strike")).toBool() || style.value(QStringLiteral("strike")).toBool()) decorations<<QStringLiteral("line-through");
            if (!decorations.isEmpty()) css+=QStringLiteral("text-decoration:%1;").arg(decorations.join(QLatin1Char(' ')));
            xml.writeAttribute(QStringLiteral("style"),css);
            xml.writeCharacters(segment);
            xml.writeEndElement();
        });
        xml.writeEndElement();
    };
    for (qsizetype page = 0; page < pages.size(); ++page) {
        xml.writeStartElement(QStringLiteral("section"));
        xml.writeAttribute(QStringLiteral("id"), QStringLiteral("page-%1").arg(page + 1));
        if (settings.sourceLabels) {
            xml.writeStartElement(QStringLiteral("p"));
            xml.writeAttribute(QStringLiteral("class"),QStringLiteral("source-page"));
            xml.writeCharacters(pageLabel(page));
            xml.writeEndElement();
        }
        for (qsizetype region = 0; region < pages.at(page).size(); ++region) {
            const QJsonObject item = pages.at(page).at(region).toObject();
            const QString type = item.value(QStringLiteral("type")).toString();
            if (type == QStringLiteral("figure")) {
                const int i = item.value(QStringLiteral("figureIndex")).toInt();
                xml.writeEmptyElement(QStringLiteral("img"));
                xml.writeAttribute(QStringLiteral("alt"), QStringLiteral("Source illustration"));
                xml.writeAttribute(QStringLiteral("style"), QStringLiteral("max-width:100%;height:auto"));
                xml.writeAttribute(QStringLiteral("src"), epub ? figureName(i) :
                    QStringLiteral("data:image/png;base64,") + QString::fromLatin1(figures.at(i).png.toBase64()));
            } else if (type == QStringLiteral("table")) {
                const QJsonObject style=item.value(QStringLiteral("tableStyle")).toObject();
                const QJsonArray rows=item.value(QStringLiteral("rows")).toArray();
                const bool header=style.value(QStringLiteral("header")).toBool();
                const bool bordered=style.value(QStringLiteral("borders")).toBool(true);
                const QString alignment=style.value(QStringLiteral("alignment")).toString();
                xml.writeStartElement(QStringLiteral("table"));
                if (style.contains(QStringLiteral("direction"))) xml.writeAttribute(QStringLiteral("dir"),style.value(QStringLiteral("direction")).toString());
                if (!alignment.isEmpty() || style.contains(QStringLiteral("widthPercent"))) {
                    QString css=style.contains(QStringLiteral("widthPercent"))?
                        QStringLiteral("width:%1%;").arg(style.value(QStringLiteral("widthPercent")).toInt()):QStringLiteral("width:auto;");
                    if (alignment==QStringLiteral("center")) css+=QStringLiteral("margin-left:auto;margin-right:auto;");
                    else if (alignment==QStringLiteral("right")) css+=QStringLiteral("margin-left:auto;margin-right:0;");
                    else if (alignment==QStringLiteral("left")) css+=QStringLiteral("margin-left:0;margin-right:auto;");
                    xml.writeAttribute(QStringLiteral("style"),css);
                }
                for (qsizetype r=0;r<rows.size();++r) {
                    if (r==0) xml.writeStartElement(header ? QStringLiteral("thead") : QStringLiteral("tbody"));
                    if (r==1 && header) { xml.writeEndElement(); xml.writeStartElement(QStringLiteral("tbody")); }
                    xml.writeStartElement(QStringLiteral("tr"));
                    for (const QJsonValue &cell:rows.at(r).toArray()) {
                        xml.writeStartElement(header && r==0 ? QStringLiteral("th") : QStringLiteral("td"));
                        xml.writeAttribute(QStringLiteral("dir"),cell.toString().isRightToLeft()?QStringLiteral("rtl"):QStringLiteral("ltr"));
                        if (header && r==0) xml.writeAttribute(QStringLiteral("scope"),QStringLiteral("col"));
                        QString css=bordered?QStringLiteral("border:%1pt solid %2;")
                            .arg(style.value(QStringLiteral("borderEighthPt")).toInt(8)/8.0)
                            .arg(style.value(QStringLiteral("borderColor")).toString(QStringLiteral("#888888"))):QStringLiteral("border:none;");
                        css+=QStringLiteral("white-space:pre-wrap;overflow-wrap:break-word;");
                        const QString fill=tableFill(style,r);
                        if (!fill.isEmpty()) css+=QStringLiteral("background-color:%1;").arg(fill);
                        if (style.contains(QStringLiteral("fontSize"))) css+=QStringLiteral("font-size:%1pt;").arg(style.value(QStringLiteral("fontSize")).toInt());
                        if (style.contains(QStringLiteral("textColor"))) css+=QStringLiteral("color:%1;").arg(style.value(QStringLiteral("textColor")).toString());
                        const QString cellAlign=style.value(QStringLiteral("cellAlignment")).toString();
                        if (!cellAlign.isEmpty() && cellAlign!=QStringLiteral("auto")) css+=QStringLiteral("text-align:%1;").arg(cellAlign);
                        const QString vertical=style.value(QStringLiteral("verticalAlignment")).toString();
                        if (!vertical.isEmpty()) css+=QStringLiteral("vertical-align:%1;").arg(vertical==QStringLiteral("center")?QStringLiteral("middle"):vertical);
                        if (style.contains(QStringLiteral("padding"))) css+=QStringLiteral("padding:%1pt;").arg(style.value(QStringLiteral("padding")).toInt());
                        xml.writeAttribute(QStringLiteral("style"),css);
                        xml.writeCharacters(cell.toString());
                        xml.writeEndElement();
                    }
                    xml.writeEndElement();
                }
                xml.writeEndElement();
                xml.writeEndElement();
            } else {
                const int level = headingLevel(item);
                textElement(level ? QStringLiteral("h%1").arg(level) : QStringLiteral("p"),
                            item.value(QStringLiteral("text")).toString(), effectiveStyle(item),
                            level ? headingAnchor(page,region) : QString(), item.value(QStringLiteral("inlineRuns")).toArray());
            }
        }
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError() || output.size() > 128LL * 1024 * 1024) return {};
    return output;
}
bool writeEpub(const QString &output, const QList<QJsonArray> &pages, const QString &languageCodes, const QList<ExportFigure> &figures, const ExportSettings &settings) {
    const QByteArray content = bookXhtml(pages, true, figures, settings);
    if (content.isEmpty()) return false;
    const QString id = QStringLiteral("urn:uuid:") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QByteArray opf;
    QXmlStreamWriter xml(&opf);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("package"));
    xml.writeDefaultNamespace(QStringLiteral("http://www.idpf.org/2007/opf"));
    xml.writeAttribute(QStringLiteral("version"), QStringLiteral("3.0"));
    xml.writeAttribute(QStringLiteral("unique-identifier"), QStringLiteral("book-id"));
    xml.writeStartElement(QStringLiteral("metadata"));
    xml.writeNamespace(QStringLiteral("http://purl.org/dc/elements/1.1/"), QStringLiteral("dc"));
    xml.writeStartElement(QStringLiteral("dc:identifier"));
    xml.writeAttribute(QStringLiteral("id"), QStringLiteral("book-id"));
    xml.writeCharacters(id);
    xml.writeEndElement();
    xml.writeTextElement(QStringLiteral("dc:title"), settings.title);
    if (!settings.author.isEmpty()) xml.writeTextElement(QStringLiteral("dc:creator"),settings.author);
    if (!settings.subject.isEmpty()) xml.writeTextElement(QStringLiteral("dc:subject"),settings.subject);
    const QStringList codes=languageCodes.split(QLatin1Char('+'),Qt::SkipEmptyParts);
    const bool automatic=languageCodes==QStringLiteral("auto");
    const bool arabic=automatic || codes.contains(QStringLiteral("ara"));
    const bool english=automatic || codes.contains(QStringLiteral("eng"));
    if (settings.documentLanguage!=QStringLiteral("auto"))
        xml.writeTextElement(QStringLiteral("dc:language"),settings.documentLanguage);
    else {
        if (arabic) xml.writeTextElement(QStringLiteral("dc:language"), QStringLiteral("ar"));
        if (english) xml.writeTextElement(QStringLiteral("dc:language"), QStringLiteral("en"));
        if (!arabic && !english) xml.writeTextElement(QStringLiteral("dc:language"), QStringLiteral("und"));
    }
    xml.writeStartElement(QStringLiteral("meta"));
    xml.writeAttribute(QStringLiteral("property"), QStringLiteral("dcterms:modified"));
    xml.writeCharacters(QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss'Z'")));
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("manifest"));
    xml.writeEmptyElement(QStringLiteral("item"));
    xml.writeAttribute(QStringLiteral("id"), QStringLiteral("content"));
    xml.writeAttribute(QStringLiteral("href"), QStringLiteral("book.xhtml"));
    xml.writeAttribute(QStringLiteral("media-type"), QStringLiteral("application/xhtml+xml"));
    xml.writeEmptyElement(QStringLiteral("item"));
    xml.writeAttribute(QStringLiteral("id"), QStringLiteral("nav"));
    xml.writeAttribute(QStringLiteral("href"), QStringLiteral("nav.xhtml"));
    xml.writeAttribute(QStringLiteral("media-type"), QStringLiteral("application/xhtml+xml"));
    xml.writeAttribute(QStringLiteral("properties"), QStringLiteral("nav"));
    for (int i = 0; i < figures.size(); ++i) {
        xml.writeEmptyElement(QStringLiteral("item"));
        xml.writeAttribute(QStringLiteral("id"), QStringLiteral("figure-%1").arg(i + 1));
        xml.writeAttribute(QStringLiteral("href"), figureName(i));
        xml.writeAttribute(QStringLiteral("media-type"), QStringLiteral("image/png"));
    }
    xml.writeEndElement();
    xml.writeStartElement(QStringLiteral("spine"));
    if (settings.readingDirection!=QStringLiteral("auto"))
        xml.writeAttribute(QStringLiteral("page-progression-direction"),settings.readingDirection);
    xml.writeEmptyElement(QStringLiteral("itemref"));
    xml.writeAttribute(QStringLiteral("idref"), QStringLiteral("content"));
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) return false;
    QByteArray nav;
    QXmlStreamWriter n(&nav);
    n.writeStartDocument();
    n.writeStartElement(QStringLiteral("html"));
    n.writeDefaultNamespace(QStringLiteral("http://www.w3.org/1999/xhtml"));
    n.writeNamespace(QStringLiteral("http://www.idpf.org/2007/ops"), QStringLiteral("epub"));
    const bool ar=settings.languageTag==QStringLiteral("ar");
    const QString contentsTitle=ar?QStringLiteral("المحتويات"):QStringLiteral("Contents");
    n.writeAttribute(QStringLiteral("lang"), ar?QStringLiteral("ar"):QStringLiteral("en"));
    if (settings.readingDirection!=QStringLiteral("auto")) n.writeAttribute(QStringLiteral("dir"),settings.readingDirection);
    n.writeStartElement(QStringLiteral("head"));
    n.writeTextElement(QStringLiteral("title"), contentsTitle);
    n.writeEndElement();
    n.writeStartElement(QStringLiteral("body"));
    n.writeStartElement(QStringLiteral("nav"));
    n.writeAttribute(QStringLiteral("epub:type"), QStringLiteral("toc"));
    n.writeTextElement(QStringLiteral("h1"), contentsTitle);
    n.writeStartElement(QStringLiteral("ol"));
    auto navLink = [&n](const QString &target, const QString &label) {
        n.writeStartElement(QStringLiteral("li"));
        n.writeStartElement(QStringLiteral("a"));
        n.writeAttribute(QStringLiteral("href"), QStringLiteral("book.xhtml#") + target);
        n.writeAttribute(QStringLiteral("dir"), label.isRightToLeft() ? QStringLiteral("rtl") : QStringLiteral("ltr"));
        n.writeCharacters(label);
        n.writeEndElement();
        n.writeEndElement();
    };
    for (qsizetype i = 0; i < pages.size(); ++i) {
        bool found = false;
        for (qsizetype j = 0; j < pages.at(i).size(); ++j) {
            const QJsonObject item = pages.at(i).at(j).toObject();
            const QString label = item.value(QStringLiteral("text")).toString().simplified().left(256);
            if (!headingLevel(item) || label.isEmpty()) continue;
            navLink(headingAnchor(i,j), label);
            found = true;
        }
        if (!found) {
            const QString label=settings.sourceLabels?
                (ar?QStringLiteral("الصفحة الأصلية %1"):QStringLiteral("Source page %1")).arg(settings.sourcePages.value(i,int(i+1))):
                (ar?QStringLiteral("صفحة %1"):QStringLiteral("Page %1")).arg(i+1);
            navLink(QStringLiteral("page-%1").arg(i+1),label);
        }
    }
    n.writeEndElement();
    n.writeEndElement();
    n.writeEndElement();
    n.writeEndElement();
    n.writeEndDocument();
    if (n.hasError()) return false;
    QVector<ZipEntry> entries{
        {"mimetype", "application/epub+zip"},
        {"META-INF/container.xml", R"(<?xml version="1.0" encoding="UTF-8"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OEBPS/package.opf" media-type="application/oebps-package+xml"/></rootfiles></container>)"},
        {"OEBPS/package.opf", opf},
        {"OEBPS/book.xhtml", content},
        {"OEBPS/nav.xhtml", nav}
    };
    for (int i = 0; i < figures.size(); ++i)
        entries.append({(QStringLiteral("OEBPS/") + figureName(i)).toUtf8(), figures.at(i).png});
    return writeStoredZip(output, entries);
}
}

namespace BookProject {
QJsonObject readObject(const QString &path) {
    const QFileInfo info(path);
    QFile file(path);
    if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly) ||
        file.size()<=0 || file.size()>maxPageBytes) return {};
    const QByteArray bytes=file.read(maxPageBytes+1);
    if (bytes.size()>maxPageBytes || !file.atEnd() || file.error()!=QFileDevice::NoError) return {};
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &error);
    return error.error == QJsonParseError::NoError && doc.isObject() ? doc.object() : QJsonObject{};
}
bool writeObject(const QString &path, const QJsonObject &object) {
    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return data.size() <= maxPageBytes && writeBytes(path, data);
}
QString pagePath(const QString &folder, int page, const QString &extension) {
    return QDir(folder).filePath(QStringLiteral("page-%1.%2").arg(page + 1, 6, 10, QLatin1Char('0')).arg(extension));
}
QJsonObject manifest(const QString &folder) {
    const QJsonObject result = readObject(QDir(folder).filePath(QStringLiteral("book.json")));
    const QJsonValue schema=result.value(QStringLiteral("schema"));
    const QJsonValue pages=result.value(QStringLiteral("pageCount"));
    const int count=pages.toInt();
    if (!schema.isDouble() || schema.toDouble()!=1 || !pages.isDouble() ||
        pages.toDouble()!=count || count<1 || count>100000 || QFileInfo(folder).isSymLink())
        return {};
    return result;
}
QJsonArray exportPageOrder(const QJsonObject &project) {
    const int count = project.value(QStringLiteral("pageCount")).toInt();
    if (count < 1 || count > 100000) return {};
    QJsonArray order;
    if (!project.contains(QStringLiteral("exportPageOrder"))) {
        for (int i = 0; i < count; ++i) order.append(i);
        return order;
    }
    const QJsonValue saved = project.value(QStringLiteral("exportPageOrder"));
    if (!saved.isArray()) return {};
    order = saved.toArray();
    if (order.isEmpty() || order.size() > count) return {};
    QSet<int> seen;
    for (const QJsonValue &v : order) {
        if (!v.isDouble() || !std::isfinite(v.toDouble()) || v.toDouble() < 0 || v.toDouble() >= count) return {};
        const int index = v.toInt();
        if (v.toDouble() != index || seen.contains(index)) return {};
        seen.insert(index);
    }
    return order;
}
bool saveExportPageOrder(const QString &folder, const QVariantList &order) {
    QJsonObject project = manifest(folder);
    if (project.isEmpty() || QFileInfo(folder).isSymLink() || order.isEmpty() ||
        order.size() > project.value(QStringLiteral("pageCount")).toInt()) return false;
    project.insert(QStringLiteral("exportPageOrder"), QJsonArray::fromVariantList(order));
    if (exportPageOrder(project).isEmpty()) return false;
    return writeObject(QDir(folder).filePath(QStringLiteral("book.json")), project);
}
bool saveBookMetadata(const QString &folder, const QVariantMap &metadata) {
    QJsonObject project=manifest(folder);
    if (project.isEmpty() || QFileInfo(folder).isSymLink()) return false;
    QJsonObject fields=QJsonObject::fromVariantMap(metadata);
    if (!validBookMetadata(fields)) return false;
    for (auto it=fields.begin();it!=fields.end();++it) it.value()=it.value().toString().trimmed();
    project.insert(QStringLiteral("bookMetadata"),fields);
    return writeObject(QDir(folder).filePath(QStringLiteral("book.json")),project);
}
QString sourceDigest(const QString &path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}
namespace {
bool copyVerifiedSource(const QString &input, const QString &destination, const QString &digest) {
    const QFileInfo target(destination);
    if (target.exists() || target.isSymLink() ||
        !QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(digest).hasMatch()) return false;
    QFile source(input);
    if (!source.open(QIODevice::ReadOnly) || source.size() <= 0 || source.size() > 8LL * 1024 * 1024 * 1024) return false;
    const qint64 expectedBytes = source.size();
    qint64 copiedBytes = 0;
    QSaveFile output(target.absoluteFilePath());
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(1024 * 1024, '\0');
    while (!source.atEnd()) {
        const qint64 n = source.read(chunk.data(), chunk.size());
        if (n <= 0 || n > expectedBytes - copiedBytes || output.write(chunk.constData(), n) != n) return false;
        hash.addData(QByteArrayView(chunk.constData(), n));
        copiedBytes += n;
    }
    if (copiedBytes != expectedBytes || QString::fromLatin1(hash.result().toHex()) != digest) return false;
    source.close();
    const QFileInfo freshTarget(destination);
    if (freshTarget.exists() || freshTarget.isSymLink()) return false;
    return output.commit();
}
}
bool retainSource(const QString &input, const QString &folder, const QString &digest) {
    const QFileInfo target(QDir(folder).filePath(QStringLiteral("source.pdf")));
    if (target.isSymLink() || digest.isEmpty()) return false;
    if (target.exists()) return target.isFile() && sourceDigest(target.absoluteFilePath()) == digest;
    return copyVerifiedSource(input, target.absoluteFilePath(), digest);
}
bool publishSourceVersion(const QString &input, const QString &folder, const QString &name, const QString &digest) {
    if (!QFileInfo(folder).isDir() || QFileInfo(folder).isSymLink() ||
        !QRegularExpression(QStringLiteral("^source-[a-f0-9-]{36}\\.pdf$")).match(name).hasMatch()) return false;
    return copyVerifiedSource(input, QDir(folder).filePath(name), digest);
}
int spreadSplitColumn(const QImage &source, int spreadOrder) {
    if (spreadOrder < 1 || spreadOrder > 4 || source.isNull() || source.width() < 2 ||
        qint64(source.width()) * 10 < qint64(source.height()) * 11) return 0;
    const int center = source.width() / 2;
    if (spreadOrder <= 2) return center;
    // A conservative dark vertical binding shadow in the middle third. A
    // narrow line or ambiguous/non-dark gutter falls back to the center.
    const QImage sample = source.scaled(480, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_Grayscale8);
    const int w = sample.width(), h = sample.height();
    if (w < 100 || h < 60) return center;
    const int y0 = h / 10, y1 = h - y0;
    QVector<int> dark(w, 0);
    for (int y = y0; y < y1; ++y) {
        const uchar *row = sample.constScanLine(y);
        for (int x = w / 4; x < 3 * w / 4; ++x)
            if (row[x] < 100) ++dark[x];
    }
    const int minDark = (y1 - y0) * 4 / 5;
    const int minRun = qMax(2, w / 100), maxRun = w / 12;
    int candidate = -1;
    for (int x = w / 3; x <= 2 * w / 3;) {
        if (dark[x] < minDark) { ++x; continue; }
        const int first = x;
        while (x <= 2 * w / 3 && dark[x] >= minDark) ++x;
        const int length = x - first;
        if (length < minRun) continue;
        if (length > maxRun || first == w / 3 || x > 2 * w / 3 || candidate >= 0) return center;
        // Both sides should be mostly light in nearby columns.
        const int offset = qMax(2, w / 40);
        if (dark[first - offset] > (y1-y0)/3 || dark[x + offset] > (y1-y0)/3) return center;
        candidate = (first + x) / 2;
    }
    return candidate < 0 ? center : qBound(1, qRound(double(candidate) * source.width() / w), source.width()-1);
}
bool retainPhotos(const QStringList &inputs, const QString &folder, int spreadOrder, QStringList &retained, const QVariantMap &settings, const std::function<bool()> &cancelled,
                  const QHash<QString, QString> &entryNames) {
    retained.clear();
    if (inputs.isEmpty() || inputs.size() > 10000 || spreadOrder < 0 || spreadOrder > 4) return false;
    QDir project(folder);
    const QString target = project.filePath(QStringLiteral("originals"));
    if (!QFileInfo(folder).isDir() || QFileInfo(folder).isSymLink() ||
        QFileInfo(target).exists() || QFileInfo(target).isSymLink()) return false;
    qint64 total = 0;
    for (const QString &path : inputs) {
        if (cancelled && cancelled()) return false;
        const QFileInfo info(path);
        if (!info.isFile() || !info.isReadable() || info.size() <= 0 ||
            info.size() > 256LL * 1024 * 1024 ||
            info.size() > 4LL * 1024 * 1024 * 1024 - total) return false;
        total += info.size();
    }
    const QStorageInfo storage(folder);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() >= 0 &&
        storage.bytesAvailable() < total + 64LL * 1024 * 1024) return false;
    QTemporaryDir staging(project.filePath(QStringLiteral(".photos-XXXXXX")));
    if (!staging.isValid()) return false;
    QDir stage(staging.path());
    QJsonArray entries;
    QStringList names;
    QByteArray chunk(1024 * 1024, '\0');
    qint64 copied = 0;
    int firstPage = 0;
    for (qsizetype i = 0; i < inputs.size(); ++i) {
        if (cancelled && cancelled()) return false;
        const QString input = inputs.at(i);
        QImageReader probe(input);
        probe.setAutoTransform(true);
        const QByteArray format = probe.format().toLower();
        const QSize size = probe.size();
        if (!probe.canRead() || !size.isValid() ||
            qint64(size.width()) * size.height() > 64000000) return false;
        // Generated names only. No external basename is used as a path.
        const QString suffix = QString::fromLatin1(format);
        if (!QRegularExpression(QStringLiteral("^[a-z0-9]{1,8}$")).match(suffix).hasMatch()) return false;
        const QString name = QStringLiteral("photo-%1.%2").arg(i + 1, 6, 10, QLatin1Char('0')).arg(suffix);
        QFile source(input);
        QFile output(stage.filePath(name));
        if (!source.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
        const qint64 expected = source.size();
        if (expected <= 0 || expected > 256LL * 1024 * 1024) return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 fileBytes = 0;
        while (!source.atEnd()) {
            if (cancelled && cancelled()) return false;
            const qint64 n = source.read(chunk.data(), chunk.size());
            if (n <= 0 || n > expected - fileBytes ||
                n > 4LL * 1024 * 1024 * 1024 - copied ||
                output.write(chunk.constData(), n) != n) return false;
            hash.addData(QByteArrayView(chunk.constData(), n));
            fileBytes += n;
            copied += n;
        }
        if (fileBytes != expected || !output.flush()) return false;
        output.close();
        // Validate the retained copy and determine its actual orientation, as
        // the PDF importer does, so two-page spread metadata is consistent.
        QImageReader reader(stage.filePath(name));
        reader.setAutoTransform(true);
        const QImage image = reader.read();
        if (image.isNull()) return false;
        const bool split = spreadSplitColumn(image, spreadOrder) > 0;
        const int pages = split ? 2 : 1;
        entries.append(QJsonObject{{QStringLiteral("file"), name},
            {QStringLiteral("name"), entryNames.value(input, QFileInfo(input).fileName()).left(512)},
            {QStringLiteral("sha256"), QString::fromLatin1(hash.result().toHex())},
            {QStringLiteral("bytes"), double(fileBytes)},
            {QStringLiteral("firstPage"), firstPage}, {QStringLiteral("pages"), pages}});
        firstPage += pages;
        names.append(name);
    }
    if (cancelled && cancelled()) return false;
    if (!writeObject(stage.filePath(QStringLiteral("index.json")),
            {{QStringLiteral("schema"), 1}, {QStringLiteral("spreadOrder"), spreadOrder},
             {QStringLiteral("photos"), entries}, {QStringLiteral("settings"), QJsonObject::fromVariantMap(settings)}})) return false;
    if (cancelled && cancelled()) return false;
    if (!project.rename(QFileInfo(staging.path()).fileName(), QStringLiteral("originals"))) return false;
    staging.setAutoRemove(false);
    for (const QString &name : names) retained.append(QDir(target).filePath(name));
    return true;
}
bool validScanProfile(const QJsonObject &profile) {
    for (const QString &key:{QStringLiteral("defaultEnhancement"),QStringLiteral("defaultSegmentation")}) {
        if (!profile.contains(key)) continue;
        const QJsonValue v=profile.value(key);
        if (!v.isDouble() || v.toDouble()!=v.toInt()) return false;
        const int n=v.toInt();
        if (key==QStringLiteral("defaultEnhancement") && (n<0 || n>9)) return false;
        if (key==QStringLiteral("defaultSegmentation") && n!=3 && n!=6 && n!=11) return false;
    }
    for (const QString &key:{QStringLiteral("autoBow"),QStringLiteral("qualityReview")})
        if (profile.contains(key) && !profile.value(key).isBool()) return false;
    return true;
}
namespace {
// A bounded tile-percentile model of bright local background. This is
// illumination evidence, not a segmentation or a measurement of OCR accuracy.
constexpr int illuminationGrid=8;
QVector<int> illuminationLevels(const QImage &gray) {
    if (gray.isNull() || gray.width()<32 || gray.height()<32) return {};
    QVector<int> levels(illuminationGrid*illuminationGrid,255);
    for (int gy=0;gy<illuminationGrid;++gy) for (int gx=0;gx<illuminationGrid;++gx) {
        int histogram[256]{},count=0;
        for (int y=gy*gray.height()/illuminationGrid;y<(gy+1)*gray.height()/illuminationGrid;y+=2) {
            const uchar *row=gray.constScanLine(y);
            for (int x=gx*gray.width()/illuminationGrid;x<(gx+1)*gray.width()/illuminationGrid;x+=2) {
                ++histogram[row[x]]; ++count;
            }
        }
        int sum=0;
        for (int v=0;v<256;++v) {
            sum+=histogram[v];
            if (sum*100>=count*85) { levels[gy*illuminationGrid+gx]=v; break; }
        }
    }
    return levels;
}
double localIllumination(const QVector<int> &levels,int x,int y,int w,int h) {
    const double px=qBound(0.0,(x+.5)*illuminationGrid/w-.5,double(illuminationGrid-1));
    const double py=qBound(0.0,(y+.5)*illuminationGrid/h-.5,double(illuminationGrid-1));
    const int ix=int(px),iy=int(py),nx=qMin(ix+1,illuminationGrid-1),ny=qMin(iy+1,illuminationGrid-1);
    const double fx=px-ix,fy=py-iy;
    return (levels[iy*illuminationGrid+ix]*(1-fx)+levels[iy*illuminationGrid+nx]*fx)*(1-fy)
         + (levels[ny*illuminationGrid+ix]*(1-fx)+levels[ny*illuminationGrid+nx]*fx)*fy;
}
}
QJsonObject scanQuality(const QImage &source) {
    if (source.isNull() || source.width()<32 || source.height()<32) return {};
    // Do not upscale tiny originals or treat transparent pixels as black ink.
    const QImage sample=(source.width()>320 || source.height()>320)?
        source.scaled(320,320,Qt::KeepAspectRatio,Qt::SmoothTransformation):source;
    if (sample.isNull()) return {};
    QImage opaque(sample.size(),QImage::Format_RGB32);
    if (opaque.isNull()) return {};
    opaque.fill(Qt::white);
    {
        QPainter painter(&opaque);
        if (!painter.isActive()) return {};
        painter.drawImage(0,0,sample);
    }
    const QImage gray=opaque.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull()) return {};
    const int w=gray.width(),h=gray.height();
    if (w<16 || h<16) return {};
    int histogram[256]{};
    qint64 count=0,dark=0,light=0,edgeInk=0,edgeCount=0;
    for (int y=2;y<h-2;++y) {
        const uchar *row=gray.constScanLine(y);
        for (int x=2;x<w-2;++x) {
            const int v=row[x];
            ++histogram[v]; ++count;
            if (v<80) ++dark;
            if (v>245) ++light;
            if (x<w/20 || x>=w-w/20 || y<h/20 || y>=h-h/20) {
                ++edgeCount;
                if (v<80) ++edgeInk;
            }
        }
    }
    if (!count) return {};
    const auto percentile=[&](int p) {
        qint64 sum=0;
        for (int i=0;i<256;++i) {
            sum+=histogram[i];
            if (sum*100>=count*p) return i;
        }
        return 255;
    };
    const int contrast=percentile(95)-percentile(5);
    // The wider percentile span gives sparse text a chance to contribute
    // without letting an isolated black pixel define the entire scan.
    const int sparseContrast=percentile(99)-percentile(1);
    qint64 edgeSum=0,edgeSamples=0;
    for (int y=1;y<h;++y) {
        const uchar *row=gray.constScanLine(y),*above=gray.constScanLine(y-1);
        for (int x=1;x<w;++x) {
            edgeSum+=qAbs(int(row[x])-int(row[x-1]))+qAbs(int(row[x])-int(above[x]));
            edgeSamples+=2;
        }
    }
    const int edgeStrength=edgeSamples?int((edgeSum*100+edgeSamples/2)/edgeSamples):0;
    const int inkPercent=int(dark*100/count),whitePercent=int(light*100/count);
    const int edgePercent=edgeCount?int(edgeInk*100/edgeCount):0;
    QVector<int> levels=illuminationLevels(gray);
    std::sort(levels.begin(),levels.end());
    const int illuminationSpread=levels.size()==illuminationGrid*illuminationGrid?
        levels.at(56)-levels.at(7):0;
    return {{QStringLiteral("contrast"),contrast},{QStringLiteral("sparseContrast"),sparseContrast},
        {QStringLiteral("edgeStrength"),edgeStrength},{QStringLiteral("darkPercent"),inkPercent},
        {QStringLiteral("illuminationSpread"),illuminationSpread},
        {QStringLiteral("unevenIllumination"),illuminationSpread>=50},
        {QStringLiteral("whitePercent"),whitePercent},{QStringLiteral("edgeDarkPercent"),edgePercent},
        {QStringLiteral("lowContrast"),contrast<35 && sparseContrast<35},{QStringLiteral("mostlyDark"),inkPercent>60},
        {QStringLiteral("mostlyWhite"),whitePercent>98},{QStringLiteral("darkEdges"),edgeCount>0 && edgePercent>35}};
}
QVariantMap pendingPhotoImport(const QString &folder) {
    const QDir dir(folder);
    if (!QFileInfo(folder).isDir() || QFileInfo(folder).isSymLink() ||
        QFileInfo(dir.filePath(QStringLiteral("book.json"))).exists() ||
        QFileInfo(dir.filePath(QStringLiteral("book.json"))).isSymLink()) return {};
    const QStringList contents = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    if (!contents.contains(QStringLiteral("originals")) || contents.size() > 2 ||
        (contents.size() == 2 && !contents.contains(QStringLiteral("source.pdf")))) return {};
    const QFileInfo originalDir(dir.filePath(QStringLiteral("originals")));
    if (!originalDir.isDir() || originalDir.isSymLink() ||
        QFileInfo(dir.filePath(QStringLiteral("source.pdf"))).isSymLink()) return {};
    const QJsonObject index = readObject(QDir(originalDir.absoluteFilePath()).filePath(QStringLiteral("index.json")));
    const QJsonObject settings = index.value(QStringLiteral("settings")).toObject();
    const QJsonArray photos = index.value(QStringLiteral("photos")).toArray();
    const QString languages = settings.value(QStringLiteral("languages")).toString();
    const int dpi = settings.value(QStringLiteral("dpi")).toInt();
    const int order = index.value(QStringLiteral("spreadOrder")).toInt();
    if (index.value(QStringLiteral("schema")).toInt() != 1 || photos.isEmpty() || photos.size() > 10000 ||
        !QRegularExpression(QStringLiteral("^[A-Za-z0-9_+.-]{1,100}$")).match(languages).hasMatch() ||
        dpi < 100 || dpi > 300 || !index.value(QStringLiteral("spreadOrder")).isDouble() || order < 0 || order > 4 ||
        !settings.value(QStringLiteral("clean")).isBool() || !validScanProfile(settings)) return {};
    QVariantMap result = settings.toVariantMap();
    result.insert(QStringLiteral("spreadOrder"), order);
    result.insert(QStringLiteral("photoCount"), photos.size());
    result.insert(QStringLiteral("pendingImport"), true);
    return result;
}
static bool verifyRetainedPhotos(const QString &folder, QStringList &retained, int *pageCount = nullptr) {
    if (pageCount) *pageCount = 0;
    retained.clear();
    const QFileInfo directory(QDir(folder).filePath(QStringLiteral("originals")));
    if (!directory.isDir() || directory.isSymLink()) return false;
    const QDir originals(directory.absoluteFilePath());
    const QJsonObject index = readObject(originals.filePath(QStringLiteral("index.json")));
    const QJsonArray photos = index.value(QStringLiteral("photos")).toArray();
    const QJsonValue spreadOrder = index.value(QStringLiteral("spreadOrder"));
    if (index.value(QStringLiteral("schema")).toInt() != 1 || photos.isEmpty() || photos.size() > 10000 ||
        !spreadOrder.isDouble() || spreadOrder.toDouble() != spreadOrder.toInt() ||
        spreadOrder.toInt() < 0 || spreadOrder.toInt() > 4) return false;
    qint64 total = 0;
    int expectedPage = 0;
    QStringList verified;
    for (qsizetype i = 0; i < photos.size(); ++i) {
        const QJsonObject photo = photos.at(i).toObject();
        const QString name = photo.value(QStringLiteral("file")).toString();
        const QString prefix = QStringLiteral("photo-%1.").arg(i+1,6,10,QLatin1Char('0'));
        const QString suffix = name.mid(prefix.size());
        if (!name.startsWith(prefix) ||
            !QRegularExpression(QStringLiteral("^[a-z0-9]{1,8}$")).match(suffix).hasMatch()) return false;
        const QFileInfo file(originals.filePath(name));
        const int pages = photo.value(QStringLiteral("pages")).toInt();
        const QString digest = photo.value(QStringLiteral("sha256")).toString();
        if (!file.isFile() || file.isSymLink() || file.size() <= 0 ||
            file.size() > 256LL*1024*1024 || file.size() > 4LL*1024*1024*1024-total ||
            photo.value(QStringLiteral("bytes")).toDouble() != double(file.size()) ||
            !photo.value(QStringLiteral("firstPage")).isDouble() ||
            photo.value(QStringLiteral("firstPage")).toDouble() != expectedPage ||
            !photo.value(QStringLiteral("pages")).isDouble() ||
            photo.value(QStringLiteral("pages")).toDouble() != pages ||
            (pages != 1 && pages != 2) || (spreadOrder.toInt() == 0 && pages != 1) ||
            !QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(digest).hasMatch() ||
            sourceDigest(file.absoluteFilePath()) != digest) return false;
        QImageReader reader(file.absoluteFilePath());
        reader.setAutoTransform(true);
        const QSize size = reader.size();
        if (!reader.canRead() || !size.isValid() || qint64(size.width()) * size.height() > 64000000) return false;
        const QImage decoded=reader.read();
        if (decoded.isNull() || qint64(decoded.width())*decoded.height()>64000000 ||
            (spreadSplitColumn(decoded,spreadOrder.toInt())>0 ? 2 : 1)!=pages) return false;
        total += file.size();
        expectedPage += pages;
        verified.append(file.absoluteFilePath());
    }
    const QStringList contents = originals.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    if (contents.size() != verified.size() + 1 || !contents.contains(QStringLiteral("index.json"))) return false;
    retained = verified;
    if (pageCount) *pageCount = expectedPage;
    return !retained.isEmpty();
}
bool verifyOriginalPhotos(const QString &folder, QStringList &retained, int &mappedPages) {
    retained.clear();
    mappedPages = 0;
    const QFileInfo directory(QDir(folder).filePath(QStringLiteral("originals")));
    if (!directory.isDir() || directory.isSymLink()) return false;
    const QDir originals(directory.absoluteFilePath());
    const QJsonObject index = readObject(originals.filePath(QStringLiteral("index.json")));
    const QJsonArray photos = index.value(QStringLiteral("photos")).toArray();
    const QJsonValue order = index.value(QStringLiteral("spreadOrder"));
    if (index.value(QStringLiteral("schema")).toInt() != 1 || photos.isEmpty() ||
        photos.size() > 10000 || !order.isDouble() || order.toDouble() != order.toInt() ||
        order.toInt() < 0 || order.toInt() > 4) return false;
    qint64 total = 0;
    int expectedPage = 0;
    QStringList verified;
    for (qsizetype i = 0; i < photos.size(); ++i) {
        const QJsonObject photo = photos.at(i).toObject();
        const QString name = photo.value(QStringLiteral("file")).toString();
        const QString prefix = QStringLiteral("photo-%1.").arg(i + 1, 6, 10, QLatin1Char('0'));
        const QString suffix = name.mid(prefix.size());
        const QFileInfo file(originals.filePath(name));
        const int pages = photo.value(QStringLiteral("pages")).toInt();
        const QString digest = photo.value(QStringLiteral("sha256")).toString();
        if (!name.startsWith(prefix) ||
            !QRegularExpression(QStringLiteral("^[a-z0-9]{1,8}$")).match(suffix).hasMatch() ||
            !file.isFile() || file.isSymLink() || file.size() <= 0 ||
            file.size() > 256LL * 1024 * 1024 || file.size() > 4LL * 1024 * 1024 * 1024 - total ||
            photo.value(QStringLiteral("bytes")).toDouble() != double(file.size()) ||
            !photo.value(QStringLiteral("firstPage")).isDouble() ||
            photo.value(QStringLiteral("firstPage")).toDouble() != expectedPage ||
            !photo.value(QStringLiteral("pages")).isDouble() ||
            photo.value(QStringLiteral("pages")).toDouble() != pages ||
            (pages != 1 && pages != 2) || (order.toInt() == 0 && pages != 1) ||
            !QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(digest).hasMatch() ||
            sourceDigest(file.absoluteFilePath()) != digest) return false;
        QImageReader reader(file.absoluteFilePath());
        reader.setAutoTransform(true);
        const QSize size = reader.size();
        if (!reader.canRead() || !size.isValid() || qint64(size.width()) * size.height() > 64000000) return false;
        const QImage decoded=reader.read();
        if (decoded.isNull() || qint64(decoded.width())*decoded.height()>64000000 ||
            (spreadSplitColumn(decoded,order.toInt())>0 ? 2 : 1)!=pages) return false;
        total += file.size();
        expectedPage += pages;
        verified.append(file.absoluteFilePath());
    }
    const QStringList contents = originals.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    if (contents.size() != verified.size() + 1 || !contents.contains(QStringLiteral("index.json"))) return false;
    mappedPages = expectedPage;
    retained = verified;
    return !retained.isEmpty();
}
bool recoverPhotos(const QString &folder, QStringList &retained, QVariantMap &settings) {
    retained.clear();
    settings = pendingPhotoImport(folder);
    if (settings.isEmpty()) return false;
    int mappedPages = 0;
    return verifyOriginalPhotos(folder, retained, mappedPages);
}
bool verifyAppendedPhotoBatches(const QString &folder, const QJsonObject &project) {
    const QDir root(folder);
    const auto hasUnindexedBatch = [&root](const QSet<QString> &indexed) {
        static const QRegularExpression pattern(QStringLiteral("^photos-[A-Za-z0-9]{6}$"));
        const QStringList directories = root.entryList(QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QString &name : directories)
            if (pattern.match(name).hasMatch() && !indexed.contains(name.toCaseFolded())) return true;
        return false;
    };
    if (!project.contains(QStringLiteral("appendedPhotoBatches"))) return !hasUnindexedBatch({});
    const QJsonValue raw = project.value(QStringLiteral("appendedPhotoBatches"));
    if (!raw.isArray() || raw.toArray().size() > 10000 || QFileInfo(folder).isSymLink()) return false;
    QSet<QString> names;
    int previousEnd = 0;
    const int total = project.value(QStringLiteral("pageCount")).toInt();
    for (const QJsonValue &value : raw.toArray()) {
        if (!value.isObject()) return false;
        const QJsonObject batch = value.toObject();
        const QString name = batch.value(QStringLiteral("folder")).toString();
        const QString digest = batch.value(QStringLiteral("indexSha256")).toString();
        const int first = batch.value(QStringLiteral("firstPage")).toInt();
        const int pages = batch.value(QStringLiteral("pageCount")).toInt();
        if (!QRegularExpression(QStringLiteral("^photos-[A-Za-z0-9]{6}$")).match(name).hasMatch() ||
            names.contains(name.toCaseFolded()) ||
            !QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(digest).hasMatch() ||
            !batch.value(QStringLiteral("firstPage")).isDouble() || batch.value(QStringLiteral("firstPage")).toDouble() != first ||
            !batch.value(QStringLiteral("pageCount")).isDouble() || batch.value(QStringLiteral("pageCount")).toDouble() != pages ||
            first < previousEnd || first < 0 || first >= total || pages < 1 || pages > total-first) return false;
        const QString path = QDir(folder).filePath(name);
        if (!QFileInfo(path).isDir() || QFileInfo(path).isSymLink() ||
            sourceDigest(QDir(path).filePath(QStringLiteral("originals/index.json"))) != digest) return false;
        QStringList photos;
        int actualPages = 0;
        if (!verifyRetainedPhotos(path, photos, &actualPages) || actualPages != pages) return false;
        names.insert(name.toCaseFolded());
        previousEnd = first + pages;
    }
    return !hasUnindexedBatch(names);
}
QString projectSource(const QString &folder, const QJsonObject &project) {
    if (project.contains(QStringLiteral("sourceVersion"))) {
        const QString name = project.value(QStringLiteral("sourceVersion")).toString();
        if (!QRegularExpression(QStringLiteral("^source-[a-f0-9-]{36}\\.pdf$")).match(name).hasMatch()) return {};
        const QFileInfo version(QDir(folder).filePath(name));
        return version.isFile() && !version.isSymLink() ? version.absoluteFilePath() : QString();
    }
    const QFileInfo retained(QDir(folder).filePath(QStringLiteral("source.pdf")));
    // Prefer the retained copy, even when the previous external path still exists.
    // recognizeBook independently verifies its recorded digest.
    if (retained.isFile() && !retained.isSymLink()) return retained.absoluteFilePath();
    if (project.value(QStringLiteral("retainedSource")).toBool()) return {};
    // Older PDF projects may have only an external source.
    return project.value(QStringLiteral("source")).toString();
}
QVariantList suggestPageCorners(const QImage &source) {
    if (source.isNull()) return {};
    const QImage sample = source.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_Grayscale8);
    const int w = sample.width(), h = sample.height();
    if (w < 80 || h < 80) return {};
    // Conservative bright-sheet proposal for a single page surrounded by a
    // dark background. No automatic crop is performed by this detector.
    int histogram[256]{};
    double sum = 0;
    for (int y = 0; y < h; ++y) {
        const uchar *row = sample.constScanLine(y);
        for (int x = 0; x < w; ++x) { ++histogram[row[x]]; sum += row[x]; }
    }
    int darkCount = 0, threshold = 0;
    double darkSum = 0, best = 0;
    const int total = w * h;
    for (int t = 0; t < 255; ++t) {
        darkCount += histogram[t]; darkSum += double(t) * histogram[t];
        const int lightCount = total - darkCount;
        if (!darkCount || !lightCount) continue;
        const double delta = darkSum / darkCount - (sum - darkSum) / lightCount;
        const double score = double(darkCount) * lightCount * delta * delta;
        if (score > best) { best = score; threshold = t; }
    }
    if (best <= 0 || threshold > 210) return {};
    const int cutoff = qMax(100, threshold + 1);
    // Find largest connected bright component; interior printed marks are
    // allowed, but the outside boundary must remain substantially connected.
    QVector<uchar> visited(total, 0);
    QVector<int> queue, component;
    queue.reserve(total);
    auto bright = [&](int p) { return sample.constScanLine(p / w)[p % w] >= cutoff; };
    for (int seed = 0; seed < total; ++seed) {
        if (visited[seed] || !bright(seed)) continue;
        queue.clear(); queue.append(seed); visited[seed] = 1;
        for (qsizetype head = 0; head < queue.size(); ++head) {
            const int p = queue.at(head), x = p % w, y = p / w;
            const int candidates[4] = {x > 0 ? p - 1 : -1, x + 1 < w ? p + 1 : -1,
                                       y > 0 ? p - w : -1, y + 1 < h ? p + w : -1};
            for (int n : candidates) if (n >= 0 && !visited[n] && bright(n)) {
                visited[n] = 1; queue.append(n);
            }
        }
        if (queue.size() > component.size()) component = queue;
    }
    if (component.size() < total * 0.25 || component.size() > total * 0.90) return {};
    QVector<int> left(h, w), right(h, -1), top(w, h), bottom(w, -1);
    int xmin = w, xmax = -1, ymin = h, ymax = -1;
    for (int p : component) {
        const int x = p % w, y = p / w;
        left[y] = qMin(left[y], x); right[y] = qMax(right[y], x);
        top[x] = qMin(top[x], y); bottom[x] = qMax(bottom[x], y);
        xmin = qMin(xmin, x); xmax = qMax(xmax, x);
        ymin = qMin(ymin, y); ymax = qMax(ymax, y);
    }
    if (xmin < 2 || ymin < 2 || xmax > w - 3 || ymax > h - 3 ||
        xmax - xmin < w * 0.40 || ymax - ymin < h * 0.40) return {};
    // Regress side boundaries over the central 50% of their spans, away
    // from the corners. Reject curved/jagged boundaries and extreme slopes.
    struct Line { double slope = 0, intercept = 0; bool valid = false; };
    auto fit = [](const QVector<int> &edge, int from, int to, int invalid) {
        Line result;
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int n = 0;
        for (int x = from; x <= to; ++x) {
            if (edge.at(x) == invalid) continue;
            const double y = edge.at(x);
            sx += x; sy += y; sxx += double(x) * x; sxy += x * y; ++n;
        }
        const double d = n * sxx - sx * sx;
        if (n < 20 || n < (to - from + 1) * 0.9 || d <= 0) return result;
        result.slope = (n * sxy - sx * sy) / d;
        result.intercept = (sy - result.slope * sx) / n;
        if (qAbs(result.slope) > 0.45) return result;
        double residual = 0;
        for (int x = from; x <= to; ++x)
            if (edge.at(x) != invalid) residual += qAbs(edge.at(x) - (result.slope * x + result.intercept));
        result.valid = residual / n <= 2.5;
        return result;
    };
    const int xpad = (xmax - xmin) / 4, ypad = (ymax - ymin) / 4;
    const Line l = fit(left, ymin + ypad, ymax - ypad, w);
    const Line r = fit(right, ymin + ypad, ymax - ypad, -1);
    const Line t = fit(top, xmin + xpad, xmax - xpad, h);
    const Line b = fit(bottom, xmin + xpad, xmax - xpad, -1);
    if (!l.valid || !r.valid || !t.valid || !b.valid) return {};
    auto intersection = [](const Line &vertical, const Line &horizontal) {
        const double x = (vertical.intercept + vertical.slope * horizontal.intercept) /
                         (1 - vertical.slope * horizontal.slope);
        return QPointF(x, horizontal.slope * x + horizontal.intercept);
    };
    QPolygonF quad;
    quad << intersection(l,t) << intersection(r,t) << intersection(r,b) << intersection(l,b);
    double area = 0;
    QVariantList points;
    for (int i = 0; i < 4; ++i) {
        const QPointF p = quad.at(i), next = quad.at((i + 1) % 4), last = quad.at((i + 2) % 4);
        const QPointF u = next - p, v = last - next;
        if (p.x() < 1 || p.y() < 1 || p.x() >= w - 1 || p.y() >= h - 1 ||
            u.x() * v.y() - u.y() * v.x() <= 0) return {};
        area += p.x() * next.y() - p.y() * next.x();
        points << p.x() / w << p.y() / h;
    }
    area *= 0.5;
    if (area < total * 0.30 || area > total * 0.90 ||
        component.size() < area * 0.65 || component.size() > area * 1.08) return {};
    return points;
}
QImage rectifyScan(const QImage &source, const QVariantList &corners) {
    if (source.isNull() || corners.size() != 8) return {};
    QPolygonF quad;
    for (int i = 0; i < 4; ++i) {
        bool validX = false, validY = false;
        const double x = corners.at(i * 2).toDouble(&validX);
        const double y = corners.at(i * 2 + 1).toDouble(&validY);
        if (!validX || !validY || !std::isfinite(x) || !std::isfinite(y) ||
            x < 0 || x > 1 || y < 0 || y > 1) return {};
        quad << QPointF(x * source.width(), y * source.height());
    }
    const double minimumEdge = qMax(8.0, qMin(source.width(), source.height()) * 0.03);
    double area = 0;
    for (int i = 0; i < 4; ++i) {
        const QPointF a = quad.at(i), b = quad.at((i + 1) % 4), c = quad.at((i + 2) % 4);
        const QPointF u = b - a, v = c - b;
        const double cross = u.x() * v.y() - u.y() * v.x();
        if (QLineF(a, b).length() < minimumEdge || cross < minimumEdge * minimumEdge) return {};
        area += a.x() * b.y() - a.y() * b.x();
    }
    if (area * 0.5 < double(source.width()) * source.height() * 0.03) return {};
    const double width = qMax(QLineF(quad.at(0), quad.at(1)).length(), QLineF(quad.at(3), quad.at(2)).length());
    const double height = qMax(QLineF(quad.at(0), quad.at(3)).length(), QLineF(quad.at(1), quad.at(2)).length());
    const double scale = qMin(1.0, qMin(4096.0 / qMax(width, height), std::sqrt(16e6 / (width * height))));
    const QSize size(qRound(width * scale), qRound(height * scale));
    if (size.width() < 8 || size.height() < 8) return {};
    QPolygonF target;
    target << QPointF(0, 0) << QPointF(size.width(), 0)
           << QPointF(size.width(), size.height()) << QPointF(0, size.height());
    QTransform transform;
    if (!QTransform::quadToQuad(quad, target, transform) || !transform.isInvertible()) return {};
    QImage result(size, QImage::Format_RGB32);
    if (result.isNull()) return {};
    result.fill(Qt::white);
    QPainter painter(&result);
    if (!painter.isActive()) return {};
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setTransform(transform);
    painter.drawImage(QPointF(0, 0), source);
    if (!painter.end()) return {};
    return result;
}
QString bilingualOrderFromOsd(const QString &report) {
    if (report.size()>8192 || report.contains(QChar(0))) return QStringLiteral("eng+ara");
    static const QRegularExpression script(QStringLiteral("^Script:[ \\t]*([A-Za-z]+)[ \\t]*\\r?$"),QRegularExpression::MultilineOption);
    static const QRegularExpression confidence(QStringLiteral("^Script confidence:[ \\t]*([0-9]+(?:\\.[0-9]+)?)[ \\t]*\\r?$"),QRegularExpression::MultilineOption);
    auto scripts=script.globalMatch(report), scores=confidence.globalMatch(report);
    if (!scripts.hasNext() || !scores.hasNext()) return QStringLiteral("eng+ara");
    const auto s=scripts.next(), c=scores.next();
    bool ok=false;
    const double score=c.captured(1).toDouble(&ok);
    if (scripts.hasNext() || scores.hasNext() || !ok || !std::isfinite(score) || score<10 || score>10000)
        return QStringLiteral("eng+ara");
    return s.captured(1)==QStringLiteral("Arabic") ? QStringLiteral("ara+eng") : QStringLiteral("eng+ara");
}
QVariantMap orientationFromOsd(const QString &report) {
    if (report.size()>8192 || report.contains(QChar(0))) return {};
    static const QRegularExpression rotation(QStringLiteral("^Rotate:[ \\t]*(0|90|180|270)[ \\t]*\\r?$"),QRegularExpression::MultilineOption);
    static const QRegularExpression confidence(QStringLiteral("^Orientation confidence:[ \\t]*([0-9]+(?:\\.[0-9]+)?)[ \\t]*\\r?$"),QRegularExpression::MultilineOption);
    auto rotations = rotation.globalMatch(report);
    auto confidences = confidence.globalMatch(report);
    if (!rotations.hasNext() || !confidences.hasNext()) return {};
    const auto r = rotations.next(), c = confidences.next();
    if (rotations.hasNext() || confidences.hasNext()) return {};
    bool ok=false;
    const double score=c.captured(1).toDouble(&ok);
    if (!ok || !std::isfinite(score) || score<15 || score>10000) return {};
    return {{QStringLiteral("rotation"),r.captured(1).toInt()},{QStringLiteral("confidence"),score}};
}
QImage rotateScan(const QImage &source, int degrees) {
    if (source.isNull() || (degrees != 0 && degrees != 90 && degrees != 180 && degrees != 270)) return {};
    if (degrees == 0) return source;
    return source.transformed(QTransform().rotate(degrees), Qt::FastTransformation);
}
int suggestBow(const QImage &source) {
    if (source.isNull() || source.width() < 100 || source.height() < 100) return 0;
    const QImage sample = source.scaled(480,480,Qt::KeepAspectRatio,Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_Grayscale8);
    const int w = sample.width(), h = sample.height();
    if (w < 100 || h < 100) return 0;
    // Test the inverse of the existing monotonic bow transform using a
    // bounded preview. Require ink across the width and multiple text bands.
    const double mid = (h-1)*0.5;
    QList<QPoint> ink;
    int thirds[3]{}, bands[4]{};
    for (int y=h/10; y<h-h/10; ++y) {
        const uchar *row=sample.constScanLine(y);
        for (int x=w/10; x<w-w/10; ++x) {
            if (row[x]>=105) continue;
            ink.append(QPoint(x,y));
            ++thirds[qMin(2,x*3/w)];
            ++bands[qMin(3,y*4/h)];
        }
    }
    if (ink.size()<300 || ink.size()>qint64(w)*h/5) return 0;
    for (int count:thirds) if (count<ink.size()/10) return 0;
    int occupied=0;
    for (int count:bands) if (count>=ink.size()/10) ++occupied;
    if (occupied<3) return 0;
    double scores[17]{};
    for (int percent=-8; percent<=8; ++percent) {
        QVector<double> projection(h,0.0);
        QVector<double> offsets(w,0.0);
        for (int x=0;x<w;++x) {
            const double t=2.0*x/(w-1)-1.0;
            offsets[x]=(1.0-t*t)*(h-1)*percent/100.0;
        }
        for (const QPoint &p:ink) {
            const double d=offsets[p.x()];
            const double y=p.y()<=mid+d ? p.y()/(1.0+d/mid) :
                (p.y()-2.0*d)/(1.0-d/mid);
            const double bounded=qBound(0.0,y,double(h-1));
            const int row=int(bounded);
            const double f=bounded-row;
            projection[row]+=1.0-f;
            if (row+1<h) projection[row+1]+=f;
        }
        for (double v:projection) scores[percent+8]+=v*v;
    }
    int best=0;
    for (int p=-8;p<=8;++p) if (scores[p+8]>scores[best+8]) best=p;
    if (qAbs(best)<2 || qAbs(best)==8 || scores[best+8]<scores[8]*1.30) return 0;
    // Reject competing corrections separated by more than two percentage points.
    for (int p=-8;p<=8;++p)
        if (qAbs(p-best)>2 && scores[p+8]>scores[best+8]*0.91) return 0;
    return best;
}
QImage flattenBow(const QImage &source, int percent) {
    if (source.isNull() || percent < -8 || percent > 8) return {};
    if (percent == 0) return source;
    if (source.width() < 16 || source.height() < 16 ||
        qint64(source.width()) * source.height() > 16000000) return {};
    const QImage rgb = source.convertToFormat(QImage::Format_RGB32);
    QImage result(rgb.size(), QImage::Format_RGB32);
    if (rgb.isNull() || result.isNull()) return {};
    const int w = rgb.width(), h = rgb.height();
    const double middle = (h - 1) * 0.5;
    // A manually controlled symmetric vertical bow. Map each column
    // monotonically from the fixed top edge through a shifted midpoint to
    // the fixed bottom edge. No out-of-image sampling or automatic cropping.
    QVector<double> offsets(w);
    for (int x = 0; x < w; ++x) {
        const double t = 2.0 * x / (w - 1) - 1.0;
        offsets[x] = (1.0 - t*t) * (h - 1) * percent / 100.0;
    }
    for (int y = 0; y < h; ++y) {
        QRgb *out = reinterpret_cast<QRgb *>(result.scanLine(y));
        const double weight = y <= middle ? y / middle : (h - 1 - y) / middle;
        for (int x = 0; x < w; ++x) {
            const double sy = qBound(0.0, y + offsets[x] * weight, double(h - 1));
            const int iy = int(sy), next = qMin(h - 1, iy + 1);
            const double f = sy - iy;
            const QRgb a = reinterpret_cast<const QRgb *>(rgb.constScanLine(iy))[x];
            const QRgb b = reinterpret_cast<const QRgb *>(rgb.constScanLine(next))[x];
            out[x] = qRgb(qRound(qRed(a)*(1-f)+qRed(b)*f),
                qRound(qGreen(a)*(1-f)+qGreen(b)*f),
                qRound(qBlue(a)*(1-f)+qBlue(b)*f));
        }
    }
    return result;
}
QImage enhanceScan(const QImage &source, int mode) {
    if (source.isNull() || mode < 0 || mode > 9) return {};
    if (mode == 0) return source;
    if (qint64(source.width()) * source.height() > 16000000) return {};
    if (mode>=6) {
        const QImage rgb=source.convertToFormat(QImage::Format_ARGB32);
        if (rgb.isNull()) return {};
        const int w=rgb.width(),h=rgb.height();
        QImage output=rgb.copy();
        if (output.isNull()) return {};
        if (mode==9) {
            // Explicit negative-scan correction; never auto-invert photographs.
            for (int y=0;y<h;++y) {
                QRgb *out=reinterpret_cast<QRgb *>(output.scanLine(y));
                for (int x=0;x<w;++x) {
                    const QRgb p=out[x];
                    out[x]=qRgba(255-qRed(p),255-qGreen(p),255-qBlue(p),qAlpha(p));
                }
            }
            return output;
        }
        if (mode==8) {
            // Only whiten narrow, nearly solid edge strips that end at a
            // clearly bright line. Never crop or change page geometry.
            if (w<100 || h<100) return source;
            const auto lineDark=[&](int side,int depth) {
                const int length=side<2?w:h;
                int dark=0;
                for (int i=0;i<length;++i) {
                    const int x=side<2?i:side==2?depth:w-1-depth;
                    const int y=side<2?(side==0?depth:h-1-depth):i;
                    if (qGray(rgb.pixel(x,y))<60) ++dark;
                }
                return dark*100/length;
            };
            int strips[4]{};
            for (int side=0;side<4;++side) {
                const int limit=qMax(1,(side<2?h:w)/25);
                int depth=0;
                while (depth<=limit && lineDark(side,depth)>=90) ++depth;
                if (depth>0 && depth<=limit && lineDark(side,depth)<=10 &&
                    lineDark(side,depth+1)<=10) strips[side]=depth;
            }
            for (int y=0;y<h;++y) {
                QRgb *out=reinterpret_cast<QRgb *>(output.scanLine(y));
                for (int x=0;x<w;++x)
                    if (y<strips[0] || y>=h-strips[1] || x<strips[2] || x>=w-strips[3])
                        out[x]=qRgba(255,255,255,qAlpha(out[x]));
            }
            return output;
        }
        const QImage gray=rgb.convertToFormat(QImage::Format_Grayscale8);
        const QImage sample=gray.scaled(512,512,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        const QVector<int> levels=illuminationLevels(sample);
        if (levels.isEmpty()) return source;
        QVector<int> ordered=levels;
        std::sort(ordered.begin(),ordered.end());
        const int target=ordered.at(56);
        // Refuse dark photographs/negative scans without a plausible paper background.
        if (target<140) return source;
        if (mode==6 && target-ordered.at(7)<25) return source;
        if (mode==7) {
            QImage result(gray.size(),QImage::Format_Grayscale8);
            if (result.isNull()) return {};
            for (int y=0;y<h;++y) {
                const uchar *in=gray.constScanLine(y);
                uchar *out=result.scanLine(y);
                for (int x=0;x<w;++x) {
                    const double local=localIllumination(levels,x,y,w,h);
                    const double offset=qBound(0.0,240-local,64.0);
                    const double contrast=qBound(0.0,local-in[x],100.0);
                    out[x]=uchar(qBound(0,qRound(in[x]+offset-.65*contrast),255));
                }
            }
            return result;
        }
        // Bounded additive luminance lift preserves channel differences
        // and alpha except for highlights that reach the valid RGB range.
        for (int y=0;y<h;++y) {
            QRgb *out=reinterpret_cast<QRgb *>(output.scanLine(y));
            for (int x=0;x<w;++x) {
                const QRgb p=out[x];
                const int delta=qBound(0,qRound(target-localIllumination(levels,x,y,w,h)),64);
                out[x]=qRgba(qMin(255,qRed(p)+delta),qMin(255,qGreen(p)+delta),
                    qMin(255,qBlue(p)+delta),qAlpha(p));
            }
        }
        return output;
    }
    // Mild luminance sharpening applies the same offset to each color
    // channel, retaining chroma except where an output channel clips.
    if (mode == 5) {
        const QImage rgb = source.convertToFormat(QImage::Format_ARGB32);
        QImage output(rgb.size(), QImage::Format_ARGB32);
        if (rgb.isNull() || output.isNull()) return {};
        const int w = rgb.width(), h = rgb.height();
        for (int y = 0; y < h; ++y) {
            const auto *row = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
            const auto *above = reinterpret_cast<const QRgb *>(rgb.constScanLine(qMax(0,y-1)));
            const auto *below = reinterpret_cast<const QRgb *>(rgb.constScanLine(qMin(h-1,y+1)));
            auto *out = reinterpret_cast<QRgb *>(output.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb p = row[x];
                const int center = qGray(p);
                const int neighbors = qGray(row[qMax(0,x-1)]) + qGray(row[qMin(w-1,x+1)])
                    + qGray(above[x]) + qGray(below[x]);
                const int delta = qBound(-32, (4*center-neighbors)/8, 32);
                out[x] = qRgba(qBound(0,qRed(p)+delta,255), qBound(0,qGreen(p)+delta,255),
                    qBound(0,qBlue(p)+delta,255), qAlpha(p));
            }
        }
        return output;
    }
    const QImage gray = source.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull()) return {};
    const int w = gray.width(), h = gray.height();
    QImage output(gray.size(), QImage::Format_Grayscale8);
    if (output.isNull()) return {};
    if (mode == 4) {
        // Robust grayscale contrast: ignore the darkest/lightest 1%,
        // refuse nearly flat images, and use a bounded gain.
        qint64 histogram[256]{};
        const qint64 count = qint64(w) * h;
        for (int y = 0; y < h; ++y) {
            const uchar *row = gray.constScanLine(y);
            for (int x = 0; x < w; ++x) ++histogram[row[x]];
        }
        const qint64 tail = count / 100;
        int lo = 0, hi = 255;
        qint64 sum = histogram[0];
        while (lo < 255 && sum <= tail) sum += histogram[++lo];
        sum = histogram[255];
        while (hi > 0 && sum <= tail) sum += histogram[--hi];
        if (hi - lo < 24) return gray;
        const double gain = qMin(2.0, 255.0 / (hi-lo));
        const double midpoint = (hi+lo)/2.0;
        for (int y = 0; y < h; ++y) {
            const uchar *in = gray.constScanLine(y);
            uchar *out = output.scanLine(y);
            for (int x = 0; x < w; ++x)
                out[x] = uchar(qBound(0,qRound(127.5 + (in[x]-midpoint)*gain),255));
        }
    } else if (mode == 1) {
        // Median of 3x3 pixels: isolated speckle reduction, opt-in only.
        for (int y = 0; y < h; ++y) {
            uchar *out = output.scanLine(y);
            for (int x = 0; x < w; ++x) {
                int samples[9], n = 0;
                for (int yy = qMax(0, y-1); yy <= qMin(h-1, y+1); ++yy)
                    for (int xx = qMax(0, x-1); xx <= qMin(w-1, x+1); ++xx)
                        samples[n++] = gray.constScanLine(yy)[xx];
                std::nth_element(samples, samples + n/2, samples + n);
                out[x] = uchar(samples[n/2]);
            }
        }
    } else if (mode == 2) {
        // Mild unsharp filter, bounded to the original grayscale range.
        for (int y = 0; y < h; ++y) {
            uchar *out = output.scanLine(y);
            for (int x = 0; x < w; ++x) {
                const int center = gray.constScanLine(y)[x];
                const int neighbors = gray.constScanLine(y)[qMax(0,x-1)] + gray.constScanLine(y)[qMin(w-1,x+1)]
                    + gray.constScanLine(qMax(0,y-1))[x] + gray.constScanLine(qMin(h-1,y+1))[x];
                out[x] = uchar(qBound(0, center + (4*center-neighbors)/8, 255));
            }
        }
    } else {
        // Local mean threshold using sliding column and row sums. O(width)
        // extra memory, independent of image height. Preserve source scan.
        const int radius = qBound(8, qMin(w,h)/40, 40);
        QVector<int> sums(w, 0);
        for (int y = 0; y <= qMin(h-1,radius); ++y)
            for (int x = 0; x < w; ++x) sums[x] += gray.constScanLine(y)[x];
        for (int y = 0; y < h; ++y) {
            if (y > 0) {
                if (y-radius-1 >= 0)
                    for (int x = 0; x < w; ++x) sums[x] -= gray.constScanLine(y-radius-1)[x];
                if (y+radius < h)
                    for (int x = 0; x < w; ++x) sums[x] += gray.constScanLine(y+radius)[x];
            }
            const int rows = qMin(h-1,y+radius) - qMax(0,y-radius) + 1;
            int local = 0;
            for (int x = 0; x <= qMin(w-1,radius); ++x) local += sums[x];
            uchar *out = output.scanLine(y);
            for (int x = 0; x < w; ++x) {
                if (x > 0) {
                    if (x-radius-1 >= 0) local -= sums[x-radius-1];
                    if (x+radius < w) local += sums[x+radius];
                }
                const int cols = qMin(w-1,x+radius)-qMax(0,x-radius)+1;
                const int threshold = qMax(0, local/(rows*cols)-12);
                out[x] = gray.constScanLine(y)[x] < threshold ? 0 : 255;
            }
        }
    }
    return output;
}
QVariantMap scanFilterPreview(const QImage &source,int mode) {
    if (source.isNull() || mode<0 || mode>9 ||
        qint64(source.width())*source.height()>16000000) return {};
    constexpr int maxSide=640;
    const QImage before=(source.width()>maxSide || source.height()>maxSide)?
        source.scaled(maxSide,maxSide,Qt::KeepAspectRatio,Qt::SmoothTransformation):source;
    if (before.isNull()) return {};
    const QImage after=enhanceScan(before,mode);
    if (after.isNull() || after.size()!=before.size()) return {};
    auto encoded=[](const QImage &image) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer,"PNG") ||
            bytes.isEmpty() || bytes.size()>2*1024*1024) return QString();
        return QStringLiteral("data:image/png;base64,")+QString::fromLatin1(bytes.toBase64());
    };
    const QString first=encoded(before),second=encoded(after);
    if (first.isEmpty() || second.isEmpty()) return {};
    return {{QStringLiteral("before"),first},{QStringLiteral("after"),second},
        {QStringLiteral("beforeQuality"),scanQuality(before).toVariantMap()},
        {QStringLiteral("afterQuality"),scanQuality(after).toVariantMap()},
        {QStringLiteral("width"),before.width()},{QStringLiteral("height"),before.height()},
        {QStringLiteral("mode"),mode},{QStringLiteral("changed"),before!=after}};
}
QImage cleanScan(const QImage &source) {
    if (source.isNull() || qint64(source.width()) * source.height() > 16000000) return {};
    const QImage gray = source.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull()) return {};
    // Estimate illumination with the 85th percentile of each local tile.
    // Interpolate tile estimates rather than applying discontinuous thresholds.
    constexpr int grid = 12;
    int background[grid][grid]{};
    for (int gy = 0; gy < grid; ++gy) {
        for (int gx = 0; gx < grid; ++gx) {
            int histogram[256]{};
            int samples = 0;
            const int y0 = gy * gray.height() / grid;
            const int y1 = qMax(y0 + 1, (gy + 1) * gray.height() / grid);
            const int x0 = gx * gray.width() / grid;
            const int x1 = qMax(x0 + 1, (gx + 1) * gray.width() / grid);
            for (int y = y0; y < qMin(y1, gray.height()); y += 2) {
                const uchar *row = gray.constScanLine(y);
                for (int x = x0; x < qMin(x1, gray.width()); x += 2) {
                    ++histogram[row[x]];
                    ++samples;
                }
            }
            int cumulative = 0, level = 255;
            for (int i = 0; i < 256 && samples; ++i) {
                cumulative += histogram[i];
                if (cumulative * 100 >= samples * 85) { level = i; break; }
            }
            background[gy][gx] = qBound(80, level, 255);
        }
    }
    QImage normalized(gray.size(), QImage::Format_Grayscale8);
    if (normalized.isNull()) return {};
    for (int y = 0; y < gray.height(); ++y) {
        const double py = qBound(0.0, (y + 0.5) * grid / gray.height() - 0.5, double(grid - 1));
        const int iy = int(py), iy2 = qMin(iy + 1, grid - 1);
        const double fy = py - iy;
        const uchar *in = gray.constScanLine(y);
        uchar *out = normalized.scanLine(y);
        for (int x = 0; x < gray.width(); ++x) {
            const double px = qBound(0.0, (x + 0.5) * grid / gray.width() - 0.5, double(grid - 1));
            const int ix = int(px), ix2 = qMin(ix + 1, grid - 1);
            const double fx = px - ix;
            const double top = background[iy][ix] * (1 - fx) + background[iy][ix2] * fx;
            const double bottom = background[iy2][ix] * (1 - fx) + background[iy2][ix2] * fx;
            const double illumination = top * (1 - fy) + bottom * fy;
            out[x] = uchar(qBound(0, qRound(in[x] * 255.0 / illumination), 255));
        }
    }
    // Conservative small-angle deskew using horizontal projections of dark
    // pixels. Do not rotate ambiguous pages (photographs, sparse text).
    const QImage sample = normalized.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    const int offset = sample.width() / 5 + 4;
    const int bins = sample.height() + offset * 2;
    if (sample.width() < 40 || sample.height() < 40) return normalized;
    QVector<QPoint> dark;
    for (int y = sample.height() / 20; y < sample.height() * 19 / 20; ++y) {
        const uchar *row = sample.constScanLine(y);
        for (int x = sample.width() / 20; x < sample.width() * 19 / 20; ++x)
            if (row[x] < 110) dark.append(QPoint(x - sample.width() / 2, y));
    }
    if (dark.size() < 250 || dark.size() > sample.width() * sample.height() / 3) return normalized;
    auto score = [&](double angle) {
        QVector<int> projection(bins, 0);
        const double slope = std::tan(qDegreesToRadians(angle));
        for (const QPoint &point : dark) {
            const int row = qRound(point.y() - point.x() * slope) + offset;
            if (row >= 0 && row < bins) ++projection[row];
        }
        double result = 0;
        for (int count : projection) result += double(count) * count;
        return result;
    };
    double bestAngle = 0, best = score(0);
    const double baseline = best;
    for (int half = -12; half <= 12; ++half) {
        if (half == 0) continue;
        const double angle = half / 2.0;
        const double value = score(angle);
        if (value > best) { best = value; bestAngle = angle; }
    }
    if (qAbs(bestAngle) < 0.75 || best < baseline * 1.10) return normalized;
    const QTransform transform = QTransform().rotate(-bestAngle);
    const QRect bounds = transform.mapRect(QRect(QPoint(0, 0), normalized.size()));
    QImage corrected(bounds.size(), QImage::Format_RGB32);
    if (corrected.isNull()) return normalized;
    corrected.fill(Qt::white);
    QPainter painter(&corrected);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.translate(-bounds.left(), -bounds.top());
    painter.rotate(-bestAngle);
    painter.drawImage(0, 0, normalized);
    painter.end();
    return corrected;
}
bool writePreview(const QString &path, const QImage &image) {
    if (QFileInfo(path).isSymLink()) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && image.save(&file, "PNG") && file.commit();
}
bool validPageRecord(const QJsonObject &record, int index) {
    return index >= 0 && record.value(QStringLiteral("index")).isDouble() &&
        record.value(QStringLiteral("index")).toDouble() == index &&
        record.value(QStringLiteral("text")).isString() &&
        (!record.contains(QStringLiteral("layout")) ||
         (record.value(QStringLiteral("layout")).isArray() &&
          BookLayout::valid(record.value(QStringLiteral("layout")).toArray())));
}
QString scriptEvidence(int arabicWords, int latinWords, int totalWords) {
    if (totalWords < 10 || arabicWords < 0 || latinWords < 0 ||
        arabicWords > totalWords || latinWords > totalWords) return QStringLiteral("unknown");
    if (arabicWords >= 3 && latinWords >= 3) return QStringLiteral("mixed");
    if (qint64(arabicWords)*10 >= qint64(totalWords)*8 && latinWords == 0) return QStringLiteral("arabic");
    if (qint64(latinWords)*10 >= qint64(totalWords)*8 && arabicWords == 0) return QStringLiteral("latin");
    return QStringLiteral("unknown");
}
QVariantMap page(const QString &folder, int index) {
    const QJsonObject project = manifest(folder);
    if (index < 0 || index >= project.value(QStringLiteral("pageCount")).toInt()) return {};
    QJsonObject record = readObject(pagePath(folder, index, QStringLiteral("json")));
    if (!validPageRecord(record,index)) return {};
    const QString preview = pagePath(folder, index, QStringLiteral("png"));
    if (QFileInfo(preview).isSymLink() || !QFileInfo(preview).isFile()) return {};
    QVariantMap result = record.toVariantMap();
    result.insert(QStringLiteral("preview"), QUrl::fromLocalFile(preview));
    QString clean = pagePath(folder, index, QStringLiteral("clean.png"));
    if (record.contains(QStringLiteral("processedFile"))) {
        const QString file = record.value(QStringLiteral("processedFile")).toString();
        const QString pattern = QStringLiteral("^page-%1\\.processed-[a-f0-9-]{36}\\.png$").arg(index + 1, 6, 10, QLatin1Char('0'));
        clean = QRegularExpression(pattern).match(file).hasMatch() ? QDir(folder).filePath(file) : QString();
    }
    if (!clean.isEmpty() && !QFileInfo(clean).isSymLink() && QFileInfo(clean).isFile())
        result.insert(QStringLiteral("cleanPreview"), QUrl::fromLocalFile(clean));
    QVariantList uncertain;
    const QJsonArray words = record.value(QStringLiteral("words")).toArray();
    for (const QJsonValue &value : words) {
        const QJsonObject word = value.toObject();
        if (word.value(QStringLiteral("confidence")).toDouble() < 70)
            uncertain.append(word.toVariantMap());
    }
    result.insert(QStringLiteral("uncertain"), uncertain);
    if (!record.contains(QStringLiteral("layout")))
        result.insert(QStringLiteral("layout"), BookLayout::analyze(words, QImage()).toVariantList());
    const QJsonArray activeLayout=QJsonArray::fromVariantList(result.value(QStringLiteral("layout")).toList());
    result.insert(QStringLiteral("layoutMatchesText"),BookLayout::sameTextInventory(
        record.value(QStringLiteral("text")).toString(),BookLayout::toText(activeLayout)));
    return result;
}
static bool wordCharacter(QChar c) {
    return c.isLetterOrNumber() || c.isMark() || c.isSurrogate() || c==QLatin1Char('_');
}
static qsizetype nextMatch(const QString &text,const QString &needle,qsizetype start,
                           Qt::CaseSensitivity sensitivity,bool wholeWord) {
    while (start<text.size()) {
        const qsizetype p=text.indexOf(needle,start,sensitivity);
        if (p<0) return -1;
        const qsizetype end=p+needle.size();
        if (!wholeWord || ((p==0 || !wordCharacter(text.at(p-1))) &&
                           (end==text.size() || !wordCharacter(text.at(end))))) return p;
        start=p+1;
    }
    return -1;
}
QVariantMap searchBook(const QString &folder, const QString &needle, bool caseSensitive, bool wholeWord) {
    const QJsonObject project = manifest(folder);
    if (project.isEmpty() || needle.trimmed().isEmpty() || needle.size() > 256) return {};
    const int count = project.value(QStringLiteral("pageCount")).toInt();
    const auto sensitivity = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    QVariantList hits;
    bool truncated = false;
    int recognized = 0;
    constexpr qsizetype maxHits = 500;
    for (int i = 0; i < count; ++i) {
        const QJsonObject record = readObject(pagePath(folder, i, QStringLiteral("json")));
        if (!validPageRecord(record,i)) continue;
        ++recognized;
        if (truncated) continue;
        const QString text = record.value(QStringLiteral("text")).toString();
        qsizetype start = 0;
        while (start < text.size()) {
            const qsizetype position = nextMatch(text,needle,start,sensitivity,wholeWord);
            if (position < 0) break;
            if (hits.size() >= maxHits) { truncated = true; break; }
            const qsizetype excerptStart = qMax(qsizetype(0), position - 40);
            const qsizetype excerptEnd = qMin(text.size(), position + needle.size() + 60);
            hits.append(QVariantMap{{QStringLiteral("index"), i},
                {QStringLiteral("offset"), int(position)}, {QStringLiteral("length"), int(needle.size())},
                {QStringLiteral("excerpt"), text.mid(excerptStart, excerptEnd - excerptStart).simplified()}});
            start = position + needle.size();
        }
    }
    return {{QStringLiteral("hits"), hits}, {QStringLiteral("truncated"), truncated},
            {QStringLiteral("recognized"), recognized}, {QStringLiteral("total"), count}};
}
QVariantMap auditProject(const QString &folder) {
    const QJsonObject project = manifest(folder);
    if (project.isEmpty() || QFileInfo(folder).isSymLink()) return {};
    const int count = project.value(QStringLiteral("pageCount")).toInt();
    const QString source = projectSource(folder, project);
    const QFileInfo sourceFile(source);
    const QString expected = project.value(QStringLiteral("sha256")).toString();
    const bool sourceValid = !source.isEmpty() && sourceFile.isFile() && !sourceFile.isSymLink() &&
        sourceFile.size() > 0 && sourceFile.size() <= 8LL*1024*1024*1024 &&
        QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(expected).hasMatch() &&
        sourceDigest(source) == expected;
    const QFileInfo originalDir(QDir(folder).filePath(QStringLiteral("originals")));
    const bool originalsExpected = project.value(QStringLiteral("retainedPhotos")).toBool() ||
        project.contains(QStringLiteral("photoIndexSha256")) || originalDir.exists() || originalDir.isSymLink();
    const QString indexDigest = project.value(QStringLiteral("photoIndexSha256")).toString();
    QStringList verifiedPhotos;
    int mappedOriginalPages = 0;
    const bool originalsValid = originalsExpected && verifyOriginalPhotos(folder, verifiedPhotos, mappedOriginalPages) &&
        mappedOriginalPages <= count &&
        (!project.contains(QStringLiteral("photoIndexSha256")) ||
         (QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(indexDigest).hasMatch() &&
          sourceDigest(QDir(originalDir.absoluteFilePath()).filePath(QStringLiteral("index.json"))) == indexDigest));
    const QJsonArray appendedBatches=project.value(QStringLiteral("appendedPhotoBatches")).toArray();
    int appendedPhotoCount=0,appendedPhotoPages=0;
    const bool appendedPhotosValid=verifyAppendedPhotoBatches(folder,project);
    if (appendedPhotosValid) {
        for (const QJsonValue &value:appendedBatches) {
            const QJsonObject batch=value.toObject();
            const QString name=batch.value(QStringLiteral("folder")).toString();
            const QJsonArray photos=readObject(QDir(QDir(folder).filePath(name)).filePath(QStringLiteral("originals/index.json")))
                .value(QStringLiteral("photos")).toArray();
            appendedPhotoCount+=photos.size();
            appendedPhotoPages+=batch.value(QStringLiteral("pageCount")).toInt();
        }
    }
    int missing = 0, invalid = 0, recognized = 0;
    QVariantList issues;
    auto addIssue = [&issues](int index, const QString &reason) {
        if (issues.size() < 500)
            issues.append(QVariantMap{{QStringLiteral("index"),index},{QStringLiteral("reason"),reason}});
    };
    auto readableImage = [](const QString &path) {
        const QFileInfo file(path);
        if (!file.isFile() || file.isSymLink()) return false;
        QImageReader reader(path);
        const QSize size = reader.size();
        if (!size.isValid() || qint64(size.width()) * size.height() > 64000000 || !reader.canRead())
            return false;
        // A valid header is not proof that the compressed image stream is
        // complete. Decode a bounded preview to catch truncated/corrupt data.
        reader.setScaledSize(size.scaled(512,512,Qt::KeepAspectRatio));
        const QImage decoded=reader.read();
        return !decoded.isNull() && !decoded.size().isEmpty();
    };
    for (int index = 0; index < count; ++index) {
        const QString recordPath = pagePath(folder,index,QStringLiteral("json"));
        const QFileInfo recordFile(recordPath);
        if (!recordFile.exists() && !recordFile.isSymLink()) {
            ++missing;
            addIssue(index, QStringLiteral("book.audit_missing"));
            continue;
        }
        const QJsonObject record = readObject(recordPath);
        if (!record.value(QStringLiteral("index")).isDouble() ||
            record.value(QStringLiteral("index")).toDouble() != index ||
            !record.value(QStringLiteral("text")).isString() ||
            (record.contains(QStringLiteral("layout")) &&
             (!record.value(QStringLiteral("layout")).isArray() || !BookLayout::valid(record.value(QStringLiteral("layout")).toArray())))) {
            ++invalid;
            addIssue(index, QStringLiteral("book.audit_record"));
            continue;
        }
        const QJsonValue crops = record.value(QStringLiteral("figures"));
        bool validCrops = crops.isUndefined() || (crops.isArray() && crops.toArray().size()<=16);
        if (validCrops)
            for (const QJsonValue &crop:crops.toArray()) {
                QRectF rect;
                if (!crop.isArray() || !figureRect(crop.toArray(),rect)) { validCrops=false; break; }
            }
        if (!validCrops) {
            ++invalid;
            addIssue(index,QStringLiteral("book.audit_figures_bad"));
            continue;
        }
        if (!readableImage(pagePath(folder,index,QStringLiteral("png")))) {
            ++invalid;
            addIssue(index, QStringLiteral("book.audit_preview"));
            continue;
        }
        const QString processed = record.value(QStringLiteral("processedFile")).toString();
        if (!processed.isEmpty()) {
            const QString pattern = QStringLiteral("^page-%1\\.processed-[a-f0-9-]{36}\\.png$").arg(index+1,6,10,QLatin1Char('0'));
            if (!QRegularExpression(pattern).match(processed).hasMatch() ||
                !readableImage(QDir(folder).filePath(processed))) {
                ++invalid;
                addIssue(index, QStringLiteral("book.audit_preview"));
                continue;
            }
        }
        ++recognized;
    }
    return {{QStringLiteral("sourceValid"),sourceValid},{QStringLiteral("total"),count},
        {QStringLiteral("originalsExpected"),originalsExpected},{QStringLiteral("originalsValid"),originalsValid},
        {QStringLiteral("originalPhotoCount"),originalsValid ? verifiedPhotos.size() : 0},
        {QStringLiteral("mappedOriginalPages"),originalsValid ? mappedOriginalPages : 0},
        {QStringLiteral("appendedPhotosExpected"),project.contains(QStringLiteral("appendedPhotoBatches"))},
        {QStringLiteral("appendedPhotosValid"),appendedPhotosValid},
        {QStringLiteral("appendedBatchCount"),appendedPhotosValid ? appendedBatches.size() : 0},
        {QStringLiteral("appendedPhotoCount"),appendedPhotoCount},
        {QStringLiteral("appendedPhotoPages"),appendedPhotoPages},
        {QStringLiteral("outputOrderValid"),!exportPageOrder(project).isEmpty()},
        {QStringLiteral("recognized"),recognized},{QStringLiteral("missing"),missing},
        {QStringLiteral("invalid"),invalid},{QStringLiteral("issues"),issues},
        {QStringLiteral("truncated"),missing+invalid>issues.size()}};
}
namespace {
constexpr qint64 backupLimit=32LL*1024*1024*1024;
constexpr int backupFileLimit=30000;
bool backupAuditOk(const QVariantMap &audit) {
    return !audit.isEmpty() && audit.value(QStringLiteral("sourceValid")).toBool() &&
        audit.value(QStringLiteral("outputOrderValid")).toBool() &&
        audit.value(QStringLiteral("invalid")).toInt()==0 &&
        (!audit.value(QStringLiteral("originalsExpected")).toBool() ||
         audit.value(QStringLiteral("originalsValid")).toBool()) &&
        audit.value(QStringLiteral("appendedPhotosValid")).toBool();
}
bool backupInventory(const QString &folder,const QJsonObject &project,QStringList &files,qint64 &bytes,
                     const std::function<bool()> &cancelled) {
    const QDir root(folder);
    files.clear();bytes=0;
    QSet<QString> names;
    const auto add=[&](const QString &relative,bool optional=false) {
        if (cancelled && cancelled()) return false;
        const QFileInfo file(root.filePath(relative));
        if (optional && !file.exists() && !file.isSymLink()) return true;
        if (!file.isFile() || file.isSymLink() || !file.isReadable() || file.size()<=0 ||
            file.size()>backupLimit-bytes || files.size()>=backupFileLimit ||
            names.contains(relative.toCaseFolded())) return false;
        names.insert(relative.toCaseFolded());
        files.append(relative);
        bytes+=file.size();
        return true;
    };
    // No external source paths, stale source versions, or unrelated exports.
    const QString sourceName=project.value(QStringLiteral("sourceVersion")).toString(QStringLiteral("source.pdf"));
    if (sourceName!=QStringLiteral("source.pdf") &&
        !QRegularExpression(QStringLiteral("^source-[a-f0-9-]{36}\\.pdf$")).match(sourceName).hasMatch()) return false;
    if (!add(QStringLiteral("book.json")) || !add(sourceName) ||
        !add(QStringLiteral("dictionary.json"),true)) return false;
    const int count=project.value(QStringLiteral("pageCount")).toInt();
    for (int i=0;i<count;++i) {
        const QString recordName=QFileInfo(pagePath(folder,i,QStringLiteral("json"))).fileName();
        const QString previewName=QFileInfo(pagePath(folder,i,QStringLiteral("png"))).fileName();
        const QFileInfo recordFile(root.filePath(recordName));
        if (!add(recordName,true) || !add(previewName,true)) return false;
        if (!recordFile.exists()) continue;
        const QJsonObject record=readObject(recordFile.absoluteFilePath());
        if (!validPageRecord(record,i)) return false;
        const QString processed=record.value(QStringLiteral("processedFile")).toString();
        if (!processed.isEmpty()) {
            const QString pattern=QStringLiteral("^page-%1\\.processed-[a-f0-9-]{36}\\.png$").arg(i+1,6,10,QLatin1Char('0'));
            if (!QRegularExpression(pattern).match(processed).hasMatch() || !add(processed)) return false;
        } else if (!add(QFileInfo(pagePath(folder,i,QStringLiteral("clean.png"))).fileName(),true)) return false;
    }
    const auto photos=[&](const QString &prefix) {
        if (!prefix.isEmpty()) {
            const QFileInfo batch(root.filePath(prefix));
            if (!batch.isDir() || batch.isSymLink()) return false;
        }
        const QString base=prefix.isEmpty()?QStringLiteral("originals"):prefix+QStringLiteral("/originals");
        const QFileInfo dir(root.filePath(base));
        if (!dir.isDir() || dir.isSymLink() || !add(base+QStringLiteral("/index.json"))) return false;
        const QJsonArray entries=readObject(root.filePath(base+QStringLiteral("/index.json"))).value(QStringLiteral("photos")).toArray();
        if (entries.isEmpty() || entries.size()>10000) return false;
        for (qsizetype i=0;i<entries.size();++i) {
            const QString name=entries.at(i).toObject().value(QStringLiteral("file")).toString();
            const QString start=QStringLiteral("photo-%1.").arg(i+1,6,10,QLatin1Char('0'));
            if (!name.startsWith(start) ||
                !QRegularExpression(QStringLiteral("^[a-z0-9]{1,8}$")).match(name.mid(start.size())).hasMatch() ||
                !add(base+QLatin1Char('/')+name)) return false;
        }
        return true;
    };
    const QFileInfo originals(root.filePath(QStringLiteral("originals")));
    if ((originals.exists() || originals.isSymLink() || project.value(QStringLiteral("retainedPhotos")).toBool() ||
         project.contains(QStringLiteral("photoIndexSha256"))) && !photos(QString())) return false;
    const QJsonValue batches=project.value(QStringLiteral("appendedPhotoBatches"));
    if (!batches.isUndefined() && !batches.isArray()) return false;
    for (const QJsonValue &v:batches.toArray()) {
        const QString name=v.toObject().value(QStringLiteral("folder")).toString();
        if (!QRegularExpression(QStringLiteral("^photos-[A-Za-z0-9]{6}$")).match(name).hasMatch() || !photos(name)) return false;
    }
    std::sort(files.begin(),files.end());
    return true;
}
QString backupHash(const QString &path,const std::function<bool()> &cancelled) {
    QFile file(path);
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly)) return {};
    const qint64 size=file.size();
    if (size<=0 || size>backupLimit) return {};
    QByteArray chunk(1024*1024,Qt::Uninitialized);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 read=0;
    while (!file.atEnd()) {
        if (cancelled && cancelled()) return {};
        const qint64 n=file.read(chunk.data(),chunk.size());
        if (n<=0 || n>size-read) return {};
        hash.addData(QByteArrayView(chunk.constData(),n));
        read+=n;
    }
    return read==size?QString::fromLatin1(hash.result().toHex()):QString();
}
}
QVariantMap verifyBackup(const QString &folder,const std::function<bool()> &cancelled,
                         const std::function<void(int,int)> &progress) {
    if (cancelled && cancelled()) return {};
    const QJsonObject project=manifest(folder);
    if (project.isEmpty()) return {};
    const QJsonObject index=readObject(QDir(folder).filePath(QStringLiteral("backup-index.json")));
    if (!index.value(QStringLiteral("schema")).isDouble() || index.value(QStringLiteral("schema")).toDouble()!=1 ||
        !index.value(QStringLiteral("files")).isObject()) return {};
    QStringList files;
    qint64 bytes=0;
    if (!backupInventory(folder,project,files,bytes,cancelled)) return {};
    const QJsonObject hashes=index.value(QStringLiteral("files")).toObject();
    if (hashes.size()!=files.size() || index.value(QStringLiteral("bytes")).toDouble(-1)!=double(bytes)) return {};
    int done=0;
    for (const QString &name:files) {
        const QString expected=hashes.value(name).toString();
        if (!QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(expected).hasMatch() ||
            backupHash(QDir(folder).filePath(name),cancelled)!=expected) return {};
        if (progress) progress(++done,int(files.size()));
    }
    if (cancelled && cancelled()) return {};
    const QVariantMap audit=auditProject(folder);
    if (!backupAuditOk(audit) || (cancelled && cancelled())) return {};
    return {{QStringLiteral("folder"),QFileInfo(folder).canonicalFilePath()},
        {QStringLiteral("files"),files.size()},{QStringLiteral("bytes"),bytes},
        {QStringLiteral("pages"),audit.value(QStringLiteral("total"))},
        {QStringLiteral("recognized"),audit.value(QStringLiteral("recognized"))},
        {QStringLiteral("missing"),audit.value(QStringLiteral("missing"))}};
}
QVariantMap backupProject(const QString &folder,const QString &destinationParent,
                           const std::function<bool()> &cancelled,const std::function<void(int,int)> &progress) {
    const QFileInfo sourceDir(folder),parentDir(destinationParent);
    const QString root=sourceDir.canonicalFilePath(),parent=parentDir.canonicalFilePath();
    if (!sourceDir.isDir() || sourceDir.isSymLink() || !parentDir.isDir() || parentDir.isSymLink() ||
        root.isEmpty() || parent.isEmpty() || root.compare(parent,Qt::CaseInsensitive)==0 ||
        parent.toCaseFolded().startsWith(root.toCaseFolded()+QLatin1Char('/')) ||
        (cancelled && cancelled())) return {};
    const QJsonObject project=manifest(root);
    if (project.isEmpty() || !backupAuditOk(auditProject(root))) return {};
    QStringList files;
    qint64 bytes=0;
    if (!backupInventory(root,project,files,bytes,cancelled)) return {};
    const QStorageInfo storage(parent);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable()>=0 &&
        storage.bytesAvailable()<bytes+64LL*1024*1024) return {};
    QTemporaryDir stage(QDir(parent).filePath(QStringLiteral(".maenpdf-backup-XXXXXX")));
    if (!stage.isValid()) return {};
    const QDir staged(stage.path()),original(root);
    QJsonObject hashes;
    QByteArray chunk(1024*1024,Qt::Uninitialized);
    int done=0;
    for (const QString &name:files) {
        if (cancelled && cancelled()) return {};
        const QString from=original.filePath(name),to=staged.filePath(name);
        const QFileInfo info(from);
        if (!info.isFile() || info.isSymLink() || !QDir().mkpath(QFileInfo(to).absolutePath())) return {};
        QFile in(from),out(to);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return {};
        const qint64 size=in.size();
        if (size<=0 || size>bytes) return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 copied=0;
        while (!in.atEnd()) {
            if (cancelled && cancelled()) return {};
            const qint64 n=in.read(chunk.data(),chunk.size());
            if (n<=0 || n>size-copied || out.write(chunk.constData(),n)!=n) return {};
            hash.addData(QByteArrayView(chunk.constData(),n));
            copied+=n;
        }
        if (copied!=size || !out.flush()) return {};
        out.close();in.close();
        const QString digest=QString::fromLatin1(hash.result().toHex());
        if (backupHash(from,cancelled)!=digest) return {};
        hashes.insert(name,digest);
        if (progress) progress(++done,int(files.size()*2));
    }
    QStringList finalFiles;
    qint64 finalBytes=0;
    if (manifest(root)!=project || !backupInventory(root,project,finalFiles,finalBytes,cancelled) ||
        finalFiles!=files || finalBytes!=bytes) return {};
    if (!writeObject(staged.filePath(QStringLiteral("backup-index.json")),
        {{QStringLiteral("schema"),1},{QStringLiteral("bytes"),double(bytes)},
         {QStringLiteral("files"),hashes},{QStringLiteral("createdUtc"),QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}})) return {};
    QVariantMap verified=verifyBackup(stage.path(),cancelled,[&](int n,int total) {
        if (progress) progress(int(files.size())+n,int(files.size())+total);
    });
    if (verified.isEmpty() || (cancelled && cancelled())) return {};
    const QString name=QStringLiteral("MaenPDF-backup-")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir destination(parent);
    if (QFileInfo(destination.filePath(name)).exists() ||
        !destination.rename(QFileInfo(stage.path()).fileName(),name)) return {};
    stage.setAutoRemove(false);
    verified.insert(QStringLiteral("folder"),destination.filePath(name));
    return verified;
}
QVariantMap marginCandidates(const QString &folder,int first,int last) {
    const QJsonObject project=manifest(folder);
    const int total=project.value(QStringLiteral("pageCount")).toInt();
    if (project.isEmpty() || first<1 || last>total || last<first || last-first>=250) return {};
    struct Candidate {int page,region; QString role,text,key;};
    QList<Candidate> candidates;
    QHash<QString,QSet<int>> support;
    int eligible=0;
    for (int i=first-1;i<last;++i) {
        const QJsonObject record=readObject(pagePath(folder,i,QStringLiteral("json")));
        if (!validPageRecord(record,i)) continue;
        if (!record.value(QStringLiteral("layoutEdited")).toBool() &&
            record.value(QStringLiteral("text"))!=record.value(QStringLiteral("originalText"))) continue;
        const int w=record.value(QStringLiteral("ocrWidth")).toInt(),h=record.value(QStringLiteral("ocrHeight")).toInt();
        if (w<100 || h<100 || w>20000 || h>20000) continue;
        const QJsonArray layout=record.value(QStringLiteral("layout")).toArray();
        if (layout.size()<2 || layout.size()>2000) continue;
        bool hasBody=false;
        QList<Candidate> pageCandidates;
        QHash<QString,int> local;
        for (int j=0;j<layout.size();++j) {
            const QJsonObject region=layout.at(j).toObject();
            const double x=region.value(QStringLiteral("x")).toDouble(-1),y=region.value(QStringLiteral("y")).toDouble(-1),
                rw=region.value(QStringLiteral("width")).toDouble(-1),rh=region.value(QStringLiteral("height")).toDouble(-1);
            if (x<0 || y<0 || rw<=0 || rh<=0 || x+rw>w || y+rh>h) continue;
            if (y>=h*.12 && y+rh<=h*.88) hasBody=true;
            if (rh>h*.065 || region.value(QStringLiteral("type")).toString()==QStringLiteral("table") ||
                region.contains(QStringLiteral("marginRole"))) continue;
            const QString role=y+rh<=h*.12?QStringLiteral("header"):
                y>=h*.88?QStringLiteral("footer"):QString();
            if (role.isEmpty()) continue;
            const QString text=region.value(QStringLiteral("text")).toString().trimmed();
            if (text.isEmpty() || text.size()>120 || text.contains(QLatin1Char('\n'))) continue;
            QString key,kind=role;
            int number=0;
            bool digits=text.size()<=6;
            if (digits) for (QChar c:text) {
                const int digit=c.digitValue();
                if (digit<0 || digit>9) {digits=false;break;}
                number=number*10+digit;
            }
            if (digits) {
                kind=QStringLiteral("number");
                key=role+QStringLiteral(":n:")+QString::number(number-i);
            } else {
                const QString normalized=text.simplified().normalized(QString::NormalizationForm_C).toCaseFolded();
                int letters=0;
                for (QChar c:normalized) if (c.isLetter()) ++letters;
                if (letters<3) continue;
                key=role+QStringLiteral(":t:")+normalized;
            }
            ++local[key];
            pageCandidates.append({i,j,kind,text,key});
        }
        if (!hasBody) continue;
        ++eligible;
        for (const Candidate &candidate:pageCandidates) {
            if (local.value(candidate.key)!=1) continue;
            candidates.append(candidate);
            support[candidate.key].insert(i);
        }
    }
    QVariantList rows;
    int matches=0;
    const int minimum=qMax(3,(eligible+1)/2);
    for (const Candidate &candidate:candidates) {
        const int count=support.value(candidate.key).size();
        if (count<minimum) continue;
        ++matches;
        if (rows.size()>=500) continue;
        rows.append(QVariantMap{{QStringLiteral("index"),candidate.page},{QStringLiteral("region"),candidate.region},
            {QStringLiteral("role"),candidate.role},{QStringLiteral("text"),candidate.text},{QStringLiteral("support"),count}});
    }
    return {{QStringLiteral("rows"),rows},{QStringLiteral("eligible"),eligible},{QStringLiteral("first"),first},
        {QStringLiteral("last"),last},{QStringLiteral("matches"),matches},{QStringLiteral("truncated"),matches>rows.size()}};
}
QVariantList reviewQueue(const QString &folder) {
    QVariantList result;
    const QJsonObject project = manifest(folder);
    const int count = project.value(QStringLiteral("pageCount")).toInt();
    for (int i = 0; i < count; ++i) {
        const QJsonObject record = readObject(pagePath(folder, i, QStringLiteral("json")));
        const QFileInfo preview(pagePath(folder,i,QStringLiteral("png")));
        const bool processed = validPageRecord(record,i) && preview.isFile() && !preview.isSymLink();
        const bool reviewed = processed && record.value(QStringLiteral("reviewed")).toBool();
        const int low = processed ? qMax(0, record.value(QStringLiteral("lowConfidence")).toInt()) : 0;
        const bool empty = processed && record.value(QStringLiteral("text")).toString().trimmed().isEmpty();
        const bool cropped = processed && record.value(QStringLiteral("autoCropApplied")).toBool();
        const bool orientationReview=processed && record.value(QStringLiteral("orientationReview")).toBool();
        const bool bowReview=processed && record.value(QStringLiteral("bowReview")).toBool();
        const bool qualityReview=processed && record.value(QStringLiteral("qualityReview")).toBool();
        bool inferredTable = false;
        if (processed)
            for (const QJsonValue &region : record.value(QStringLiteral("layout")).toArray())
                if (region.toObject().value(QStringLiteral("inferred")).toBool()) inferredTable = true;
        const bool manualReview=processed && record.value(QStringLiteral("textSource")).toString()==QStringLiteral("embedded");
        if (!processed || (!reviewed && (manualReview || low > 0 || empty || cropped || inferredTable || orientationReview || bowReview || qualityReview)))
            result.append(QVariantMap{{QStringLiteral("index"), i}, {QStringLiteral("processed"), processed},
                {QStringLiteral("low"), low}, {QStringLiteral("empty"), empty}, {QStringLiteral("cropped"), cropped},
                {QStringLiteral("inferredTable"), inferredTable},{QStringLiteral("orientationReview"),orientationReview},
                {QStringLiteral("bowReview"),bowReview},{QStringLiteral("qualityReview"),qualityReview},{QStringLiteral("manualReview"),manualReview}});
    }
    return result;
}
namespace {
bool validMemo(const QJsonObject &memo) {
    for (auto it=memo.begin();it!=memo.end();++it) {
        if (it.key()==QStringLiteral("bookmark")) {
            if (!it.value().isBool()) return false;
        } else if (it.key()==QStringLiteral("priority")) {
            if (!it.value().isDouble() || it.value().toDouble()!=it.value().toInt() ||
                it.value().toInt()<0 || it.value().toInt()>2) return false;
        } else if (it.key()==QStringLiteral("note")) {
            if (!it.value().isString() || it.value().toString().size()>1000) return false;
            for (QChar c:it.value().toString())
                if (c.unicode()==0 || c.unicode()==0xfffe || c.unicode()==0xffff ||
                    (c.unicode()<32 && c!=QLatin1Char('\n') && c!=QLatin1Char('\t'))) return false;
        } else return false;
    }
    return true;
}
bool validMemos(const QJsonObject &project,QJsonObject &memos) {
    const QJsonValue v=project.value(QStringLiteral("pageMemos"));
    if (!v.isUndefined() && !v.isObject()) return false;
    memos=v.toObject();
    if (memos.size()>10000) return false;
    const int count=project.value(QStringLiteral("pageCount")).toInt();
    for (auto it=memos.begin();it!=memos.end();++it) {
        bool ok=false;
        const int index=it.key().toInt(&ok);
        if (!ok || index<0 || index>=count || QString::number(index)!=it.key() ||
            !it.value().isObject() || !validMemo(it.value().toObject())) return false;
    }
    return QJsonDocument(memos).toJson(QJsonDocument::Compact).size()<=8*1024*1024;
}
}
bool savePageMemo(const QString &folder,int index,const QVariantMap &memo) {
    QJsonObject project=manifest(folder),memos;
    if (project.isEmpty() || index<0 || index>=project.value(QStringLiteral("pageCount")).toInt() ||
        !validMemos(project,memos)) return false;
    QJsonObject value=QJsonObject::fromVariantMap(memo);
    if (!validMemo(value)) return false;
    const QString note=value.value(QStringLiteral("note")).toString().trimmed();
    const bool bookmark=value.value(QStringLiteral("bookmark")).toBool();
    const int priority=value.value(QStringLiteral("priority")).toInt();
    const QString key=QString::number(index);
    if (note.isEmpty() && !bookmark && !priority) memos.remove(key);
    else memos.insert(key,QJsonObject{{QStringLiteral("note"),note},{QStringLiteral("bookmark"),bookmark},
        {QStringLiteral("priority"),priority}});
    project.insert(QStringLiteral("pageMemos"),memos);
    if (!validMemos(project,memos)) return false;
    return writeObject(QDir(folder).filePath(QStringLiteral("book.json")),project);
}
QVariantMap pageMemo(const QString &folder,int index) {
    const QJsonObject project=manifest(folder);
    QJsonObject memos;
    if (project.isEmpty() || index<0 || index>=project.value(QStringLiteral("pageCount")).toInt() ||
        !validMemos(project,memos)) return {};
    const QJsonObject value=memos.value(QString::number(index)).toObject();
    return {{QStringLiteral("note"),value.value(QStringLiteral("note")).toString()},
        {QStringLiteral("bookmark"),value.value(QStringLiteral("bookmark")).toBool()},
        {QStringLiteral("priority"),value.value(QStringLiteral("priority")).toInt()}};
}
QVariantMap pageOverview(const QString &folder,int first,int last,const QString &filter,bool priorityFirst) {
    const QJsonObject project=manifest(folder);
    QJsonObject memos;
    const int total=project.value(QStringLiteral("pageCount")).toInt();
    const QStringList filters{QStringLiteral("all"),QStringLiteral("review"),QStringLiteral("reviewed"),
        QStringLiteral("missing"),QStringLiteral("invalid"),QStringLiteral("bookmarked"),
        QStringLiteral("noted"),QStringLiteral("priority"),QStringLiteral("excluded")};
    if (project.isEmpty() || !validMemos(project,memos) || !filters.contains(filter) ||
        first<1 || last<first || last>total || last-first>=500) return {};
    const QJsonArray order=exportPageOrder(project);
    if (order.isEmpty()) return {};
    QHash<int,int> positions;
    for (int i=0;i<order.size();++i) positions.insert(order.at(i).toInt(),i+1);
    QVariantList rows;
    int reviewedCount=0,reviewCount=0,missingCount=0,invalidCount=0,bookmarkCount=0,excludedCount=0;
    for (int index=first-1;index<last;++index) {
        const QString path=pagePath(folder,index,QStringLiteral("json"));
        const QFileInfo info(path);
        const QJsonObject record=readObject(path);
        const QFileInfo preview(pagePath(folder,index,QStringLiteral("png")));
        const bool missing=!info.exists() && !info.isSymLink();
        const bool valid=!missing && info.isFile() && !info.isSymLink() && validPageRecord(record,index);
        const bool invalid=!missing && (!valid || !preview.isFile() || preview.isSymLink());
        const bool reviewed=valid && !invalid && record.value(QStringLiteral("reviewed")).toBool();
        const int low=valid?qMax(0,record.value(QStringLiteral("lowConfidence")).toInt()):0;
        const bool empty=valid && record.value(QStringLiteral("text")).toString().trimmed().isEmpty();
        bool inferred=false;
        if (valid) for (const QJsonValue &v:record.value(QStringLiteral("layout")).toArray())
            if (v.toObject().value(QStringLiteral("inferred")).toBool()) inferred=true;
        const bool quality=valid && record.value(QStringLiteral("qualityReview")).toBool();
        const bool geometry=valid && (record.value(QStringLiteral("autoCropApplied")).toBool() ||
            record.value(QStringLiteral("orientationReview")).toBool() || record.value(QStringLiteral("bowReview")).toBool());
        const bool manual=valid && record.value(QStringLiteral("textSource")).toString()==QStringLiteral("embedded");
        const bool review=valid && !invalid && !reviewed && (manual || low>0 || empty || inferred || quality || geometry);
        const QJsonObject memo=memos.value(QString::number(index)).toObject();
        const bool bookmark=memo.value(QStringLiteral("bookmark")).toBool();
        const int priority=memo.value(QStringLiteral("priority")).toInt();
        const QString note=memo.value(QStringLiteral("note")).toString();
        const int output=positions.value(index,0);
        reviewedCount+=reviewed;reviewCount+=review;missingCount+=missing;invalidCount+=invalid;
        bookmarkCount+=bookmark;excludedCount+=output==0;
        const bool include=filter==QStringLiteral("all") ||
            (filter==QStringLiteral("review") && review) || (filter==QStringLiteral("reviewed") && reviewed) ||
            (filter==QStringLiteral("missing") && missing) || (filter==QStringLiteral("invalid") && invalid) ||
            (filter==QStringLiteral("bookmarked") && bookmark) || (filter==QStringLiteral("noted") && !note.isEmpty()) ||
            (filter==QStringLiteral("priority") && priority>0) || (filter==QStringLiteral("excluded") && output==0);
        if (!include) continue;
        rows.append(QVariantMap{{QStringLiteral("index"),index},{QStringLiteral("output"),output},
            {QStringLiteral("missing"),missing},{QStringLiteral("invalid"),invalid},{QStringLiteral("reviewed"),reviewed},
            {QStringLiteral("review"),review},{QStringLiteral("low"),low},{QStringLiteral("empty"),empty},{QStringLiteral("manualReview"),manual},
            {QStringLiteral("inferred"),inferred},{QStringLiteral("quality"),quality},{QStringLiteral("geometry"),geometry},
            {QStringLiteral("bookmark"),bookmark},{QStringLiteral("priority"),priority},{QStringLiteral("note"),note}});
    }
    if (priorityFirst) std::stable_sort(rows.begin(),rows.end(),[](const QVariant &a,const QVariant &b){
        const QVariantMap x=a.toMap(),y=b.toMap();
        return x.value(QStringLiteral("priority")).toInt()>y.value(QStringLiteral("priority")).toInt();
    });
    return {{QStringLiteral("rows"),rows},{QStringLiteral("first"),first},{QStringLiteral("last"),last},
        {QStringLiteral("total"),total},{QStringLiteral("reviewed"),reviewedCount},{QStringLiteral("review"),reviewCount},
        {QStringLiteral("missing"),missingCount},{QStringLiteral("invalid"),invalidCount},
        {QStringLiteral("bookmarks"),bookmarkCount},{QStringLiteral("excluded"),excludedCount}};
}
bool markReviewed(const QString &folder, int index, bool reviewed) {
    if (page(folder, index).isEmpty()) return false;
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    if (record.isEmpty()) return false;
    record.insert(QStringLiteral("reviewed"), reviewed);
    return writeObject(path, record);
}
bool addFigure(const QString &folder, int index, const QVariantList &rect) {
    if (page(folder, index).isEmpty()) return false;
    const QJsonArray values = QJsonArray::fromVariantList(rect);
    QRectF validated;
    if (!figureRect(values, validated)) return false;
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    QJsonArray figures = record.value(QStringLiteral("figures")).toArray();
    if (figures.size() >= 16) return false;
    figures.append(values);
    const QJsonObject previous=record;
    rememberPrevious(record,previous);
    record.insert(QStringLiteral("figures"), figures);
    record.insert(QStringLiteral("reviewed"), false);
    return writeObject(path, record);
}
QVariantList suggestFigures(const QImage &source, const QJsonArray &words, const QJsonArray &existing) {
    if (source.isNull() || source.width()<100 || source.height()<100 ||
        words.isEmpty() || words.size()>20000 || existing.size()>=16) return {};
    const QImage gray=source.scaled(480,480,Qt::KeepAspectRatio,Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_Grayscale8);
    const int w=gray.width(), h=gray.height();
    if (w<100 || h<100) return {};
    constexpr int tile=12;
    const int cols=w/tile, rows=h/tile;
    QVector<uchar> state(cols*rows,0);
    QList<QRectF> blocked;
    for (const QJsonValue &value:words) {
        const QJsonObject word=value.toObject();
        const QJsonValue vx=word.value(QStringLiteral("x")), vy=word.value(QStringLiteral("y")),
            vw=word.value(QStringLiteral("width")), vh=word.value(QStringLiteral("height"));
        if (!vx.isDouble() || !vy.isDouble() || !vw.isDouble() || !vh.isDouble()) return {};
        const double x=vx.toDouble(),y=vy.toDouble(),ww=vw.toDouble(),hh=vh.toDouble();
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(ww) || !std::isfinite(hh) ||
            x<0 || y<0 || ww<=0 || hh<=0 || x+ww>source.width() || y+hh>source.height()) return {};
        blocked.append(QRectF(x*w/source.width(),y*h/source.height(),
            ww*w/source.width(),hh*h/source.height()).adjusted(-3,-3,3,3));
    }
    for (const QJsonValue &v:existing) {
        QRectF rect;
        if (!v.isArray() || !figureRect(v.toArray(),rect)) return {};
        blocked.append(QRectF(rect.x()*w,rect.y()*h,rect.width()*w,rect.height()*h));
    }
    for (const QRectF &rect:blocked) {
        const int left=qBound(0,int(std::floor(rect.left()/tile)),cols-1);
        const int right=qBound(0,int(std::floor(rect.right()/tile)),cols-1);
        const int top=qBound(0,int(std::floor(rect.top()/tile)),rows-1);
        const int bottom=qBound(0,int(std::floor(rect.bottom()/tile)),rows-1);
        for (int y=top;y<=bottom;++y) for (int x=left;x<=right;++x) state[y*cols+x]=2;
    }
    // Dense tiles away from page edges and recognized text; sparse lines
    // and border artifacts are not sufficient evidence for a figure.
    for (int y=1;y<rows-1;++y) for (int x=1;x<cols-1;++x) {
        if (state[y*cols+x]) continue;
        int dark=0;
        for (int yy=y*tile;yy<(y+1)*tile;++yy) {
            const uchar *line=gray.constScanLine(yy);
            for (int xx=x*tile;xx<(x+1)*tile;++xx) if (line[xx]<170) ++dark;
        }
        if (dark*100>=tile*tile*40) state[y*cols+x]=1;
    }
    QList<QRect> proposals;
    for (int seed=0;seed<state.size();++seed) {
        if (state[seed]!=1) continue;
        QVector<int> queue{seed};
        state[seed]=2;
        QRect extent;
        for (qsizetype pos=0;pos<queue.size();++pos) {
            const int p=queue.at(pos), x=p%cols, y=p/cols;
            extent=extent.united(QRect(x,y,1,1));
            const int next[4]={p-1,p+1,p-cols,p+cols};
            for (int n:next) if (n>=0 && n<state.size() && state[n]==1) {
                state[n]=2;
                queue.append(n);
            }
        }
        if (extent.width()<4 || extent.height()<4 ||
            qint64(extent.width())*extent.height()*tile*tile<qint64(w)*h/40 ||
            qint64(extent.width())*extent.height()*tile*tile>qint64(w)*h/2 ||
            queue.size()*100<extent.width()*extent.height()*65) continue;
        const QRect box(extent.x()*tile,extent.y()*tile,extent.width()*tile,extent.height()*tile);
        bool overlaps=false;
        for (const QRectF &rect:blocked) if (rect.intersects(QRectF(box))) overlaps=true;
        if (!overlaps) proposals.append(box);
    }
    std::stable_sort(proposals.begin(),proposals.end(),[](const QRect &a,const QRect &b){
        return a.width()*a.height()>b.width()*b.height();
    });
    QVariantList result;
    const int limit=qMin(4,16-int(existing.size()));
    for (const QRect &box:proposals) {
        if (result.size()>=limit) break;
        result.append(QVariant(QVariantList{double(box.x())/w,double(box.y())/h,
            double(box.width())/w,double(box.height())/h}));
    }
    return result;
}
bool saveFigures(const QString &folder, int index, const QVariantList &figures) {
    if (page(folder, index).isEmpty() || figures.size() > 16) return false;
    const QJsonArray values = QJsonArray::fromVariantList(figures);
    for (const QJsonValue &value : values) {
        QRectF rect;
        if (!value.isArray() || !figureRect(value.toArray(), rect)) return false;
    }
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    if (record.value(QStringLiteral("figures")).toArray()==values) return true;
    const QJsonObject previous=record;
    rememberPrevious(record,previous);
    record.insert(QStringLiteral("figures"), values);
    record.insert(QStringLiteral("reviewed"), false);
    return writeObject(path, record);
}
bool removeLastFigure(const QString &folder, int index) {
    if (page(folder, index).isEmpty()) return false;
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    QJsonArray figures = record.value(QStringLiteral("figures")).toArray();
    if (figures.isEmpty()) return false;
    figures.removeLast();
    const QJsonObject previous=record;
    rememberPrevious(record,previous);
    record.insert(QStringLiteral("figures"), figures);
    record.insert(QStringLiteral("reviewed"), false);
    return writeObject(path, record);
}
namespace {
constexpr qsizetype revisionLimit = 4 * 1024 * 1024;
QJsonObject textSnapshot(const QJsonObject &record) {
    return {{QStringLiteral("text"), record.value(QStringLiteral("text"))},
        {QStringLiteral("originalText"), record.value(QStringLiteral("originalText"))},
        {QStringLiteral("layoutEdited"), record.value(QStringLiteral("layoutEdited"))},
        {QStringLiteral("layout"), record.value(QStringLiteral("layout"))},
        {QStringLiteral("figures"), record.value(QStringLiteral("figures")).toArray()},
        {QStringLiteral("savedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
}
void pushRevision(QJsonArray &stack, const QJsonObject &snapshot) {
    if (QJsonDocument(snapshot).toJson(QJsonDocument::Compact).size() > revisionLimit) {
        // An uncaptured intermediate state must not be skipped silently.
        stack = QJsonArray();
        return;
    }
    stack.append(snapshot);
    while (stack.size() > 10 || QJsonDocument(stack).toJson(QJsonDocument::Compact).size() > revisionLimit)
        stack.removeFirst();
}
bool stepRevision(const QString &folder, int index, bool redo) {
    if (page(folder, index).isEmpty()) return false;
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    const QString from = redo ? QStringLiteral("redo") : QStringLiteral("history");
    const QString to = redo ? QStringLiteral("history") : QStringLiteral("redo");
    QJsonArray source = record.value(from).toArray();
    QJsonArray target = record.value(to).toArray();
    if (source.isEmpty()) return false;
    const QJsonObject snapshot = source.last().toObject();
    if (!snapshot.value(QStringLiteral("text")).isString()) return false;
    const QJsonArray layout = snapshot.value(QStringLiteral("layout")).toArray();
    if (!BookLayout::valid(layout)) return false;
    if (snapshot.contains(QStringLiteral("figures"))) {
        const QJsonValue figures=snapshot.value(QStringLiteral("figures"));
        if (!figures.isArray() || figures.toArray().size()>16) return false;
        for (const QJsonValue &value:figures.toArray()) {
            QRectF rect;
            if (!value.isArray() || !figureRect(value.toArray(),rect)) return false;
        }
    }
    pushRevision(target, textSnapshot(record));
    source.removeLast();
    record.insert(QStringLiteral("text"), snapshot.value(QStringLiteral("text")));
    record.insert(QStringLiteral("layoutEdited"), snapshot.value(QStringLiteral("layoutEdited")).toBool());
    if (snapshot.value(QStringLiteral("layout")).isArray()) record.insert(QStringLiteral("layout"), layout);
    if (snapshot.contains(QStringLiteral("figures"))) record.insert(QStringLiteral("figures"),snapshot.value(QStringLiteral("figures")));
    record.insert(from, source);
    record.insert(to, target);
    record.insert(QStringLiteral("reviewed"), false);
    return writeObject(path, record);
}
}
void rememberPrevious(QJsonObject &next, const QJsonObject &previous) {
    if (previous.isEmpty()) return;
    QJsonArray history = previous.value(QStringLiteral("history")).toArray();
    pushRevision(history, textSnapshot(previous));
    next.insert(QStringLiteral("history"), history);
    next.remove(QStringLiteral("redo"));
}
bool restorePrevious(const QString &folder, int index) {
    return stepRevision(folder, index, false);
}
bool restoreNext(const QString &folder, int index) {
    return stepRevision(folder, index, true);
}
bool addDictionaryWord(const QString &folder, const QString &word) {
    if (manifest(folder).isEmpty() || word.trimmed().isEmpty() || word.size() > 64) return false;
    const QString path = QDir(folder).filePath(QStringLiteral("dictionary.json"));
    QJsonArray entries = readObject(path).value(QStringLiteral("words")).toArray();
    const QString normalized = word.trimmed().normalized(QString::NormalizationForm_C);
    if (normalized.isEmpty() || normalized.size() > 64) return false;
    for (const QJsonValue &entry : entries)
        if (entry.toString().normalized(QString::NormalizationForm_C).toCaseFolded() ==
            normalized.toCaseFolded()) return true;
    if (entries.size() >= 10000) return false;
    entries.append(normalized);
    return writeObject(path, {{QStringLiteral("words"), entries}});
}
QStringList suggest(const QString &folder, int index, const QString &word) {
    if (word.isEmpty() || word.size() > 64) return {};
    const QString query = word.normalized(QString::NormalizationForm_C).toCaseFolded();
    QSet<QString> candidates;
    const QJsonObject record = readObject(pagePath(folder, index, QStringLiteral("json")));
    for (const QJsonValue &entry : record.value(QStringLiteral("words")).toArray()) {
        const QJsonObject value = entry.toObject();
        const QJsonValue confidence = value.value(QStringLiteral("confidence"));
        const QString candidate = value.value(QStringLiteral("word")).toString();
        if (confidence.isDouble() && confidence.toDouble() >= 80 && confidence.toDouble() <= 100 &&
            !candidate.trimmed().isEmpty() && candidate.size() <= 64)
            candidates.insert(candidate);
    }
    for (const QJsonValue &entry : readObject(QDir(folder).filePath(QStringLiteral("dictionary.json")))
            .value(QStringLiteral("words")).toArray())
        candidates.insert(entry.toString());
    QList<QPair<int, QString>> ranked;
    for (const QString &candidate : candidates) {
        const QString value = candidate.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (value.isEmpty() || value == query || value.size() > 64 || qAbs(value.size() - query.size()) > 2) continue;
        QVector<int> older(value.size() + 1), previous(value.size() + 1), current(value.size() + 1);
        for (int j = 0; j <= value.size(); ++j) previous[j] = j;
        for (int i = 1; i <= query.size(); ++i) {
            current[0] = i;
            for (int j = 1; j <= value.size(); ++j) {
                current[j] = qMin(qMin(previous[j] + 1, current[j - 1] + 1),
                    previous[j - 1] + int(query.at(i - 1) != value.at(j - 1)));
                // Adjacent character transposition is a common OCR or typing error.
                if (i > 1 && j > 1 && query.at(i - 1) == value.at(j - 2) &&
                    query.at(i - 2) == value.at(j - 1))
                    current[j] = qMin(current[j], older[j - 2] + 1);
            }
            older.swap(previous);
            previous.swap(current);
        }
        const int distance = previous.last();
        if (distance <= 2) ranked.append({distance, candidate});
    }
    std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) {
        return a.first == b.first ? a.second < b.second : a.first < b.first;
    });
    QStringList result;
    for (const auto &entry : ranked) {
        result.append(entry.second);
        if (result.size() == 8) break;
    }
    return result;
}
namespace {
struct ReplacementScope {
    int first=0,last=0;
    bool wholeWord=false,skipReviewed=false,keepLayout=false;
    Qt::CaseSensitivity sensitivity=Qt::CaseSensitive;
};
bool replacementScope(const QVariantMap &options,int total,ReplacementScope &scope) {
    const QJsonObject values=QJsonObject::fromVariantMap(options);
    for (const QString &key:{QStringLiteral("caseSensitive"),QStringLiteral("wholeWord"),
        QStringLiteral("skipReviewed"),QStringLiteral("keepLayout")})
        if (values.contains(key) && !values.value(key).isBool()) return false;
    const QJsonValue first=values.value(QStringLiteral("first")),last=values.value(QStringLiteral("last"));
    if ((!first.isUndefined() && (!first.isDouble() || first.toDouble()!=first.toInt())) ||
        (!last.isUndefined() && (!last.isDouble() || last.toDouble()!=last.toInt()))) return false;
    const int begin=first.toInt(1),finish=last.toInt(total);
    if (begin<1 || finish<begin || finish>total) return false;
    scope.first=begin-1; scope.last=finish;
    scope.wholeWord=values.value(QStringLiteral("wholeWord")).toBool();
    scope.skipReviewed=values.value(QStringLiteral("skipReviewed")).toBool();
    scope.keepLayout=values.value(QStringLiteral("keepLayout")).toBool();
    scope.sensitivity=values.value(QStringLiteral("caseSensitive")).toBool(true)?Qt::CaseSensitive:Qt::CaseInsensitive;
    return true;
}
QString replacementText(const QString &text,const QString &needle,const QString &replacement,
                        const ReplacementScope &scope,int &count,bool &ok) {
    count=0;
    qsizetype p=0;
    while ((p=nextMatch(text,needle,p,scope.sensitivity,scope.wholeWord))>=0) {
        ++count; p+=needle.size();
    }
    if (qint64(text.size())+qint64(count)*(replacement.size()-needle.size())>maxPageBytes/4) {
        ok=false; return {};
    }
    if (!count) return text;
    QString result;
    result.reserve(text.size()+qsizetype(count)*(replacement.size()-needle.size()));
    qsizetype cursor=0;
    while ((p=nextMatch(text,needle,cursor,scope.sensitivity,scope.wholeWord))>=0) {
        result+=text.mid(cursor,p-cursor); result+=replacement; cursor=p+needle.size();
    }
    result+=text.mid(cursor);
    return result;
}
bool prepareReplacement(const QJsonObject &record,const QString &needle,const QString &replacement,
                        const ReplacementScope &scope,QJsonObject &next,int &count,bool &losesLayout) {
    count=0; losesLayout=false; next=record;
    if (scope.skipReviewed && record.value(QStringLiteral("reviewed")).toBool()) return true;
    const QString oldText=record.value(QStringLiteral("text")).toString();
    bool ok=true;
    const QString updated=replacementText(oldText,needle,replacement,scope,count,ok);
    if (!ok) return false;
    if (updated==oldText) {count=0;return true;}
    const QJsonArray original=record.value(QStringLiteral("layout")).toArray();
    QJsonArray changed;
    bool preserved=BookLayout::valid(original) && BookLayout::toText(original)==oldText;
    bool losesInline=false;
    if (preserved) {
        for (const QJsonValue &value:original) {
            QJsonObject region=value.toObject();
            int ignored=0;
            if (region.value(QStringLiteral("type")).toString()==QStringLiteral("table")) {
                QJsonArray rows;
                for (const QJsonValue &row:region.value(QStringLiteral("rows")).toArray()) {
                    QJsonArray cells;
                    for (const QJsonValue &cell:row.toArray())
                        cells.append(replacementText(cell.toString(),needle,replacement,scope,ignored,ok));
                    rows.append(cells);
                }
                region.insert(QStringLiteral("rows"),rows);
            } else {
                const QString previous=region.value(QStringLiteral("text")).toString();
                const QString updatedRegion=replacementText(previous,needle,replacement,scope,ignored,ok);
                if (previous!=updatedRegion && !region.value(QStringLiteral("inlineRuns")).toArray().isEmpty()) {
                    const QJsonArray oldRuns=region.value(QStringLiteral("inlineRuns")).toArray();
                    const QJsonArray mapped=BookLayout::remapInline(previous,updatedRegion,oldRuns);
                    if (mapped.isEmpty()) region.remove(QStringLiteral("inlineRuns"));
                    else region.insert(QStringLiteral("inlineRuns"),mapped);
                    losesInline=losesInline || mapped.size()!=oldRuns.size();
                }
                region.insert(QStringLiteral("text"),updatedRegion);
            }
            changed.append(region);
        }
        preserved=ok && BookLayout::valid(changed) && BookLayout::toText(changed)==updated;
    }
    losesLayout=(!preserved || losesInline) && record.value(QStringLiteral("layoutEdited")).toBool();
    if (losesLayout && scope.keepLayout) {count=0;return true;}
    rememberPrevious(next,record);
    next.insert(QStringLiteral("text"),updated);
    if (preserved) next.insert(QStringLiteral("layout"),changed);
    else next.insert(QStringLiteral("layoutEdited"),false);
    next.insert(QStringLiteral("reviewed"),false);
    return QJsonDocument(next).toJson(QJsonDocument::Compact).size()<=maxPageBytes;
}
}
QVariantMap previewReplacement(const QString &folder,const QString &needle,const QString &replacement,const QVariantMap &options) {
    const QJsonObject project=manifest(folder);
    ReplacementScope scope;
    if (project.isEmpty() || needle.isEmpty() || needle.size()>1000 || replacement.size()>1000 ||
        !replacementScope(options,project.value(QStringLiteral("pageCount")).toInt(),scope)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QVariantMap bound=options;
    bound.remove(QStringLiteral("previewToken"));
    hash.addData(QJsonDocument(QJsonObject::fromVariantMap(bound)).toJson(QJsonDocument::Compact));
    hash.addData(QJsonDocument(QJsonArray{needle,replacement}).toJson(QJsonDocument::Compact));
    int occurrences=0,pages=0,protectedPages=0,layoutRisk=0,unprocessed=0;
    for (int i=scope.first;i<scope.last;++i) {
        const QString path=pagePath(folder,i,QStringLiteral("json"));
        const QFileInfo file(path);
        if (!file.exists() && !file.isSymLink()) {++unprocessed;hash.addData(QByteArray::number(i)+":missing;");continue;}
        const QJsonObject record=readObject(path);
        if (!file.isFile() || file.isSymLink() || !validPageRecord(record,i)) return {};
        hash.addData(QJsonDocument(record).toJson(QJsonDocument::Compact));
        if (scope.skipReviewed && record.value(QStringLiteral("reviewed")).toBool()) {++protectedPages;continue;}
        QJsonObject next;
        int count=0;bool risk=false;
        if (!prepareReplacement(record,needle,replacement,scope,next,count,risk)) return {};
        if (risk) ++layoutRisk;
        if (count) {
            if (count>std::numeric_limits<int>::max()-occurrences) return {};
            occurrences+=count;++pages;
        }
    }
    return {{QStringLiteral("occurrences"),occurrences},{QStringLiteral("pages"),pages},
        {QStringLiteral("protectedPages"),protectedPages},{QStringLiteral("layoutRisk"),layoutRisk},
        {QStringLiteral("unprocessed"),unprocessed},{QStringLiteral("token"),QString::fromLatin1(hash.result().toHex())}};
}
bool replaceAll(const QString &folder,const QString &needle,const QString &replacement,int &occurrences,int &changedPages,const QVariantMap &options) {
    occurrences=0; changedPages=0;
    const QVariantMap preview=previewReplacement(folder,needle,replacement,options);
    if (preview.isEmpty()) return false;
    if (options.contains(QStringLiteral("previewToken")) &&
        options.value(QStringLiteral("previewToken"))!=preview.value(QStringLiteral("token"))) return false;
    ReplacementScope scope;
    if (!replacementScope(options,manifest(folder).value(QStringLiteral("pageCount")).toInt(),scope)) return false;
    // Revalidate each record before writing; external concurrent writers and
    // I/O errors are not a multi-file transaction.
    for (int i=scope.first;i<scope.last;++i) {
        const QString path=pagePath(folder,i,QStringLiteral("json"));
        const QFileInfo file(path);
        if (!file.exists() && !file.isSymLink()) continue;
        const QJsonObject record=readObject(path);
        if (!file.isFile() || file.isSymLink() || !validPageRecord(record,i)) return false;
        QJsonObject next; int count=0; bool risk=false;
        if (!prepareReplacement(record,needle,replacement,scope,next,count,risk)) return false;
        if (!count) continue;
        if (count>std::numeric_limits<int>::max()-occurrences || !writeObject(path,next)) return false;
        occurrences+=count; ++changedPages;
    }
    return true;
}
bool edit(const QString &folder, int index, const QString &text) {
    if (page(folder, index).isEmpty() || text.size() > maxPageBytes / 4) return false;
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    if (record.value(QStringLiteral("text")).toString() == text) return true;
    const QJsonObject previous = record;
    rememberPrevious(record, previous);
    record.insert(QStringLiteral("text"), text);
    bool retainedLayout=false;
    const QJsonArray layout=previous.value(QStringLiteral("layout")).toArray();
    // For a single explicitly edited text region, preserve its paragraph style
    // and remap unaffected inline ranges. Multi-region/table edits still require
    // the structure editor; do not guess where new text belongs.
    if (previous.value(QStringLiteral("layoutEdited")).toBool() && layout.size()==1 &&
        BookLayout::toText(layout)==previous.value(QStringLiteral("text")).toString()) {
        QJsonObject region=layout.first().toObject();
        if (region.value(QStringLiteral("type")).toString()!=QStringLiteral("table")) {
            const QString before=region.value(QStringLiteral("text")).toString();
            const QJsonArray runs=BookLayout::remapInline(before,text,region.value(QStringLiteral("inlineRuns")).toArray());
            region.insert(QStringLiteral("text"),text);
            if (runs.isEmpty()) region.remove(QStringLiteral("inlineRuns"));
            else region.insert(QStringLiteral("inlineRuns"),runs);
            const QJsonArray updated{region};
            if (BookLayout::valid(updated) && BookLayout::toText(updated)==text) {
                record.insert(QStringLiteral("layout"),updated);
                retainedLayout=true;
            }
        }
    }
    record.insert(QStringLiteral("layoutEdited"), retainedLayout);
    record.insert(QStringLiteral("reviewed"), false);
    return writeObject(path, record);
}
bool editLayout(const QString &folder, int index, const QVariantList &regions) {
    if (page(folder, index).isEmpty()) return false;
    const QJsonArray layout = QJsonArray::fromVariantList(regions);
    if (layout.isEmpty() || !BookLayout::valid(layout)) return false;
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    if (record.value(QStringLiteral("layoutEdited")).toBool() &&
        record.value(QStringLiteral("layout")).toArray()==layout &&
        record.value(QStringLiteral("text")).toString()==BookLayout::toText(layout)) return true;
    const QJsonObject previous = record;
    rememberPrevious(record, previous);
    record.insert(QStringLiteral("layout"), layout);
    record.insert(QStringLiteral("layoutEdited"), true);
    record.insert(QStringLiteral("text"), BookLayout::toText(layout));
    record.insert(QStringLiteral("reviewed"), false);
    return writeObject(path, record);
}
QVariantMap exportReadiness(const QString &folder,int first,int last) {
    const QJsonObject project=manifest(folder);
    const QJsonArray order=exportPageOrder(project);
    if (project.isEmpty() || first<1 || last<first || last>order.size()) return {};
    int missing=0,invalid=0,reviewed=0,blank=0,low=0,staleLayout=0,figurePages=0,processedMissing=0,flagged=0;
    auto readablePreview=[](const QString &path) {
        const QFileInfo file(path);
        if (!file.isFile() || file.isSymLink()) return false;
        QImageReader reader(path);
        const QSize size=reader.size();
        if (!size.isValid() || qint64(size.width())*size.height()>64000000 || !reader.canRead()) return false;
        reader.setScaledSize(size.scaled(512,512,Qt::KeepAspectRatio));
        return !reader.read().isNull();
    };
    QVariantList issues;
    for (int p=first-1;p<last;++p) {
        const int i=order.at(p).toInt();
        const QString path=pagePath(folder,i,QStringLiteral("json"));
        const QFileInfo info(path), preview(pagePath(folder,i,QStringLiteral("png")));
        const QJsonObject record=readObject(path);
        QStringList reasons;
        if (!info.exists() && !info.isSymLink()) {
            ++missing; reasons.append(QStringLiteral("missing"));
        } else if (!info.isFile() || info.isSymLink() || !validPageRecord(record,i) ||
                   !readablePreview(preview.absoluteFilePath())) {
            ++invalid; reasons.append(QStringLiteral("invalid"));
        } else {
            if (record.value(QStringLiteral("reviewed")).toBool()) ++reviewed;
            else reasons.append(QStringLiteral("unreviewed"));
            if (record.value(QStringLiteral("text")).toString().trimmed().isEmpty()) {
                ++blank; reasons.append(QStringLiteral("blank"));
            }
            if (record.value(QStringLiteral("lowConfidence")).toInt()>0) {
                ++low; reasons.append(QStringLiteral("low"));
            }
            if (!record.value(QStringLiteral("layoutEdited")).toBool() &&
                (record.value(QStringLiteral("text"))!=record.value(QStringLiteral("originalText")) ||
                 !BookLayout::sameTextInventory(record.value(QStringLiteral("text")).toString(),
                     BookLayout::toText(record.value(QStringLiteral("layout")).toArray())))) {
                ++staleLayout; reasons.append(QStringLiteral("staleLayout"));
            }
            if (!record.value(QStringLiteral("figures")).toArray().isEmpty()) ++figurePages;
            if (record.value(QStringLiteral("qualityReview")).toBool() ||
                record.value(QStringLiteral("orientationReview")).toBool() ||
                record.value(QStringLiteral("bowReview")).toBool()) {
                ++flagged; reasons.append(QStringLiteral("flagged"));
            }
            const QString processed=record.value(QStringLiteral("processedFile")).toString();
            if (!processed.isEmpty()) {
                const QString expected=QStringLiteral("^page-%1\\.processed-[a-f0-9-]{36}\\.png$")
                    .arg(i+1,6,10,QLatin1Char('0'));
                const QFileInfo file(QDir(folder).filePath(processed));
                if (!QRegularExpression(expected).match(processed).hasMatch() ||
                    !readablePreview(file.absoluteFilePath())) {
                    ++processedMissing; reasons.append(QStringLiteral("processedMissing"));
                }
            }
        }
        if (!reasons.isEmpty() && issues.size()<100)
            issues.append(QVariantMap{{QStringLiteral("source"),i+1},{QStringLiteral("output"),p+1},
                {QStringLiteral("reasons"),reasons}});
    }
    return {{QStringLiteral("first"),first},{QStringLiteral("last"),last},{QStringLiteral("count"),last-first+1},
        {QStringLiteral("missing"),missing},{QStringLiteral("invalid"),invalid},{QStringLiteral("reviewed"),reviewed},
        {QStringLiteral("blank"),blank},{QStringLiteral("low"),low},{QStringLiteral("staleLayout"),staleLayout},
        {QStringLiteral("figurePages"),figurePages},{QStringLiteral("processedMissing"),processedMissing},
        {QStringLiteral("flagged"),flagged},{QStringLiteral("issues"),issues}};
}
bool exportDocument(const QString &folder, const QString &output, const QString &format, const QVariantMap &options) {
    const QJsonObject project = manifest(folder);
    if (project.isEmpty() || output.isEmpty() || QFileInfo(output).isSymLink()) return false;
    const QFileInfo target(output);
    const QFileInfo retained(QDir(folder).filePath(QStringLiteral("source.pdf")));
    const QString targetFolder = target.dir().canonicalPath();
    const QString projectFolder = QDir(folder).canonicalPath();
    const QString targetName = target.fileName().toLower();
    const QString originalsFolder = QDir(QDir(folder).filePath(QStringLiteral("originals"))).canonicalPath();
    if (!originalsFolder.isEmpty() && (targetFolder == originalsFolder ||
        targetFolder.startsWith(originalsFolder + QLatin1Char('/')))) return false;
    if (!projectFolder.isEmpty() && !targetFolder.isEmpty()) {
        const QString relative = QDir(projectFolder).relativeFilePath(targetFolder);
        if (QRegularExpression(QStringLiteral("^photos-[A-Za-z0-9]{6}(?:/|$)")).match(relative).hasMatch())
            return false;
    }
    if (!targetFolder.isEmpty() && targetFolder == projectFolder &&
        (targetName == QStringLiteral("source.pdf") ||
         QRegularExpression(QStringLiteral("^source-[a-f0-9-]{36}\\.pdf$")).match(targetName).hasMatch() ||
         targetName == QStringLiteral("book.json") ||
         targetName == QStringLiteral("dictionary.json") ||
         QRegularExpression(QStringLiteral("^page-\\d+\\.(?:json|png|clean\\.png|processed-[a-f0-9-]{36}\\.png)$")).match(targetName).hasMatch()))
        return false;
    if (!target.canonicalFilePath().isEmpty() &&
        target.canonicalFilePath() == retained.canonicalFilePath()) return false;
    const QFileInfo original(project.value(QStringLiteral("source")).toString());
    if (target.absoluteFilePath() == original.absoluteFilePath() ||
        (!target.canonicalFilePath().isEmpty() && target.canonicalFilePath() == original.canonicalFilePath()))
        return false;
    const QJsonArray order = exportPageOrder(project);
    if (order.isEmpty()) return false;
    ExportSettings settings;
    if (!parseExportSettings(options, int(order.size()), settings)) return false;
    // Export scan images in output order as a separate raster product.
    // Never treat this archive as an editable reconstruction.
    if (format==QStringLiteral("zip")) {
        if (settings.omitMargins || settings.requireReviewed) return false;
        QVector<ZipEntry> entries;
        qint64 totalBytes=0;
        const bool processed=options.value(QStringLiteral("processedImages"),false).toBool();
        for (int position=settings.first-1;position<settings.last;++position) {
            const int index=order.at(position).toInt();
            QString path=pagePath(folder,index,QStringLiteral("png"));
            if (processed) {
                const QJsonObject record=readObject(pagePath(folder,index,QStringLiteral("json")));
                if (!validPageRecord(record,index)) return false;
                const QString file=record.value(QStringLiteral("processedFile")).toString();
                if (!file.isEmpty()) {
                    const QString pattern=QStringLiteral("^page-%1\\.processed-[a-f0-9-]{36}\\.png$")
                        .arg(index+1,6,10,QLatin1Char('0'));
                    if (!QRegularExpression(pattern).match(file).hasMatch()) return false;
                    path=QDir(folder).filePath(file);
                } else if (!record.contains(QStringLiteral("processedFile"))) {
                    const QString legacy=pagePath(folder,index,QStringLiteral("clean.png"));
                    if (QFileInfo::exists(legacy) || QFileInfo(legacy).isSymLink()) path=legacy;
                }
            }
            const QFileInfo info(path);
            if (!info.isFile() || info.isSymLink() || info.size()<=0 || info.size()>64LL*1024*1024) return false;
            QImageReader reader(path);
            const QSize size=reader.size();
            if (!size.isValid() || qint64(size.width())*size.height()>16000000) return false;
            QImage image=reader.read();
            if (image.isNull()) return false;
            if (settings.monochrome) image=image.convertToFormat(QImage::Format_Grayscale8);
            QByteArray bytes;
            QBuffer buffer(&bytes);
            if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer,"PNG")) return false;
            totalBytes+=bytes.size();
            if (totalBytes>128LL*1024*1024 || entries.size()>=10000) return false;
            const QByteArray name=QStringLiteral("page-%1.png").arg(position-settings.first+2,6,10,QLatin1Char('0')).toUtf8();
            entries.append({name,bytes});
        }
        return writeStoredZip(output,entries);
    }
    const QJsonValue metadataValue=project.value(QStringLiteral("bookMetadata"));
    const QJsonObject metadata=metadataValue.toObject();
    if ((!metadataValue.isUndefined() && !metadataValue.isObject()) || !validBookMetadata(metadata)) return false;
    if (!metadata.value(QStringLiteral("title")).toString().isEmpty()) settings.title=metadata.value(QStringLiteral("title")).toString();
    settings.author=metadata.value(QStringLiteral("author")).toString();
    settings.subject=metadata.value(QStringLiteral("subject")).toString();
    if ((settings.runningHeader || settings.pageNumbers) && !format.endsWith(QStringLiteral("docx"))) return false;
    if ((settings.contents && format!=QStringLiteral("html")) ||
        (settings.sourceLabels && format!=QStringLiteral("html") && format!=QStringLiteral("epub"))) return false;
    const QString lang=project.value(QStringLiteral("languages")).toString();
    settings.languageTag=settings.documentLanguage!=QStringLiteral("auto")?settings.documentLanguage:
        lang==QStringLiteral("ara")?QStringLiteral("ar"):lang==QStringLiteral("eng")?QStringLiteral("en"):QStringLiteral("und");
    if (settings.cleanEdition) settings.monochrome=true;
    QStringList texts;
    QList<QJsonArray> structuredPages;
    const bool structured = format.startsWith(QStringLiteral("structured-"));
    qint64 total = 0, structureBytes = 0, figureBytes = 0, figurePixels = 0;
    QList<ExportFigure> figures;
    for (int position = settings.first - 1; position < settings.last; ++position) {
        const int i = order.at(position).toInt();
        settings.sourcePages.append(i+1);
        const QVariantMap record = page(folder, i);
        if (record.isEmpty() || (settings.requireReviewed && !record.value(QStringLiteral("reviewed")).toBool())) return false;
        const QString text = record.value(QStringLiteral("text")).toString();
        total += text.size() * 2;
        if (total > maxBookText) return false;
        const QJsonArray layout = QJsonArray::fromVariantList(record.value(QStringLiteral("layout")).toList());
        const bool useLayout = record.value(QStringLiteral("layoutEdited")).toBool() ||
            (structured && text == record.value(QStringLiteral("originalText")).toString() &&
             BookLayout::sameTextInventory(text,BookLayout::toText(layout)));
        QJsonArray selected = useLayout && !layout.isEmpty() && BookLayout::valid(layout)
                            ? layout : BookLayout::plain(text);
        QString exportedText=text;
        if (settings.omitMargins && record.value(QStringLiteral("layoutEdited")).toBool()) {
            QJsonArray filtered;
            for (const QJsonValue &v:selected) {
                const QString role=v.toObject().value(QStringLiteral("marginRole")).toString();
                if (role==QStringLiteral("header") || role==QStringLiteral("footer") || role==QStringLiteral("number")) continue;
                filtered.append(v);
            }
            if (filtered.size()!=selected.size()) {
                if (filtered.isEmpty()) return false;
                selected=filtered;
                exportedText=BookLayout::toText(selected);
            }
        }
        texts << exportedText;
        if (settings.cleanEdition) {
            for (qsizetype j=0;j<selected.size();++j) {
                QJsonObject region=selected.at(j).toObject();
                if (region.value(QStringLiteral("type")).toString()==QStringLiteral("table")) continue;
                const bool heading=headingLevel(region)>0;
                QJsonObject style{{QStringLiteral("size"),heading?16:11},
                    {QStringLiteral("bold"),heading},{QStringLiteral("alignment"),QStringLiteral("auto")},
                    {QStringLiteral("linePercent"),130},{QStringLiteral("afterPt"),6}};
                const QJsonObject previous=region.value(QStringLiteral("style")).toObject();
                if (previous.contains(QStringLiteral("direction"))) style.insert(QStringLiteral("direction"),previous.value(QStringLiteral("direction")));
                region.insert(QStringLiteral("style"),style);
                selected.replace(j,region);
            }
        }
        if (settings.monochrome) {
            for (qsizetype j = 0; j < selected.size(); ++j) {
                QJsonObject region = selected.at(j).toObject();
                if (region.value(QStringLiteral("type")).toString() == QStringLiteral("table")) {
                    QJsonObject table=region.value(QStringLiteral("tableStyle")).toObject();
                    for (const QString &key:{QStringLiteral("headerFill"),QStringLiteral("bodyFill"),QStringLiteral("alternateFill")}) table.remove(key);
                    table.insert(QStringLiteral("textColor"),QStringLiteral("#000000"));
                    table.insert(QStringLiteral("borderColor"),QStringLiteral("#000000"));
                    region.insert(QStringLiteral("tableStyle"),table);
                    selected.replace(j,region);
                    continue;
                }
                QJsonObject style = effectiveStyle(region);
                style.insert(QStringLiteral("color"), QStringLiteral("#000000"));
                style.remove(QStringLiteral("highlight"));
                region.insert(QStringLiteral("style"), style);
                selected.replace(j, region);
            }
        }
        const QVariantList regions = record.value(QStringLiteral("figures")).toList();
        if (regions.size() > 16) return false;
        if (!regions.isEmpty() && format != QStringLiteral("txt")) {
            const QFileInfo preview(pagePath(folder,i,QStringLiteral("png")));
            if (!preview.isFile() || preview.isSymLink()) return false;
            QImageReader reader(preview.absoluteFilePath());
            const QSize size = reader.size();
            if (!size.isValid() || qint64(size.width()) * size.height() > 16000000) return false;
            const QImage source = reader.read();
            if (source.isNull()) return false;
            for (const QVariant &value : regions) {
                QRectF rect;
                if (!figureRect(QJsonArray::fromVariantList(value.toList()), rect)) return false;
                const QRect crop = QRectF(rect.x()*size.width(), rect.y()*size.height(),
                    rect.width()*size.width(), rect.height()*size.height()).toAlignedRect().intersected(source.rect());
                if (crop.width() < 2 || crop.height() < 2 || figures.size() >= 1000) return false;
                QImage image = source.copy(crop);
                if (settings.monochrome) image=image.convertToFormat(QImage::Format_Grayscale8);
                if (image.isNull()) return false;
                figurePixels += qint64(image.width()) * image.height();
                if (figurePixels > 16000000) return false;
                QByteArray png;
                QBuffer buffer(&png);
                if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return false;
                figureBytes += png.size();
                if (figureBytes > 32LL * 1024 * 1024) return false;
                selected.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("figure")},
                    {QStringLiteral("figureIndex"), int(figures.size())}});
                figures.append({png, image.size()});
            }
        }
        structureBytes += QJsonDocument(selected).toJson(QJsonDocument::Compact).size();
        if (structureBytes > maxBookText) return false;
        structuredPages << selected;
    }
    if (format.endsWith(QStringLiteral("docx"))) return writeDocx(output, structuredPages, settings, figures);
    if (format == QStringLiteral("txt"))
        return writeBytes(output, texts.join(settings.pageBreaks ? QStringLiteral("\n\f\n") : QStringLiteral("\n\n")).toUtf8());
    if (format == QStringLiteral("html")) {
        const QByteArray html = bookXhtml(structuredPages, false, figures, settings);
        return !html.isEmpty() && writeBytes(output, html);
    }
    if (format == QStringLiteral("epub"))
        return writeEpub(output, structuredPages, project.value(QStringLiteral("languages")).toString(), figures, settings);
    const bool odt = format == QStringLiteral("odt");
    if (!odt && !format.endsWith(QStringLiteral("pdf"))) return false;
    // Verify the actual staged PDF before replacing the user's destination.
    // The staging directory is on the destination volume and is auto-cleaned.
    QTemporaryDir stage(target.dir().filePath(QStringLiteral(".maenpdf-export-XXXXXX")));
    if (!stage.isValid()) return false;
    const QString staged=stage.filePath(QStringLiteral("document.pdf"));
    QSaveFile file(odt?output:staged);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) return false;
    {
        QTextDocument doc;
        doc.setMetaInformation(QTextDocument::DocumentTitle,settings.title);
        QTextCursor cursor(&doc);
        for (qsizetype i = 0; i < structuredPages.size(); ++i) {
            if (i) {
                QTextBlockFormat block;
                if (settings.pageBreaks) block.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                cursor.insertBlock(block, QTextCharFormat());
            }
            bool first = true;
            for (const QJsonValue &value : structuredPages.at(i)) {
                const QJsonObject item = value.toObject();
                const QString kind = item.value(QStringLiteral("type")).toString();
                if (!first) cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
                first = false;
                if (kind == QStringLiteral("figure")) {
                    const int number = item.value(QStringLiteral("figureIndex")).toInt();
                    const ExportFigure &figure = figures.at(number);
                    const QImage image = QImage::fromData(figure.png, "PNG");
                    if (image.isNull()) return false;
                    const QString name = QStringLiteral("maenpdf:/") + figureName(number);
                    doc.addResource(QTextDocument::ImageResource, QUrl(name), image);
                    const double maxWidth = (settings.paperMm.width() - 2 * settings.margin) * 96.0 / 25.4;
                    const double maxHeight = (settings.paperMm.height() - 2 * settings.margin - 12) * 96.0 / 25.4;
                    const double scale = qMin(96.0/150.0, qMin(maxWidth/image.width(), maxHeight/image.height()));
                    QTextImageFormat imageFormat;
                    imageFormat.setName(name);
                    imageFormat.setWidth(image.width() * scale);
                    imageFormat.setHeight(image.height() * scale);
                    cursor.insertImage(imageFormat);
                } else if (kind == QStringLiteral("table")) {
                    const QJsonArray rows = item.value(QStringLiteral("rows")).toArray();
                    QTextTableFormat tableFormat;
                    const QJsonObject tableStyle=item.value(QStringLiteral("tableStyle")).toObject();
                    tableFormat.setBorder(tableStyle.value(QStringLiteral("borders")).toBool(true)?
                        (tableStyle.contains(QStringLiteral("borderEighthPt"))?tableStyle.value(QStringLiteral("borderEighthPt")).toInt()/6.0:0.7):0.0);
                    if (tableStyle.contains(QStringLiteral("borderColor")))
                        tableFormat.setBorderBrush(QBrush(QColor(tableStyle.value(QStringLiteral("borderColor")).toString())));
                    if (tableStyle.contains(QStringLiteral("widthPercent")))
                        tableFormat.setWidth(QTextLength(QTextLength::PercentageLength,tableStyle.value(QStringLiteral("widthPercent")).toInt()));
                    tableFormat.setCellPadding(tableStyle.contains(QStringLiteral("padding"))?
                        tableStyle.value(QStringLiteral("padding")).toInt()*96.0/72.0:4.0);
                    tableFormat.setHeaderRowCount(tableStyle.value(QStringLiteral("header")).toBool()?1:0);
                    if (tableStyle.contains(QStringLiteral("direction")))
                        tableFormat.setLayoutDirection(tableStyle.value(QStringLiteral("direction")).toString()==QStringLiteral("rtl")?Qt::RightToLeft:Qt::LeftToRight);
                    const QString tableAlign=tableStyle.value(QStringLiteral("alignment")).toString();
                    if (!tableAlign.isEmpty()) tableFormat.setAlignment(tableAlign==QStringLiteral("center")?Qt::AlignHCenter:
                        tableAlign==QStringLiteral("right")?Qt::AlignRight:Qt::AlignLeft);
                    QTextTable *table = cursor.insertTable(int(rows.size()), int(rows.first().toArray().size()), tableFormat);
                    for (int r = 0; r < rows.size(); ++r) {
                        const QJsonArray cells = rows.at(r).toArray();
                        for (int c = 0; c < cells.size(); ++c) {
                            QTextTableCell cell=table->cellAt(r,c);
                            QTextCharFormat cellFormat=cell.format();
                            const QString fill=tableFill(tableStyle,r);
                            if (!fill.isEmpty()) cellFormat.setBackground(QColor(fill));
                            const QString vertical=tableStyle.value(QStringLiteral("verticalAlignment")).toString();
                            if (!vertical.isEmpty()) cellFormat.setVerticalAlignment(vertical==QStringLiteral("center")?QTextCharFormat::AlignMiddle:
                                vertical==QStringLiteral("bottom")?QTextCharFormat::AlignBottom:QTextCharFormat::AlignTop);
                            cell.setFormat(cellFormat);
                            QTextCursor cellCursor=cell.firstCursorPosition();
                            QTextCharFormat cellStyle;
                            if (r==0 && tableStyle.value(QStringLiteral("header")).toBool()) cellStyle.setFontWeight(QFont::Bold);
                            if (tableStyle.contains(QStringLiteral("fontSize"))) cellStyle.setFontPointSize(tableStyle.value(QStringLiteral("fontSize")).toInt());
                            if (tableStyle.contains(QStringLiteral("textColor"))) cellStyle.setForeground(QColor(tableStyle.value(QStringLiteral("textColor")).toString()));
                            const QString text=cells.at(c).toString();
                            const QString alignment=tableStyle.value(QStringLiteral("cellAlignment")).toString();
                            if (!alignment.isEmpty()) {
                                QTextBlockFormat block=cellCursor.blockFormat();
                                block.setAlignment(alignment==QStringLiteral("center")?Qt::AlignHCenter:
                                    alignment==QStringLiteral("right") || (alignment==QStringLiteral("auto") && text.isRightToLeft())?Qt::AlignRight:Qt::AlignLeft);
                                cellCursor.setBlockFormat(block);
                            }
                            cellCursor.insertText(text,cellStyle);
                        }
                    }
                    cursor.movePosition(QTextCursor::End);
                } else {
                    const QString text = item.value(QStringLiteral("text")).toString();
                    const QJsonObject settings = effectiveStyle(item);
                    QTextCharFormat style;
                    style.setFontPointSize(settings.value(QStringLiteral("size")).toDouble());
                    style.setFontWeight(settings.value(QStringLiteral("bold")).toBool() ? QFont::Bold : QFont::Normal);
                    style.setFontItalic(settings.value(QStringLiteral("italic")).toBool());
                    style.setFontUnderline(settings.value(QStringLiteral("underline")).toBool());
                    style.setFontStrikeOut(settings.value(QStringLiteral("strike")).toBool());
                    const QString highlight = settings.value(QStringLiteral("highlight")).toString();
                    if (highlight.startsWith(QLatin1Char('#'))) style.setBackground(QColor(highlight));
                    if (settings.contains(QStringLiteral("letterSpacingPt"))) {
                        style.setFontLetterSpacingType(QFont::AbsoluteSpacing);
                        style.setFontLetterSpacing(settings.value(QStringLiteral("letterSpacingPt")).toInt()*96.0/72.0);
                    }
                    const QString family = settings.value(QStringLiteral("family")).toString();
                    if (!family.isEmpty()) style.setFontFamilies(QStringList{family});
                    const QString color = settings.value(QStringLiteral("color")).toString();
                    if (!color.isEmpty()) style.setForeground(QColor(color));
                    const QString alignment = styleAlignment(settings, text);
                    QTextBlockFormat paragraph = cursor.blockFormat();
                    paragraph.setHeadingLevel(headingLevel(item));
                    if (settings.contains(QStringLiteral("linePercent")))
                        paragraph.setLineHeight(settings.value(QStringLiteral("linePercent")).toInt(), QTextBlockFormat::ProportionalHeight);
                    if (settings.contains(QStringLiteral("afterPt")))
                        paragraph.setBottomMargin(settings.value(QStringLiteral("afterPt")).toInt() * 96.0 / 72.0);
                    if (settings.contains(QStringLiteral("beforePt")))
                        paragraph.setTopMargin(settings.value(QStringLiteral("beforePt")).toInt()*96.0/72.0);
                    if (settings.contains(QStringLiteral("leftPt")))
                        paragraph.setLeftMargin(settings.value(QStringLiteral("leftPt")).toInt()*96.0/72.0);
                    if (settings.contains(QStringLiteral("rightPt")))
                        paragraph.setRightMargin(settings.value(QStringLiteral("rightPt")).toInt()*96.0/72.0);
                    if (settings.contains(QStringLiteral("firstPt")))
                        paragraph.setTextIndent(settings.value(QStringLiteral("firstPt")).toInt()*96.0/72.0);
                    if (settings.value(QStringLiteral("keepLines")).toBool()) paragraph.setNonBreakableLines(true);
                    if (cursor.position() > 0 && settings.value(QStringLiteral("pageBreakBefore")).toBool())
                        paragraph.setPageBreakPolicy(paragraph.pageBreakPolicy() | QTextFormat::PageBreak_AlwaysBefore);
                    paragraph.setLayoutDirection(styleRtl(settings,text) ? Qt::RightToLeft : Qt::LeftToRight);
                    paragraph.setAlignment(alignment == QStringLiteral("center") ? Qt::AlignHCenter :
                        alignment == QStringLiteral("right") ? Qt::AlignRight :
                        alignment == QStringLiteral("justify") ? Qt::AlignJustify : Qt::AlignLeft);
                    cursor.setBlockFormat(paragraph);
                    forInlineRuns(text,item.value(QStringLiteral("inlineRuns")).toArray(),
                        [&](const QString &segment,const QJsonObject &run) {
                            QTextCharFormat selectedStyle=style;
                            if (run.value(QStringLiteral("bold")).toBool()) selectedStyle.setFontWeight(QFont::Bold);
                            if (run.value(QStringLiteral("italic")).toBool()) selectedStyle.setFontItalic(true);
                            if (run.value(QStringLiteral("underline")).toBool()) selectedStyle.setFontUnderline(true);
                            if (run.value(QStringLiteral("strike")).toBool()) selectedStyle.setFontStrikeOut(true);
                            cursor.insertText(segment,selectedStyle);
                        });
                }
            }
        }
        if (odt) {
            QByteArray package;
            QBuffer buffer(&package);
            if (!buffer.open(QIODevice::WriteOnly)) return false;
            QTextDocumentWriter writer(&buffer, QByteArrayLiteral("ODF"));
            if (!writer.write(&doc) || package.size() > 128LL * 1024 * 1024 ||
                file.write(package) != package.size()) return false;
        } else {
            QPdfWriter writer(&file);
            writer.setTitle(settings.title);
            writer.setCreator(QStringLiteral("MaenPDF"));
            writer.setResolution(144);
            if (!writer.setPageSize(QPageSize(settings.paperMm, QPageSize::Millimeter, QString(), QPageSize::ExactMatch)) ||
                !writer.setPageMargins(QMarginsF(settings.margin, settings.margin, settings.margin, settings.margin),
                                       QPageLayout::Millimeter)) return false;
            doc.print(&writer);
        }
    }
    if (!file.commit()) return false;
    if (odt) return true;
    {
        QPdfDocument verification;
        if (verification.load(staged)!=QPdfDocument::Error::None ||
            verification.pageCount()<1 || verification.pageCount()>100000) return false;
        for (int i=0;i<verification.pageCount();++i) {
            const QSizeF size=verification.pagePointSize(i);
            const double expectedW=settings.paperMm.width()*72.0/25.4;
            const double expectedH=settings.paperMm.height()*72.0/25.4;
            if (!size.isValid() || qAbs(size.width()-expectedW)>3.0 ||
                qAbs(size.height()-expectedH)>3.0) return false;
        }
    }
    QFile input(staged);
    if (!input.open(QIODevice::ReadOnly) || input.size()<=0 ||
        input.size()>512LL*1024*1024 || QFileInfo(output).isSymLink()) return false;
    QSaveFile published(output);
    published.setDirectWriteFallback(false);
    if (!published.open(QIODevice::WriteOnly)) return false;
    const qint64 expected=input.size();
    qint64 copied=0;
    QByteArray chunk(1024*1024,Qt::Uninitialized);
    while (!input.atEnd()) {
        const qint64 n=input.read(chunk.data(),chunk.size());
        if (n<=0 || n>expected-copied || published.write(chunk.constData(),n)!=n) return false;
        copied+=n;
    }
    return copied==expected && !QFileInfo(output).isSymLink() && published.commit();
}
}
