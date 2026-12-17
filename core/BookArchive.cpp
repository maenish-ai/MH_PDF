#include "BookArchive.h"
#include "miniz.h"
#include <QByteArray>
#include <QByteArrayView>
#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QImageReader>
#include <QImage>
#include <QLocale>
#include <QSet>
#include <QStorageInfo>
#include <QList>
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <limits>

namespace {
constexpr size_t allocationLimit = 64U * 1024U * 1024U;
constexpr quint64 fileLimit = 64ULL * 1024ULL * 1024ULL;
constexpr quint64 totalLimit = 4ULL * 1024ULL * 1024ULL * 1024ULL;
constexpr quint64 archiveLimit = 8ULL * 1024ULL * 1024ULL * 1024ULL;
constexpr unsigned entryLimit = 10000;
struct Budget { size_t used = 0; };
struct alignas(std::max_align_t) Allocation { size_t bytes; };

void *allocate(void *opaque, size_t count, size_t size) {
    Budget *budget = static_cast<Budget *>(opaque);
    if (size && count > allocationLimit / size) return nullptr;
    const size_t bytes = count * size;
    if (bytes > allocationLimit - budget->used) return nullptr;
    auto *header = static_cast<Allocation *>(std::malloc(sizeof(Allocation) + bytes));
    if (!header) return nullptr;
    header->bytes = bytes;
    budget->used += bytes;
    return header + 1;
}
void release(void *opaque, void *ptr) {
    if (!ptr) return;
    Budget *budget = static_cast<Budget *>(opaque);
    auto *header = static_cast<Allocation *>(ptr) - 1;
    budget->used -= header->bytes;
    std::free(header);
}
void *resize(void *opaque, void *ptr, size_t count, size_t size) {
    if (!ptr) return allocate(opaque, count, size);
    if (size && count > allocationLimit / size) return nullptr;
    const size_t bytes = count * size;
    if (!bytes) { release(opaque, ptr); return nullptr; }
    Budget *budget = static_cast<Budget *>(opaque);
    auto *header = static_cast<Allocation *>(ptr) - 1;
    const size_t old = header->bytes;
    if (bytes > allocationLimit - (budget->used - old)) return nullptr;
    auto *next = static_cast<Allocation *>(std::realloc(header, sizeof(Allocation) + bytes));
    if (!next) return nullptr;
    next->bytes = bytes;
    budget->used = budget->used - old + bytes;
    return next + 1;
}
size_t readArchive(void *opaque, mz_uint64 offset, void *buffer, size_t n) {
    QFile *file = static_cast<QFile *>(opaque);
    if (offset > quint64(file->size()) || n > quint64(file->size()) - offset ||
        n > size_t(std::numeric_limits<qint64>::max()) || !file->seek(qint64(offset))) return 0;
    const qint64 received = file->read(static_cast<char *>(buffer), qint64(n));
    return received < 0 ? 0 : size_t(received);
}
struct Writer {
    QFile *file;
    quint64 limit;
    const std::function<bool()> *cancelled;
    quint64 written = 0;
};
size_t writeEntry(void *opaque, mz_uint64 offset, const void *buffer, size_t n) {
    Writer *writer = static_cast<Writer *>(opaque);
    if ((*writer->cancelled && (*writer->cancelled)()) ||
        offset != writer->written || n > writer->limit - writer->written) return 0;
    const qint64 result = writer->file->write(static_cast<const char *>(buffer), qint64(n));
    if (result < 0) return 0;
    writer->written += quint64(result);
    return size_t(result);
}
struct Archive {
    mz_zip_archive zip{};
    Budget budget;
    bool opened = false;
    ~Archive() { if (opened) mz_zip_reader_end(&zip); }
    bool open(QFile &file) {
        zip.m_pAlloc = allocate;
        zip.m_pFree = release;
        zip.m_pRealloc = resize;
        zip.m_pAlloc_opaque = &budget;
        zip.m_pRead = readArchive;
        zip.m_pIO_opaque = &file;
        opened = mz_zip_reader_init(&zip, mz_uint64(file.size()), 0) != 0;
        return opened;
    }
};
struct Entry { QString name, extension; unsigned index; quint64 size; };

bool safeName(const QString &name) {
    if (name.isEmpty() || name.startsWith(QLatin1Char('/')) ||
        name.contains(QLatin1Char('\\')) || name.contains(QLatin1Char(':')) ||
        name.contains(QChar(0)) || name.contains(QChar(0xfffd))) return false;
    const QStringList components = name.split(QLatin1Char('/'));
    for (qsizetype i = 0; i < components.size(); ++i) {
        const QString &part = components.at(i);
        if (part == QStringLiteral("..") || part == QStringLiteral(".") ||
            (part.isEmpty() && i != components.size() - 1)) return false;
        if (part.endsWith(QLatin1Char(' ')) || part.endsWith(QLatin1Char('.'))) return false;
        for (QChar ch : part) if (ch.unicode() < 32 || ch.unicode() == 127) return false;
    }
    return true;
}
}

