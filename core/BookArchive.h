#pragma once
#include <QString>
#include <QStringList>
#include <QHash>
#include <functional>

namespace BookArchive {
// The caller supplies a private empty temporary directory. Returned paths use
// generated filenames, never paths supplied by the archive.
bool extractImages(const QString &archive, const QString &destination, QStringList &images,
                   const std::function<bool()> &cancelled = {}, QHash<QString, QString> *entryNames = nullptr);
// Only distinct, exact staged paths from this review may be imported.
bool validSelection(const QStringList &available, const QStringList &ordered);
}
