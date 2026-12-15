#pragma once
#include <QImage>
#include <QJsonArray>
#include <QString>

namespace BookLayout {
// Conservative OCR structure; original OCR text remains independently stored.
QJsonArray analyze(const QJsonArray &words, const QImage &recognitionImage);
QJsonArray plain(const QString &text);
// Returns a proposal only for two clearly separated, overlapping columns.
QJsonArray proposeColumns(const QJsonArray &regions, bool rightFirst);
QString toText(const QJsonArray &regions);
bool valid(const QJsonArray &regions);
}
