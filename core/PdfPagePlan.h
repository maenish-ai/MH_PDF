#pragma once
#include <QString>
#include <QList>

namespace PdfPagePlan {
// One-based, ordered and distinct page numbers. Inclusive descending ranges
// are allowed. Reject ambiguous or excessive plans instead of clipping them.
QList<int> parse(const QString &spec,int pageCount);
QString providerRange(const QList<int> &pages);
}
