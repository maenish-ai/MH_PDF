#pragma once
#include <QImage>
#include <QJsonArray>
#include <QString>

namespace BookLayout {
// Conservative OCR structure; original OCR text remains independently stored.
QJsonArray analyze(const QJsonArray &words, const QImage &recognitionImage);
QJsonArray plain(const QString &text);
// Returns a proposal for two to four clearly separated, vertically overlapping columns,
// optionally with noninterleaved full-width headings above or below.
QJsonArray proposeColumns(const QJsonArray &regions, bool rightFirst);
QString toText(const QJsonArray &regions);
// Conservative token inventory comparison; permits reading-order changes but not omitted or duplicated words.
bool sameTextInventory(const QString &left,const QString &right);
bool valid(const QJsonArray &regions);
// Preserve only emphasis ranges wholly outside the changed text interval.
QJsonArray remapInline(const QString &before,const QString &after,const QJsonArray &runs);
}
