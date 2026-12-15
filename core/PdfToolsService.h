#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QSize>
#include <QStringList>
#include <QHash>
#include <atomic>
#include <functional>
#include <memory>

class QPdfDocument;
class QTemporaryDir;

class PdfToolsService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap providers READ providers NOTIFY providersChanged)
    Q_PROPERTY(QString defaultOcrLanguages READ defaultOcrLanguages CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString currentOperation READ currentOperation NOTIFY busyChanged)
public:
    explicit PdfToolsService(QObject *parent = nullptr);

    QVariantMap providers() const;
    QString defaultOcrLanguages() const { return QStringLiteral("eng+ara"); }
    bool busy() const { return m_busy.load(); }
    QString currentOperation() const { return m_currentOperation; }

    Q_INVOKABLE void refreshProviders();
    Q_INVOKABLE QString normalizePath(const QString &path) const;
    Q_INVOKABLE bool optimizePdf(const QString &input, const QString &output);
    Q_INVOKABLE bool linearizePdf(const QString &input, const QString &output);
    Q_INVOKABLE bool repairPdf(const QString &input, const QString &output);
    Q_INVOKABLE bool decryptPdf(const QString &input, const QString &output, const QString &password);
    Q_INVOKABLE QString checkPdf(const QString &input);
    bool selectPdfPages(const QString &input,const QString &output,const QString &selection);
    Q_INVOKABLE bool splitPdf(const QString &input, const QString &outputDirectory, int pagesPerFile = 1);
    Q_INVOKABLE bool exportImages(const QString &input, const QString &outputDirectory, int dpi = 144,
                                  const QString &password = QString());
    Q_INVOKABLE bool imageToPdf(const QString &image, const QString &output);
    Q_INVOKABLE bool imagesToPdf(const QStringList &images, const QString &output, int spreadOrder = 0, bool preserveOrder = false);
    Q_INVOKABLE bool safeFlattenPdf(const QString &input, const QString &output, int dpi = 150,
                                    const QString &password = QString());
    Q_INVOKABLE QVariantList comparePdf(const QString &first, const QString &second, int maxPages = 0,
                                        const QString &firstPassword = QString(),
                                        const QString &secondPassword = QString());
    Q_INVOKABLE bool ocrToSearchablePdf(const QString &input, const QString &output,
                                        const QString &languages = QStringLiteral("eng+ara"), int dpi = 150,
                                        const QString &password = QString(), bool preserveExistingText = false);
    Q_INVOKABLE bool officeToPdf(const QString &input, const QString &outputDirectory);
    Q_INVOKABLE QStringList ocrLanguages();

    Q_INVOKABLE bool startOptimizePdf(const QString &input, const QString &output);
    Q_INVOKABLE bool startLinearizePdf(const QString &input, const QString &output);
    Q_INVOKABLE bool startRepairPdf(const QString &input, const QString &output);
    Q_INVOKABLE bool startDecryptPdf(const QString &input, const QString &output, const QString &password);
    Q_INVOKABLE QVariantList previewPdfPagePlan(const QString &selection,int pageCount) const;
    Q_INVOKABLE bool startSelectPdfPages(const QString &input,const QString &output,const QString &selection);
    Q_INVOKABLE bool startSplitPdf(const QString &input, const QString &outputDirectory, int pagesPerFile = 1);
    Q_INVOKABLE bool startExportImages(const QString &input, const QString &outputDirectory, int dpi = 144, const QString &password = QString());
    Q_INVOKABLE bool startImageToPdf(const QString &image, const QString &output);
    Q_INVOKABLE bool startImagesToPdf(const QStringList &images, const QString &output);
    Q_INVOKABLE bool startSafeFlattenPdf(const QString &input, const QString &output, int dpi = 150, const QString &password = QString());
    Q_INVOKABLE bool startComparePdf(const QString &first, const QString &second, int maxPages = 0);
    Q_INVOKABLE bool startOcrToSearchablePdf(const QString &input, const QString &output, const QString &languages = QStringLiteral("eng+ara"), int dpi = 150, const QString &password = QString(), bool preserveExistingText = false);
    Q_INVOKABLE bool startOfficeToPdf(const QString &input, const QString &outputDirectory);
    Q_INVOKABLE bool startCheckPdf(const QString &input);
    bool recognizeBook(const QString &input, const QString &folder, const QString &languages, int dpi, bool clean = false, int targetPage = -1, const QVariantList &corners = QVariantList(), int segmentation = 0, int rotation = -1, bool resetCorners = false, int enhancement = -1, int bow = 999, bool autoCrop = false, const QString &pageLanguage = QString(), bool autoOrientation = false, const QVariantMap &scanProfile = {});
    Q_INVOKABLE bool startBookOcr(const QString &input, const QString &folder, const QString &languages, int dpi, bool clean, bool autoCrop = false, bool autoOrientation = false, const QVariantMap &scanProfile = {});
    QVariantList inspectBookImages(const QStringList &images, const std::function<bool()> &cancelled = {},
                                  const QHash<QString, QString> &entryNames = {});
    Q_INVOKABLE bool startInspectBookImages(const QStringList &images);
    Q_INVOKABLE bool startInspectBookFolder(const QString &folder);
    Q_INVOKABLE bool startInspectBookZip(const QString &archive);
    Q_INVOKABLE void discardBookZipReview();
    Q_INVOKABLE bool startBookFromReviewedZip(const QStringList &images, const QString &folder, bool clean, int spreadOrder, const QString &languages, int dpi, bool autoCrop = false, bool autoOrientation = false, const QVariantMap &scanProfile = {});
    Q_INVOKABLE bool startBookFromImages(const QStringList &images, const QString &folder, bool clean, int spreadOrder, const QString &languages, int dpi, bool autoCrop = false, bool autoOrientation = false, const QVariantMap &scanProfile = {});
    Q_INVOKABLE bool startBookFromZip(const QString &archive, const QString &folder, bool clean, int spreadOrder, const QString &languages, int dpi, bool autoCrop = false, bool autoOrientation = false, const QVariantMap &scanProfile = {});
    Q_INVOKABLE bool resumeBook(const QString &folder);
    bool appendBookPdf(const QString &folder, const QString &input);
    Q_INVOKABLE bool startAppendBookPdf(const QString &folder, const QString &input);
    bool appendBookImages(const QString &folder, const QStringList &images, int spreadOrder = 0,
                          const QHash<QString, QString> &entryNames = {});
    bool appendBookZip(const QString &folder, const QString &archive, int spreadOrder = 0);
    Q_INVOKABLE bool startAppendBookReviewedZip(const QString &folder, const QStringList &images, int spreadOrder = 0);
    Q_INVOKABLE bool startAppendBookImages(const QString &folder, const QStringList &images, int spreadOrder = 0);
    Q_INVOKABLE QVariantMap previewBookScanFilter(const QString &folder,int page,int mode) const;
    Q_INVOKABLE QVariantList bookSuggestedCorners(const QString &folder, int page);
    Q_INVOKABLE bool recognizeBookPageAgain(const QString &folder, int page, const QVariantList &corners, int segmentation = 0, int rotation = -1, bool resetCorners = false, int enhancement = -1, int bow = 999, const QString &pageLanguage = QString());
    Q_INVOKABLE bool restoreBookRevision(const QString &folder, int page);
    Q_INVOKABLE bool redoBookRevision(const QString &folder, int page);
    Q_INVOKABLE QStringList bookSuggestions(const QString &folder, int page, const QString &word);
    Q_INVOKABLE bool addBookDictionaryWord(const QString &folder, const QString &word);
    Q_INVOKABLE bool startBookReplacementPreview(const QString &folder, const QString &needle, const QString &replacement, const QVariantMap &options);
    Q_INVOKABLE bool startBookReplaceAll(const QString &folder, const QString &needle, const QString &replacement, const QVariantMap &options = QVariantMap());
    Q_INVOKABLE void cancelBookOcr();
    Q_INVOKABLE QString createLocalBookFolder();
    Q_INVOKABLE QVariantList localBookProjects() const;
    Q_INVOKABLE QVariantMap bookInfo(const QString &folder) const;
    Q_INVOKABLE QVariantMap bookPage(const QString &folder, int page) const;
    QVariantMap recognizeBookRegion(const QString &folder, int page, const QVariantList &rect);
    Q_INVOKABLE bool startBookRegionOcr(const QString &folder, int page, const QVariantList &rect);
    Q_INVOKABLE bool startBookSearch(const QString &folder, const QString &needle, bool caseSensitive, bool wholeWord = false);
    Q_INVOKABLE bool startBookAudit(const QString &folder);
    Q_INVOKABLE bool startBookBackup(const QString &folder,const QString &destinationParent);
    Q_INVOKABLE bool startVerifyBookBackup(const QString &folder);
    Q_INVOKABLE bool startBookReviewQueue(const QString &folder);
    Q_INVOKABLE bool startBookMarginCandidates(const QString &folder,int first,int last);
    Q_INVOKABLE bool startBookPageOverview(const QString &folder,int first,int last,const QString &filter,bool priorityFirst);
    Q_INVOKABLE QVariantMap bookPageMemo(const QString &folder,int page) const;
    Q_INVOKABLE bool saveBookPageMemo(const QString &folder,int page,const QVariantMap &memo);
    Q_INVOKABLE bool addBookFigure(const QString &folder, int page, const QVariantList &rect);
    Q_INVOKABLE bool removeLastBookFigure(const QString &folder, int page);
    Q_INVOKABLE QVariantList bookSuggestedFigures(const QString &folder, int page);
    Q_INVOKABLE bool saveBookFigures(const QString &folder, int page, const QVariantList &figures);
    Q_INVOKABLE bool markBookReviewed(const QString &folder, int page, bool reviewed);
    Q_INVOKABLE bool saveBookPage(const QString &folder, int page, const QString &text);
    Q_INVOKABLE bool saveBookLayout(const QString &folder, int page, const QVariantList &regions);
    Q_INVOKABLE QVariantList remapBookInline(const QString &before,const QString &after,const QVariantList &runs) const;
    Q_INVOKABLE QVariantList proposeBookColumns(const QVariantList &regions, bool rightFirst) const;
    Q_INVOKABLE QVariantList bookExportOrder(const QString &folder) const;
    Q_INVOKABLE bool saveBookExportOrder(const QString &folder, const QVariantList &order);
    Q_INVOKABLE bool saveBookMetadata(const QString &folder, const QVariantMap &metadata);
    Q_INVOKABLE bool startBookExport(const QString &folder, const QString &output, const QString &format, const QVariantMap &options);
    Q_INVOKABLE bool startBookExportReadiness(const QString &folder,int first,int last);
    bool exportBook(const QString &folder, const QString &output, const QString &format, const QVariantMap &options = {});
    Q_INVOKABLE bool startBatchOptimize(const QStringList &inputs, const QString &outputDirectory);

