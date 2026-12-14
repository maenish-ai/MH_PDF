#include "BookProject.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSaveFile>
#include <QPdfWriter>
#include <QPageSize>
#include <QPageLayout>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextBlockFormat>
#include <QUrl>
#include <QXmlStreamWriter>
#include <QVector>

namespace {
constexpr qint64 maxPageBytes = 32 * 1024 * 1024;
constexpr qint64 maxBookText = 64 * 1024 * 1024;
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
// Small, uncompressed ZIP32 writer for the three standard OOXML parts.
// All entry names are constants; no archive extraction or user-controlled paths.
bool writeDocx(const QString &output, const QStringList &pages) {
    QByteArray document;
    QXmlStreamWriter xml(&document);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("w:document"));
    xml.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/wordprocessingml/2006/main"), QStringLiteral("w"));
    xml.writeStartElement(QStringLiteral("w:body"));
    for (qsizetype index = 0; index < pages.size(); ++index) {
        if (index) {
            xml.writeStartElement(QStringLiteral("w:p"));
            xml.writeStartElement(QStringLiteral("w:r"));
            xml.writeEmptyElement(QStringLiteral("w:br"));
            xml.writeAttribute(QStringLiteral("w:type"), QStringLiteral("page"));
            xml.writeEndElement();
            xml.writeEndElement();
        }
        for (const QString &line : pages.at(index).split(QLatin1Char('\n'))) {
            xml.writeStartElement(QStringLiteral("w:p"));
            if (line.isRightToLeft()) {
                xml.writeStartElement(QStringLiteral("w:pPr"));
                xml.writeEmptyElement(QStringLiteral("w:bidi"));
                xml.writeEndElement();
            }
            xml.writeStartElement(QStringLiteral("w:r"));
            xml.writeStartElement(QStringLiteral("w:t"));
            xml.writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
            xml.writeCharacters(line);
            xml.writeEndElement();
            xml.writeEndElement();
            xml.writeEndElement();
        }
    }
    xml.writeStartElement(QStringLiteral("w:sectPr"));
    xml.writeEmptyElement(QStringLiteral("w:pgSz"));
    xml.writeAttribute(QStringLiteral("w:w"), QStringLiteral("11906"));
    xml.writeAttribute(QStringLiteral("w:h"), QStringLiteral("16838"));
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) return false;
    QVector<ZipEntry> entries{
        {"[Content_Types].xml", R"(<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>)"},
        {"_rels/.rels", R"(<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>)"},
        {"word/document.xml", document}
    };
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
}

namespace BookProject {
QJsonObject readObject(const QString &path) {
    QFile file(path);
    if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > maxPageBytes)
        return {};
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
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
    const int count = result.value(QStringLiteral("pageCount")).toInt();
    if (result.value(QStringLiteral("schema")).toInt() != 1 || count < 1 || count > 100000)
        return {};
    return result;
}
QString sourceDigest(const QString &path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}
bool writePreview(const QString &path, const QImage &image) {
    if (QFileInfo(path).isSymLink()) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && image.save(&file, "PNG") && file.commit();
}
QVariantMap page(const QString &folder, int index) {
    const QJsonObject project = manifest(folder);
    if (index < 0 || index >= project.value(QStringLiteral("pageCount")).toInt()) return {};
    QJsonObject record = readObject(pagePath(folder, index, QStringLiteral("json")));
    if (!record.value(QStringLiteral("index")).isDouble() || record.value(QStringLiteral("index")).toInt() != index ||
        !record.value(QStringLiteral("text")).isString()) return {};
    const QString preview = pagePath(folder, index, QStringLiteral("png"));
    if (QFileInfo(preview).isSymLink() || !QFileInfo(preview).isFile()) return {};
    QVariantMap result = record.toVariantMap();
    result.insert(QStringLiteral("preview"), QUrl::fromLocalFile(preview));
    return result;
}
bool edit(const QString &folder, int index, const QString &text) {
    if (page(folder, index).isEmpty() || text.size() > maxPageBytes / 4) return false;
    const QString path = pagePath(folder, index, QStringLiteral("json"));
    QJsonObject record = readObject(path);
    record.insert(QStringLiteral("text"), text);
    return writeObject(path, record);
}
bool exportDocument(const QString &folder, const QString &output, const QString &format) {
    const QJsonObject project = manifest(folder);
    if (project.isEmpty() || output.isEmpty() || QFileInfo(output).isSymLink()) return false;
    const QFileInfo target(output);
    const QFileInfo original(project.value(QStringLiteral("source")).toString());
    if (target.absoluteFilePath() == original.absoluteFilePath() ||
        (!target.canonicalFilePath().isEmpty() && target.canonicalFilePath() == original.canonicalFilePath()))
        return false;
    const int count = project.value(QStringLiteral("pageCount")).toInt();
    QStringList texts;
    qint64 total = 0;
    for (int i = 0; i < count; ++i) {
        const QVariantMap record = page(folder, i);
        if (record.isEmpty()) return false;
        const QString text = record.value(QStringLiteral("text")).toString();
        total += text.size() * 2;
        if (total > maxBookText) return false;
        texts << text;
    }
    if (format == QStringLiteral("docx")) return writeDocx(output, texts);
    if (format == QStringLiteral("txt"))
        return writeBytes(output, texts.join(QStringLiteral("\n\f\n")).toUtf8());
    if (format != QStringLiteral("pdf")) return false;
    QSaveFile file(output);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) return false;
    {
        QPdfWriter writer(&file);
        writer.setResolution(144);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(18, 18, 18, 18), QPageLayout::Millimeter);
        QTextDocument doc;
        QTextCursor cursor(&doc);
        for (qsizetype i = 0; i < texts.size(); ++i) {
            if (i) {
                QTextBlockFormat block;
                block.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                cursor.insertBlock(block);
            }
            cursor.insertText(texts.at(i));
        }
        doc.print(&writer);
    }
    return file.commit();
}
}