namespace BookArchive {
static bool writeChunk(QIODevice &destination,const char *buffer,qint64 count) {
    qint64 offset=0;
    while (offset<count) {
        const qint64 n=destination.write(buffer+offset,count-offset);
        if (n<=0 || n>count-offset) return false;
        offset+=n;
    }
    return true;
}
bool copyExact(QIODevice &source,QIODevice &destination,qint64 expected) {
    if (!source.isReadable() || !destination.isWritable() || expected<=0) return false;
    QByteArray buffer(256*1024,'\0');
    qint64 remaining=expected;
    while (remaining>0) {
        const qint64 n=source.read(buffer.data(),qMin<qint64>(remaining,buffer.size()));
        if (n<=0 || n>remaining || !writeChunk(destination,buffer.constData(),n)) return false;
        remaining-=n;
    }
    char extra=0;
    return source.read(&extra,1)==0 && source.atEnd();
}
bool sameStream(QIODevice &source,QIODevice &destination,qint64 expected) {
    if (!source.isReadable() || !destination.isReadable() || expected<=0) return false;
    QByteArray left(256*1024,'\0'),right(256*1024,'\0');
    auto fill=[](QIODevice &device,char *buffer,qint64 count) {
        qint64 total=0;
        while(total<count) {
            const qint64 n=device.read(buffer+total,count-total);
            if (n<=0) return false;
            total+=n;
        }
        return true;
    };
    while (expected>0) {
        const qint64 n=qMin<qint64>(expected,left.size());
        if (!fill(source,left.data(),n) || !fill(destination,right.data(),n) ||
            QByteArrayView(left.constData(),n)!=QByteArrayView(right.constData(),n)) return false;
        expected-=n;
    }
    char extra=0;
    return source.read(&extra,1)==0 && destination.read(&extra,1)==0 &&
        source.atEnd() && destination.atEnd();
}
bool copyBounded(QIODevice &source,const QString &destination,qint64 limit,
                 const std::function<bool()> &cancelled) {
    if (!source.isReadable() || limit<=0 || QFileInfo(destination).exists() ||
        QFileInfo(destination).isSymLink() || (cancelled && cancelled())) return false;
    QSaveFile output(destination);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) return false;
    QByteArray buffer(256*1024,'\0');
    qint64 total=0;
    for (;;) {
        if (cancelled && cancelled()) return false;
        const qint64 n=source.read(buffer.data(),buffer.size());
        if (n<0 || n>limit-total) return false;
        if (!n) {
            if (!source.atEnd()) return false;
            break;
        }
        if (!writeChunk(output,buffer.constData(),n)) return false;
        total+=n;
    }
    return total>0 && !(cancelled && cancelled()) && output.commit();
}
bool extractImages(const QString &archive, const QString &destination, QStringList &images,
                   const std::function<bool()> &cancelled, QHash<QString, QString> *entryNames) {
    images.clear();
    if (entryNames) entryNames->clear();
    QHash<QString, QString> namesByPath;
    if (cancelled && cancelled()) return false;
    const QDir dir(destination);
    if (!QFileInfo(destination).isDir() || QFileInfo(destination).isSymLink() ||
        !dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
        return false;
    QFile input(archive);
    if (!QFileInfo(archive).isFile() || QFileInfo(archive).isSymLink() || !input.open(QIODevice::ReadOnly) ||
        input.size() <= 0 || quint64(input.size()) > archiveLimit) return false;
    Archive reader;
    if (!reader.open(input)) return false;
    const unsigned count = mz_zip_reader_get_num_files(&reader.zip);
    if (count == 0 || count > entryLimit) return false;
    QSet<QString> extensions;
    const QSet<QString> photoFormats{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
        QStringLiteral("bmp"), QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("webp"),
        QStringLiteral("heic"), QStringLiteral("heif")};
    for (const QByteArray &format : QImageReader::supportedImageFormats()) {
        const QString ext = QString::fromLatin1(format).toLower();
        if (photoFormats.contains(ext)) extensions.insert(ext);
    }
    QList<Entry> entries;
    QSet<QString> names;
    quint64 total = 0;
    for (unsigned index = 0; index < count; ++index) {
        if (cancelled && cancelled()) return false;
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&reader.zip, index, &stat)) return false;
        const unsigned length = mz_zip_reader_get_filename(&reader.zip, index, nullptr, 0);
        if (length < 2 || length > 4096) return false;
        QByteArray bytes(int(length), '\0');
        if (mz_zip_reader_get_filename(&reader.zip, index, bytes.data(), length) != length) return false;
        bytes.chop(1);
        if (bytes.contains('\0')) return false;
        const QString name = QString::fromUtf8(bytes);
        if (name.toUtf8() != bytes || !safeName(name)) return false;
        // Do not accept symbolic links, device files, sockets, etc.
        const unsigned mode = (stat.m_external_attr >> 16) & 0170000U;
        if (mode && mode != 0100000U && mode != 0040000U) return false;
        if (stat.m_is_directory) {
            if (mode == 0100000U) return false;
            continue;
        }
        if (mode == 0040000U || name.endsWith(QLatin1Char('/'))) return false;
        const QString extension = QFileInfo(name).suffix().toLower();
        if (!extensions.contains(extension)) continue;
        if (stat.m_is_encrypted || !stat.m_is_supported || !stat.m_uncomp_size ||
            stat.m_uncomp_size > fileLimit || !stat.m_comp_size || stat.m_comp_size > quint64(input.size()) ||
            stat.m_uncomp_size > stat.m_comp_size * 200ULL ||
            stat.m_uncomp_size > totalLimit - total) return false;
        const QString normalized = name.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (names.contains(normalized)) return false;
        names.insert(normalized);
        total += stat.m_uncomp_size;
        entries.append({name, extension, index, stat.m_uncomp_size});
    }
    if (entries.isEmpty()) return false;
    const QStorageInfo storage(destination);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() >= 0 &&
        quint64(storage.bytesAvailable()) < total + 64ULL * 1024ULL * 1024ULL) return false;
    QCollator collator{QLocale(QLocale::English)};
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(entries.begin(), entries.end(), [&collator](const Entry &a, const Entry &b) {
        const int cmp = collator.compare(a.name, b.name);
        return cmp == 0 ? a.name < b.name : cmp < 0;
    });
    QStringList completed;
    auto cleanup = [&] {
        for (const QString &path : completed) QFile::remove(path);
        return false;
    };
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (cancelled && cancelled()) return cleanup();
        const Entry &entry = entries.at(i);
        const QString path = dir.filePath(QStringLiteral("page-%1.%2").arg(i + 1, 6, 10, QLatin1Char('0')).arg(entry.extension));
        QFile output(path);
        if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return cleanup();
        completed.append(path);
        Writer writer{&output, entry.size, &cancelled};
        const bool success = mz_zip_reader_extract_to_callback(&reader.zip, entry.index, writeEntry, &writer, 0) &&
            writer.written == entry.size && output.flush();
        output.close();
        if (!success) return cleanup();
        bool readable = false;
        {
            QImageReader probe(path);
            probe.setDecideFormatFromContent(true);
            // Release the reader's file handle before cleanup (notably on Windows).
            const QSize size = probe.size();
            const QByteArray format = probe.format().toLower();
            const QByteArray ext = entry.extension.toLatin1();
            const bool formatMatches = format == ext ||
                ((format == "jpeg" || format == "jpg") && (ext == "jpeg" || ext == "jpg")) ||
                ((format == "tiff" || format == "tif") && (ext == "tiff" || ext == "tif")) ||
                ((format == "heif" || format == "heic") && (ext == "heif" || ext == "heic"));
            if (probe.canRead() && formatMatches && !size.isEmpty() &&
                qint64(size.width()) * size.height() <= 64000000 &&
                !(cancelled && cancelled())) {
                // Validate actual pixel decoding, not only the image header.
                // Release the decoded image before advancing to the next entry.
                const QImage decoded = probe.read();
                readable = !decoded.isNull() && decoded.size() == size;
            }
        }
        if (!readable) return cleanup();
        if (entryNames) namesByPath.insert(path, entry.name);
    }
    if (cancelled && cancelled()) return cleanup();
    images = completed;
    if (entryNames) *entryNames = namesByPath;
    return true;
}
bool validSelection(const QStringList &available, const QStringList &ordered) {
    if (ordered.isEmpty() || ordered.size() > available.size()) return false;
    QSet<QString> allowed;
    for (const QString &path : available) {
        if (path.isEmpty() || allowed.contains(path)) return false;
        allowed.insert(path);
    }
    for (const QString &path : ordered) if (!allowed.remove(path)) return false;
    return true;
}
}
