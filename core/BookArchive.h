#pragma once
#include <QString>
#include <QStringList>
#include <functional>

namespace BookArchive {
// The caller supplies a private empty temporary directory. Returned paths use
// generated filenames, never paths supplied by the archive.
bool extractImages(const QString &archive, const QString &destination, QStringList &images,
                   const std::function<bool()> &cancelled = {});
}