signals:
    void busyChanged();
    void bookProgress(int completed, int total);
    void bookTiming(int completed, int total, qint64 elapsedMs, qint64 remainingMs);
    void bookImagesReady(QVariantList images);
    void bookReviewReady(QVariantList pages);
    void bookMarginCandidatesReady(QVariantMap result);
    void bookPageOverviewReady(QVariantMap result);
    void bookAuditReady(QVariantMap results);
    void bookBackupReady(QVariantMap results);
    void bookBackupProgress(int completed,int total);
    void bookExportReadinessReady(QVariantMap results);
    void bookSearchReady(QVariantMap results);
    void bookReplacementPreviewReady(QVariantMap results);
    void bookRegionReady(QString folder, int page, QString text);
    void bookReady(QString folder, int total);
    void compareReady(QVariantList results);
    void reportReady(QString report);
    void providersChanged();
    void operationFinished(QString key, QVariantList args);
    void operationFailed(QString key, QVariantList args);

private:
    bool runProcess(const QString &program, const QStringList &arguments, int timeoutMs,
                    QByteArray *standardOutput = nullptr, QByteArray *standardError = nullptr, int *exitCode = nullptr,
                    bool cancellable = false) const;
    bool writeImagesPdf(const QStringList &images, const QString &output, int spreadOrder, bool preserveOrder, bool cancellable);
    bool appendBookPdfInternal(const QString &folder, const QString &input, QTemporaryDir *photoStage);
    bool loadPdf(QPdfDocument &document, const QString &path, const QString &password, QString *errorKey) const;
    bool rewritePdfVerified(const QString &input,const QString &output,const QStringList &arguments,
                            const QString &password = {},bool repair = false);
    bool writeFlattened(QPdfDocument &document, const QString &output, int dpi) const;
    bool mergePdfs(const QStringList &files, const QString &output, const QString &temporaryDirectory,bool cancellable = false) const;
    QSize renderSize(QPdfDocument &document, int page, int dpi) const;
    void fail(const QString &key, const QVariantList &args = {});
    void done(const QString &key, const QVariantList &args = {});

    QString m_qpdf;
    QString m_tesseract;
    QString m_soffice;
    std::atomic_bool m_busy{false};
    std::atomic_bool m_cancelBook{false};
    QString m_currentOperation;
    // Owned on the service/UI thread. Workers capture their own shared lifetime.
    std::shared_ptr<QTemporaryDir> m_archiveReview;
    QStringList m_archiveReviewImages;
    QHash<QString, QString> m_archiveReviewNames;
    bool beginAsync(const QString &operation, std::function<void()> task);
    void finishAsync();
    bool batchOptimize(const QStringList &inputs, const QString &outputDirectory);
    bool bookFromImages(const QStringList &images, const QString &folder, bool clean, int spreadOrder, const QString &languages, int dpi, bool autoCrop = false,
                        const QHash<QString, QString> &entryNames = {}, bool autoOrientation = false, const QVariantMap &scanProfile = {});
};
