#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <QVariantMap>
#include <QStringList>
#include <QImage>
#include <QHash>
#include <functional>

namespace BookProject {
QJsonObject readObject(const QString &path);
bool writeObject(const QString &path, const QJsonObject &object);
QString pagePath(const QString &folder, int page, const QString &extension);
QJsonObject manifest(const QString &folder);
// Non-destructive output order; source indices remain stable for OCR and review.
QJsonArray exportPageOrder(const QJsonObject &project);
bool saveExportPageOrder(const QString &folder, const QVariantList &order);
bool saveBookMetadata(const QString &folder, const QVariantMap &metadata);
QString sourceDigest(const QString &path);
bool retainSource(const QString &input, const QString &folder, const QString &digest);
bool publishSourceVersion(const QString &input, const QString &folder, const QString &name, const QString &digest);
bool retainPhotos(const QStringList &inputs, const QString &folder, int spreadOrder, QStringList &retained, const QVariantMap &settings = {},
                  const std::function<bool()> &cancelled = {}, const QHash<QString, QString> &entryNames = {});
QVariantMap pendingPhotoImport(const QString &folder);
bool recoverPhotos(const QString &folder, QStringList &retained, QVariantMap &settings);
bool verifyOriginalPhotos(const QString &folder, QStringList &retained, int &mappedPages);
bool verifyAppendedPhotoBatches(const QString &folder, const QJsonObject &project);
QString projectSource(const QString &folder, const QJsonObject &project);
QImage cleanScan(const QImage &source);
bool validScanProfile(const QJsonObject &profile);
// Descriptive image evidence, not an OCR accuracy score.
QJsonObject scanQuality(const QImage &source);
// Returns 0 for a single page; otherwise a safe split column. Modes 3/4 opt into gutter estimation.
int spreadSplitColumn(const QImage &source, int spreadOrder);
QVariantList suggestPageCorners(const QImage &source);
QImage rectifyScan(const QImage &source, const QVariantList &corners);
QImage rotateScan(const QImage &source, int degrees);
QVariantMap orientationFromOsd(const QString &report);
// Conservative script hint; both recognition languages remain enabled.
QString bilingualOrderFromOsd(const QString &report);
QImage enhanceScan(const QImage &source, int mode);
// Read-only, bounded preview of one filter; geometry and project state unchanged.
QVariantMap scanFilterPreview(const QImage &source,int mode);
// Conservative estimate for a symmetric line bow; zero means no reliable correction.
int suggestBow(const QImage &source);
QImage flattenBow(const QImage &source, int percent);
bool writePreview(const QString &path, const QImage &image);
bool validPageRecord(const QJsonObject &record, int index);
// Descriptive script evidence, not a full language-identification model.
QString scriptEvidence(int arabicWords, int latinWords, int totalWords);
QVariantMap page(const QString &folder, int index);
QVariantList reviewQueue(const QString &folder);
QVariantMap marginCandidates(const QString &folder,int first,int last);
// Workspace annotations are separate from OCR records and never exported.
bool savePageMemo(const QString &folder,int index,const QVariantMap &memo);
QVariantMap pageMemo(const QString &folder,int index);
QVariantMap pageOverview(const QString &folder,int first,int last,const QString &filter,bool priorityFirst);
QVariantMap auditProject(const QString &folder);
// Create a new independently reopenable, checksummed local project snapshot.
QVariantMap backupProject(const QString &folder,const QString &destinationParent,
    const std::function<bool()> &cancelled={},const std::function<void(int,int)> &progress={});
QVariantMap verifyBackup(const QString &folder,const std::function<bool()> &cancelled={},
    const std::function<void(int,int)> &progress={});
QVariantMap searchBook(const QString &folder, const QString &needle, bool caseSensitive, bool wholeWord = false);
bool markReviewed(const QString &folder, int index, bool reviewed);
bool addFigure(const QString &folder, int index, const QVariantList &rect);
bool removeLastFigure(const QString &folder, int index);
bool saveFigures(const QString &folder, int index, const QVariantList &figures);
// Conservative dense non-text region proposals in original image coordinates.
QVariantList suggestFigures(const QImage &source, const QJsonArray &words, const QJsonArray &existing);
void rememberPrevious(QJsonObject &next, const QJsonObject &previous);
bool edit(const QString &folder, int index, const QString &text);
bool restorePrevious(const QString &folder, int index);
bool restoreNext(const QString &folder, int index);
QStringList suggest(const QString &folder, int index, const QString &word);
bool addDictionaryWord(const QString &folder, const QString &word);
QVariantMap previewReplacement(const QString &folder, const QString &needle, const QString &replacement, const QVariantMap &options);
bool replaceAll(const QString &folder, const QString &needle, const QString &replacement, int &occurrences, int &changedPages, const QVariantMap &options = {});
bool editLayout(const QString &folder, int index, const QVariantList &regions);
QVariantMap exportReadiness(const QString &folder,int first,int last);
bool exportDocument(const QString &folder, const QString &output, const QString &format, const QVariantMap &options = {});
}
