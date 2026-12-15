#pragma once
#include <QString>
#include <QStringList>
#include <QHash>
#include <functional>

class QIODevice;
namespace BookArchive {
// Exact-length stream copy into an already opened destination. Does not
// publish atomically; the caller owns the destination and error handling.
bool copyExact(QIODevice &source,QIODevice &destination,qint64 expected);
bool sameStream(QIODevice &source,QIODevice &destination,qint64 expected);
// Stream a selected input into a private staging file, without trusting its size.
bool copyBounded(QIODevice &source,const QString &destination,qint64 limit,
                 const std::function<bool()> &cancelled = {});
// The caller supplies a private empty temporary directory. Returned paths use
// generated filenames, never paths supplied by the archive.
bool extractImages(const QString &archive, const QString &destination, QStringList &images,
                   const std::function<bool()> &cancelled = {}, QHash<QString, QString> *entryNames = nullptr);
// Only distinct, exact staged paths from this review may be imported.
bool validSelection(const QStringList &available, const QStringList &ordered);
}
