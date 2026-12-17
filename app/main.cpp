#include <QByteArray>
#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QDebug>
#include <QGuiApplication>
#ifndef Q_OS_ANDROID
#include <QApplication>
#endif
#include <QIcon>
#include <QImageReader>
#include <QImage>
#include <QTemporaryDir>
#include <QPdfDocument>
#include <QPdfWriter>
#include <QPdfSelection>
#include <QRegularExpression>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QTimer>
#include <QSettings>
#include <QStandardPaths>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QtGlobal>
#include <cstdlib>
#include <QtMath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "../core/AppLogger.h"
#include "../core/AppSettings.h"
#include "../core/DocumentManager.h"
#include "../core/LanguageManager.h"
#include "../core/MemoryPolicy.h"
#include "../core/PdfToolsService.h"
#include "../core/BookProject.h"
#include "../core/BookLayout.h"
#include "../core/BookArchive.h"
#include "../core/PdfPagePlan.h"
#include <QJsonArray>
#include <QVector>
#include <QFont>
#include <QDateTime>
#include <QPainter>
#include "../core/PdfDocument.h"
#include "../core/PrintService.h"
#include "../core/SessionImageProvider.h"
#include "../core/WebPdfImporter.h"
#include "../core/UpdateManager.h"

namespace {
bool runOcrSmoke(PdfToolsService &tools, const QString &input, const QString &output)
{
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("OCR smoke: checking providers"));
    const QStringList languages = tools.ocrLanguages();
    if (!languages.contains(QStringLiteral("eng")) || !languages.contains(QStringLiteral("ara"))) {
        AppLogger::write(QStringLiteral("ERROR"), QStringLiteral("OCR language data unavailable"));
        return false;
    }

    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("OCR smoke: processing fixture"));
    if (!tools.ocrToSearchablePdf(input, output, QStringLiteral("eng+ara"), 150)) {
        AppLogger::write(QStringLiteral("ERROR"), QStringLiteral("Bilingual OCR PDF generation failed"));
        return false;
    }
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("OCR smoke: verifying searchable pages"));
    QPdfDocument result;
    if (result.load(output) != QPdfDocument::Error::None || result.pageCount() != 2)
        return false;
    const QRegularExpression arabic(QStringLiteral("[\\x{0621}-\\x{064A}]{3,}"));
    for (int page = 0; page < result.pageCount(); ++page) {
        const QString text = result.getAllText(page).text();
        if (!text.contains(QStringLiteral("Invoice"), Qt::CaseInsensitive) || !arabic.match(text).hasMatch()) {
            AppLogger::write(QStringLiteral("ERROR"), QStringLiteral("OCR smoke page %1 missing bilingual text").arg(page + 1));
            return false;
        }
    }
    result.close();
    QTemporaryDir hybridStage;
    if (!hybridStage.isValid()) return false;
    const QString mixed=hybridStage.filePath(QStringLiteral("mixed.pdf"));
    const QString hybrid=hybridStage.filePath(QStringLiteral("hybrid.pdf"));
    {
        QImage scan(1000,400,QImage::Format_RGB32);
        scan.fill(Qt::white);
        QPainter ink(&scan);
        QFont font(QStringLiteral("Arial"));
        font.setPixelSize(72);
        ink.setFont(font);
        ink.setPen(Qt::black);
        ink.drawText(scan.rect(),Qt::AlignCenter,QStringLiteral("Invoice 123"));
        ink.end();
        QPdfWriter writer(mixed);
        writer.setResolution(72);
        QPainter painter(&writer);
        if (!painter.isActive()) return false;
        painter.drawText(QPoint(80,100),QStringLiteral("Original selectable page"));
        if (!writer.newPage()) return false;
        painter.drawImage(QRect(20,100,writer.width()-40,(writer.width()-40)*2/5),scan);
        if (!painter.end()) return false;
    }
    if (!tools.ocrToSearchablePdf(mixed,hybrid,QStringLiteral("eng"),150,QString(),true)) return false;
    QPdfDocument mixedResult;
    if (mixedResult.load(hybrid)!=QPdfDocument::Error::None || mixedResult.pageCount()!=2 ||
        !mixedResult.getAllText(0).text().contains(QStringLiteral("Original selectable page")) ||
        !mixedResult.getAllText(1).text().contains(QStringLiteral("Invoice"),Qt::CaseInsensitive)) return false;
    return true;
}

// Normalize only Unicode representation, case and whitespace; retain
// letters, digits and punctuation so OCR substitutions count as errors.
QString normalizedOcrText(const QString &text)
{
    return text.normalized(QString::NormalizationForm_KC).toCaseFolded().simplified();
}

template<class Sequence>
int editDistance(const Sequence &a, const Sequence &b)
{
    QVector<int> previous(b.size() + 1), current(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j) previous[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        current[0] = i;
        for (int j = 1; j <= b.size(); ++j)
            current[j] = qMin(qMin(previous[j] + 1, current[j - 1] + 1),
                previous[j - 1] + int(a.at(i - 1) != b.at(j - 1)));
        previous.swap(current);
    }
    return previous.last();
}
bool runBookBenchmark(PdfToolsService &tools, int pages, const QString &root)
{
    if (pages < 2 || pages > 1000 || !QFileInfo(root).isDir() ||
        !QDir(root).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
        return false;
    const QString project = QDir(root).filePath(QStringLiteral("project"));
    if (!QDir().mkpath(project)) return false;
    const QString english = QStringLiteral("Invoice 123");
    const QString arabic = QStringLiteral("مرحبا بالعالم");
    const QString reference = normalizedOcrText(english + QLatin1Char('\n') + arabic);
    const QStringList referenceWords = reference.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QString photo = QDir(root).filePath(QStringLiteral("synthetic.png"));
    QImage image(1000, 600, QImage::Format_RGB32);
    if (image.isNull()) return false;
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.setPen(Qt::black);
        QFont font(QStringLiteral("Arial"));
        font.setPixelSize(72);
        painter.setFont(font);
        painter.drawText(QRect(80, 100, 840, 125), Qt::AlignHCenter | Qt::AlignVCenter, english);
        painter.drawText(QRect(80, 300, 840, 125), Qt::AlignHCenter | Qt::AlignVCenter, arabic);
    }
    if (!image.save(photo, "PNG")) return false;
    image = QImage();
    QStringList inputs;
    for (int i = 0; i < pages; ++i) inputs.append(photo);
    const QString source = QDir(project).filePath(QStringLiteral("source.pdf"));
    QElapsedTimer timer;
    timer.start();
    if (!tools.imagesToPdf(inputs, source, 0, true)) return false;
    const qint64 importMs = timer.elapsed();
    const int pauseAfter = qMin(10, pages / 2);
    const auto connection = QObject::connect(&tools, &PdfToolsService::bookProgress, &tools,
        [&](int completed, int) {
            if (completed == pauseAfter) tools.cancelBookOcr();
        });
    timer.restart();
    int timedCompleted = -1;
    qint64 timedRemaining = -2;
    bool timingValid = true;
    const auto timing = QObject::connect(&tools, &PdfToolsService::bookTiming, &tools,
        [&](int completed, int total, qint64 elapsedMs, qint64 remainingMs) {
            if (total != pages || completed < 0 || completed > total ||
                elapsedMs < 0 || remainingMs < -1) timingValid = false;
            timedCompleted = completed;
            timedRemaining = remainingMs;
        });
    const bool partial = tools.recognizeBook(source, project, QStringLiteral("eng+ara"), 150);
    QObject::disconnect(connection);
    if (!partial || !timingValid || timedCompleted != pauseAfter || timedRemaining < 0) return false;
    for (int i = 0; i < pages; ++i)
        if (BookProject::page(project, i).isEmpty() != (i >= pauseAfter)) return false;
    const QString marker = QStringLiteral("MaenPDF checkpoint");
    if (!tools.saveBookPage(project, 0, marker)) return false;
    if (!tools.recognizeBook(source, project, QStringLiteral("eng+ara"), 150)) return false;
    QObject::disconnect(timing);
    if (!timingValid || timedCompleted != pages || timedRemaining != 0) return false;
    const qint64 ocrMs = timer.elapsed();
    if (BookProject::page(project, 0).value(QStringLiteral("text")).toString() != marker) return false;
    qint64 characterErrors = 0, wordErrors = 0;
    int bilingualPages = 0, completed = 0;
    const QRegularExpression arabicPattern(QStringLiteral("[\\x{0621}-\\x{064A}]{3,}"));
    for (int i = 0; i < pages; ++i) {
        const QVariantMap page = BookProject::page(project, i);
        if (page.isEmpty()) return false;
        const QString text = normalizedOcrText(page.value(QStringLiteral("originalText")).toString());
        if (text.isEmpty() || text.size() > 4096) return false;
        ++completed;
        if (text.contains(QStringLiteral("invoice")) && arabicPattern.match(text).hasMatch()) ++bilingualPages;
        characterErrors += editDistance(reference, text);
        wordErrors += editDistance(referenceWords, text.split(QLatin1Char(' '), Qt::SkipEmptyParts));
    }
    const double cer = double(characterErrors) / (double(reference.size()) * pages);
    const double wer = double(wordErrors) / (double(referenceWords.size()) * pages);
    timer.restart();
    const QString output = QDir(root).filePath(QStringLiteral("editable.docx"));
    if (!tools.exportBook(project, output, QStringLiteral("docx"))) return false;
    const qint64 exportMs = timer.elapsed();
    const bool passed = completed == pages && bilingualPages == pages && cer <= 0.30 && wer <= 0.50;
    const QJsonObject report{
        {QStringLiteral("fixture"), QStringLiteral("repeated synthetic bilingual photograph")},
        {QStringLiteral("requestedPages"), pages},
        {QStringLiteral("recognizedPages"), completed},
        {QStringLiteral("bilingualPages"), bilingualPages},
        {QStringLiteral("checkpointPages"), pauseAfter},
        {QStringLiteral("checkpointEditPreserved"), true},
        {QStringLiteral("characterErrorRate"), cer},
        {QStringLiteral("wordErrorRate"), wer},
        {QStringLiteral("importMs"), double(importMs)},
        {QStringLiteral("ocrMs"), double(ocrMs)},
        {QStringLiteral("exportMs"), double(exportMs)},
        {QStringLiteral("passed"), passed},
        {QStringLiteral("completedAtUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}
    };
    if (!BookProject::writeObject(QDir(root).filePath(QStringLiteral("benchmark.json")), report)) return false;
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_BENCHMARK pages=%1 CER=%2 WER=%3 OCR_ms=%4")
        .arg(pages).arg(cer, 0, 'f', 4).arg(wer, 0, 'f', 4).arg(ocrMs));
    return passed;
}

bool runBatchImagesSmoke(PdfToolsService &tools)
{
    struct Trace {
        QString stage = QStringLiteral("temporary directory");
        bool passed = false;
        ~Trace() {
            if (!passed) AppLogger::write(QStringLiteral("ERROR"),
                QStringLiteral("BATCH_IMAGES_SMOKE_STAGE=%1").arg(stage));
        }
    } trace;
    QTemporaryDir dir;
    if (!dir.isValid()) return false;
    trace.stage = QStringLiteral("page plan validation");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    const QList<int> expectedOrder{3,2,1,5};
    if (PdfPagePlan::parse(QStringLiteral("3-1,5"),5)!=expectedOrder ||
        PdfPagePlan::parse(QStringLiteral("٣-١،٥"),5)!=expectedOrder ||
        PdfPagePlan::providerRange(expectedOrder)!=QStringLiteral("3,2,1,5") ||
        !PdfPagePlan::parse(QStringLiteral("1,1"),5).isEmpty() ||
        !PdfPagePlan::parse(QStringLiteral("1-3,2"),5).isEmpty() ||
        !PdfPagePlan::parse(QStringLiteral("0"),5).isEmpty() ||
        !PdfPagePlan::parse(QStringLiteral("6"),5).isEmpty() ||
        !PdfPagePlan::parse(QStringLiteral("1,"),5).isEmpty() ||
        !PdfPagePlan::parse(QStringLiteral("--check"),5).isEmpty() ||
        !PdfPagePlan::parse(QStringLiteral("1-2001"),2001).isEmpty() ||
        !PdfPagePlan::providerRange(QList<int>{1,1}).isEmpty()) return false;
    trace.stage = QStringLiteral("bounded archive copy");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    {
        // Exercise staging without platform-specific content providers.
        QByteArray bytes("bounded test");
        QBuffer stream(&bytes);
        const QString copy=dir.filePath(QStringLiteral("staged.bin"));
        const QString rejected=dir.filePath(QStringLiteral("rejected.bin"));
        if (!stream.open(QIODevice::ReadOnly) ||
            !BookArchive::copyBounded(stream,copy,bytes.size()) ||
            !stream.seek(0) || BookArchive::copyBounded(stream,copy,bytes.size()) ||
            !stream.seek(0) || BookArchive::copyBounded(stream,rejected,bytes.size()-1) ||
            QFileInfo::exists(rejected) ||
            !stream.seek(0) || BookArchive::copyBounded(stream,rejected,bytes.size(),[]{return true;}) ||
            QFileInfo::exists(rejected)) return false;
        QFile copied(copy);
        if (!copied.open(QIODevice::ReadOnly) || copied.readAll()!=bytes) return false;
        copied.close();
        if (!QFile::remove(copy)) return false;
        QByteArray received;
        QBuffer target(&received);
        if (!stream.seek(0) || !target.open(QIODevice::ReadWrite) ||
            !BookArchive::copyExact(stream,target,bytes.size()) ||
            !stream.seek(0) || !target.seek(0) || !BookArchive::sameStream(stream,target,bytes.size())) return false;
        received[0]='X';
        if (!stream.seek(0) || !target.seek(0) || BookArchive::sameStream(stream,target,bytes.size())) return false;
        if (!stream.seek(0) || !target.seek(0) || BookArchive::copyExact(stream,target,bytes.size()+1)) return false;
    }
    trace.stage = QStringLiteral("generate 1000 raster fixtures");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    QStringList images;
    // Reverse input order intentionally; numeric sorting must restore page 1..1000.
    for (int i = 1000; i >= 1; --i) {
        const QString path = dir.filePath(QStringLiteral("page-%1.png").arg(i));
        QImage image(100 + i * 2, 200, QImage::Format_RGB32);
        image.fill(Qt::white);
        if (!image.save(path, "PNG")) return false;
        images << path;
    }
    trace.stage = QStringLiteral("200/500/1000-page image PDF generation");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    for (int count : {200, 500, 1000}) {
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_GENERATE_PAGES=%1").arg(count));
        const QString path = dir.filePath(QStringLiteral("book-%1.pdf").arg(count));
        if (!tools.imagesToPdf(images.mid(images.size() - count), path)) return false;
        QPdfDocument pdf;
        if (pdf.load(path) != QPdfDocument::Error::None || pdf.pageCount() != count) return false;
        for (int i = 0; i < count; ++i) {
            if (i % 100 == 0) AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_VERIFY_PAGE=%1/%2").arg(i).arg(count));
            if (qAbs(pdf.pagePointSize(i).width() - (51 + i)) > 1.0) return false;
        }
        pdf.close();
    }
    trace.stage = QStringLiteral("PDF provider operations and page selection");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    // Provider-independent real PDF text extraction and image-only manual transcription.
    const QString digitalSource=dir.filePath(QStringLiteral("embedded-input.pdf"));
    {
        QPdfWriter writer(digitalSource);
        writer.setResolution(72);
        QPainter painter(&writer);
        if (!painter.isActive()) return false;
        painter.drawText(QPoint(80,100),QStringLiteral("Embedded native text 123"));
        painter.end();
    }
    if (tools.providers().value(QStringLiteral("qpdf")).toBool()) {
        const QString selectionSource=dir.filePath(QStringLiteral("selection-input.pdf"));
        const QString selectionOutput=dir.filePath(QStringLiteral("selection-output.pdf"));
        {
            QPdfWriter writer(selectionSource);
            writer.setResolution(72);
            QPainter painter(&writer);
            if (!painter.isActive()) return false;
            for (int page=1;page<=3;++page) {
                if (page>1 && !writer.newPage()) return false;
                painter.drawText(QPoint(80,100),QStringLiteral("Selection text page %1").arg(page));
            }
            painter.end();
        }
        const QString sourceHash=BookProject::sourceDigest(selectionSource);
        if (sourceHash.isEmpty() ||
            tools.selectPdfPages(selectionSource,selectionSource,QStringLiteral("1")) ||
            !tools.selectPdfPages(selectionSource,selectionOutput,QStringLiteral("3,1"))) return false;
        {
            QPdfDocument selected;
            if (selected.load(selectionOutput)!=QPdfDocument::Error::None ||
                selected.pageCount()!=2 ||
                !selected.getAllText(0).text().contains(QStringLiteral("Selection text page 3")) ||
                !selected.getAllText(1).text().contains(QStringLiteral("Selection text page 1"))) return false;
        }
        const QString outputHash=BookProject::sourceDigest(selectionOutput);
        if (outputHash.isEmpty() ||
            tools.selectPdfPages(selectionSource,selectionOutput,QStringLiteral("2,2")) ||
            tools.selectPdfPages(selectionSource,selectionOutput,QStringLiteral("4")) ||
            BookProject::sourceDigest(selectionOutput)!=outputHash ||
            BookProject::sourceDigest(selectionSource)!=sourceHash) return false;
        const QString rewritten=dir.filePath(QStringLiteral("verified-rewrite.pdf"));
        const QString broken=dir.filePath(QStringLiteral("broken-rewrite.pdf"));
        {
            QFile invalid(broken);
            if (!invalid.open(QIODevice::WriteOnly) || invalid.write("not a pdf")!=9) return false;
        }
        if (tools.optimizePdf(selectionSource,selectionSource) ||
            !tools.optimizePdf(selectionSource,rewritten) ||
            !tools.linearizePdf(selectionSource,rewritten) ||
            !tools.repairPdf(selectionSource,rewritten)) return false;
        const QString hybrid=dir.filePath(QStringLiteral("hybrid-native.pdf"));
        if (!tools.ocrToSearchablePdf(selectionSource,hybrid,QStringLiteral("eng"),150,QString(),true)) return false;
        {
            QPdfDocument retained;
            if (retained.load(hybrid)!=QPdfDocument::Error::None || retained.pageCount()!=3) return false;
            for (int page=0;page<3;++page)
                if (!retained.getAllText(page).text().contains(QStringLiteral("Selection text page %1").arg(page+1))) return false;
        }
        const QString hybridHash=BookProject::sourceDigest(hybrid);
        if (hybridHash.isEmpty() || tools.ocrToSearchablePdf(selectionSource,selectionSource,QStringLiteral("eng"),150,QString(),true) ||
            BookProject::sourceDigest(selectionSource)!=sourceHash) return false;
        const auto cancelConnection=QObject::connect(&tools,&PdfToolsService::bookProgress,&tools,
            [&](int completed,int){if (completed==1) tools.cancelBookOcr();});
        const bool cancelledResult=tools.ocrToSearchablePdf(selectionSource,hybrid,QStringLiteral("eng"),150,QString(),true);
        QObject::disconnect(cancelConnection);
        if (cancelledResult || BookProject::sourceDigest(hybrid)!=hybridHash) return false;
        const QString rewriteHash=BookProject::sourceDigest(rewritten);
        if (rewriteHash.isEmpty() || tools.optimizePdf(broken,rewritten) ||
            tools.linearizePdf(broken,rewritten) || tools.repairPdf(broken,rewritten) ||
            BookProject::sourceDigest(rewritten)!=rewriteHash ||
            BookProject::sourceDigest(selectionSource)!=sourceHash) return false;
        {
            QPdfDocument checked;
            if (checked.load(rewritten)!=QPdfDocument::Error::None || checked.pageCount()!=3 ||
                !checked.getAllText(2).text().contains(QStringLiteral("Selection text page 3"))) return false;
        }
        QTemporaryDir splitStage;
        if (!splitStage.isValid() || !tools.splitPdf(selectionSource,splitStage.path(),2)) return false;
        QDir splitDir(splitStage.path());
        const QStringList parts=splitDir.entryList({QStringLiteral("*.pdf")},QDir::Files,QDir::Name);
        if (parts.size()!=2) return false;
        QStringList partHashes;
        int splitPages=0;
        for (const QString &name:parts) {
            const QString path=splitDir.filePath(name);
            QPdfDocument part;
            if (part.load(path)!=QPdfDocument::Error::None || part.pageCount()<1 || part.pageCount()>2) return false;
            for (int page=0;page<part.pageCount();++page)
                if (!part.getAllText(page).text().contains(QStringLiteral("Selection text page %1").arg(++splitPages))) return false;
            partHashes.append(BookProject::sourceDigest(path));
        }
        if (splitPages!=3 || tools.splitPdf(selectionSource,splitStage.path(),2) ||
            tools.splitPdf(selectionSource,splitStage.path(),0)) return false;
        for (int n=0;n<parts.size();++n)
            if (partHashes.at(n).isEmpty() || BookProject::sourceDigest(splitDir.filePath(parts.at(n)))!=partHashes.at(n)) return false;
        const QString flattened=dir.filePath(QStringLiteral("verified-flatten.pdf"));
        if (tools.safeFlattenPdf(selectionSource,selectionSource) ||
            !tools.safeFlattenPdf(selectionSource,flattened,96)) return false;
        const QString flattenHash=BookProject::sourceDigest(flattened);
        if (flattenHash.isEmpty() || tools.safeFlattenPdf(broken,flattened,96) ||
            BookProject::sourceDigest(flattened)!=flattenHash ||
            BookProject::sourceDigest(selectionSource)!=sourceHash) return false;
        {
            QPdfDocument checked;
            if (checked.load(flattened)!=QPdfDocument::Error::None || checked.pageCount()!=3 ||
                !checked.getAllText(0).text().trimmed().isEmpty()) return false;
        }
    }
    trace.stage = QStringLiteral("embedded text and manual transcription");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    QTemporaryDir embeddedProject,manualProject;
    const QString manualSource=dir.filePath(QStringLiteral("manual-input.pdf"));
    if (!embeddedProject.isValid() || !manualProject.isValid() ||
        !tools.imagesToPdf({images.last()},manualSource) ||
        !tools.recognizeBook(digitalSource,embeddedProject.path(),QStringLiteral("embedded"),100) ||
        !tools.recognizeBook(manualSource,manualProject.path(),QStringLiteral("embedded"),100)) return false;
    const QVariantMap embeddedPage=BookProject::page(embeddedProject.path(),0);
    const QVariantMap manualPage=BookProject::page(manualProject.path(),0);
    const QString previewPath=BookProject::pagePath(manualProject.path(),0,QStringLiteral("png"));
    const QString recordPath=BookProject::pagePath(manualProject.path(),0,QStringLiteral("json"));
    const QString previewDigest=BookProject::sourceDigest(previewPath);
    const QString recordDigest=BookProject::sourceDigest(recordPath);
    const QStringList originalEntries=QDir(manualProject.path()).entryList(QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    const QVariantMap compared=tools.previewBookScanFilter(manualProject.path(),0,9);
    if (previewDigest.isEmpty() || recordDigest.isEmpty() || compared.isEmpty() ||
        compared.value(QStringLiteral("before")).toString().isEmpty() ||
        compared.value(QStringLiteral("after")).toString().isEmpty() ||
        !tools.previewBookScanFilter(manualProject.path(),1,9).isEmpty() ||
        !tools.previewBookScanFilter(manualProject.path(),0,-1).isEmpty() ||
        BookProject::sourceDigest(previewPath)!=previewDigest ||
        BookProject::sourceDigest(recordPath)!=recordDigest ||
        QDir(manualProject.path()).entryList(QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot)!=originalEntries) return false;
    if (!embeddedPage.value(QStringLiteral("text")).toString().contains(QStringLiteral("Embedded native text 123")) ||
        embeddedPage.value(QStringLiteral("textSource")).toString()!=QStringLiteral("embedded") ||
        embeddedPage.contains(QStringLiteral("meanConfidence")) ||
        BookProject::reviewQueue(embeddedProject.path()).isEmpty() || manualPage.isEmpty() ||
        !manualPage.value(QStringLiteral("text")).toString().isEmpty() ||
        !tools.saveBookPage(manualProject.path(),0,QStringLiteral("Manual transcription")) ||
        !tools.recognizeBook(manualSource,manualProject.path(),QStringLiteral("embedded"),100,false,0,{},0,90) ||
        BookProject::page(manualProject.path(),0).value(QStringLiteral("text")).toString()!=QStringLiteral("Manual transcription")) return false;
    const QString manualExport=dir.filePath(QStringLiteral("manual-output.txt"));
    if (!tools.exportBook(manualProject.path(),manualExport,QStringLiteral("txt"))) return false;
    QFile manualText(manualExport);
    if (!manualText.open(QIODevice::ReadOnly) || !manualText.readAll().contains("Manual transcription")) return false;
    manualText.close();
    if (tools.providers().value(QStringLiteral("qpdf")).toBool()) {
        const QJsonObject original=BookProject::readObject(BookProject::pagePath(manualProject.path(),0,QStringLiteral("json")));
        if (!tools.appendBookPdf(manualProject.path(),digitalSource) ||
            BookProject::readObject(BookProject::pagePath(manualProject.path(),0,QStringLiteral("json")))!=original ||
            !BookProject::page(manualProject.path(),1).value(QStringLiteral("text")).toString().contains(QStringLiteral("Embedded native text 123"))) return false;
    }
    trace.stage = QStringLiteral("layout text inventory validation");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    if (!BookLayout::sameTextInventory(QStringLiteral("one two\nthree"),QStringLiteral("three one two")) ||
        BookLayout::sameTextInventory(QStringLiteral("one two two"),QStringLiteral("one one two")) ||
        BookLayout::sameTextInventory(QStringLiteral("one two"),QStringLiteral("one"))) return false;
    const QJsonObject validWord{{QStringLiteral("word"),QStringLiteral("safe")},
        {QStringLiteral("x"),1},{QStringLiteral("y"),1},{QStringLiteral("width"),10},{QStringLiteral("height"),10}};
    QJsonObject malformedWord=validWord;
    malformedWord.insert(QStringLiteral("x"),2147483647);
    QJsonObject fractionalWord=validWord;
    fractionalWord.insert(QStringLiteral("width"),2.5);
    QImage layoutSample(40,40,QImage::Format_RGB32);
    layoutSample.fill(Qt::white);
    if (BookLayout::toText(BookLayout::analyze(QJsonArray{validWord,malformedWord,fractionalWord},layoutSample))!=QStringLiteral("safe")) return false;
    trace.stage = QStringLiteral("retained original photo integrity");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    QTemporaryDir retainedProject;
    QStringList retainedPhotos;
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=before-retain"));
    if (!retainedProject.isValid() ||
        !BookProject::retainPhotos({images.first(), images.last()}, retainedProject.path(), 2, retainedPhotos,
            {{QStringLiteral("languages"), QStringLiteral("eng+ara")}, {QStringLiteral("dpi"), 150}, {QStringLiteral("clean"), false}}) ||
        retainedPhotos.size() != 2 ||
        BookProject::sourceDigest(retainedPhotos.first()) != BookProject::sourceDigest(images.first()) ||
        BookProject::sourceDigest(retainedPhotos.last()) != BookProject::sourceDigest(images.last())) return false;
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=retain-passed"));
    const QString indexPath = QDir(retainedProject.path()).filePath(QStringLiteral("originals/index.json"));
    const QJsonObject originalPhotoIndex=BookProject::readObject(indexPath);
    const QJsonArray photoIndex = originalPhotoIndex.value(QStringLiteral("photos")).toArray();
    if (photoIndex.size() != 2 || photoIndex.at(0).toObject().value(QStringLiteral("pages")).toInt() != 2 ||
        photoIndex.at(1).toObject().value(QStringLiteral("firstPage")).toInt() != 2 ||
        BookProject::retainPhotos({images.last()}, retainedProject.path(), 0, retainedPhotos)) return false;
    QVariantMap recoveredSettings;
    QStringList verifiedPhotos;
    QJsonObject wrongSpread=originalPhotoIndex;
    wrongSpread.insert(QStringLiteral("spreadOrder"),0);
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=before-recovery"));
    if (!BookProject::writeObject(indexPath,wrongSpread) ||
        BookProject::recoverPhotos(retainedProject.path(),verifiedPhotos,recoveredSettings) ||
        !BookProject::writeObject(indexPath,originalPhotoIndex) ||
        !BookProject::recoverPhotos(retainedProject.path(), verifiedPhotos, recoveredSettings) ||
        verifiedPhotos.size() != 2 || recoveredSettings.value(QStringLiteral("spreadOrder")).toInt() != 2 ||
        recoveredSettings.value(QStringLiteral("dpi")).toInt() != 150) return false;
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=recovery-passed"));
    int mappedPages = 0;
    QStringList checkedOriginals;
    if (!BookProject::verifyOriginalPhotos(retainedProject.path(), checkedOriginals, mappedPages) ||
        checkedOriginals != verifiedPhotos ||
        mappedPages != 2 + photoIndex.at(1).toObject().value(QStringLiteral("pages")).toInt()) return false;
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=initial-verify-passed"));
    QFile tampered(verifiedPhotos.last());
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=audit-passed"));
    if (!tampered.open(QIODevice::Append) || tampered.write("x") != 1) return false;
    tampered.close();
    if (BookProject::recoverPhotos(retainedProject.path(), verifiedPhotos, recoveredSettings) ||
        BookProject::verifyOriginalPhotos(retainedProject.path(), checkedOriginals, mappedPages)) return false;
    if (!tampered.open(QIODevice::ReadWrite) || !tampered.resize(tampered.size()-1)) return false;
    tampered.close();
    const QString indexDigest = BookProject::sourceDigest(indexPath);
    if (indexDigest.isEmpty() || !BookProject::writeObject(QDir(retainedProject.path()).filePath(QStringLiteral("book.json")),
        {{QStringLiteral("schema"),1},{QStringLiteral("pageCount"),3},
         {QStringLiteral("retainedPhotos"),true},{QStringLiteral("photoIndexSha256"),indexDigest}})) return false;
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=manifest-created"));
    const QVariantMap intactOriginals = BookProject::auditProject(retainedProject.path());
    if (!intactOriginals.value(QStringLiteral("originalsExpected")).toBool() ||
        !intactOriginals.value(QStringLiteral("originalsValid")).toBool()) return false;
    if (!tampered.open(QIODevice::Append) || tampered.write("x") != 1) return false;
    tampered.close();
    if (BookProject::auditProject(retainedProject.path()).value(QStringLiteral("originalsValid")).toBool()) return false;
    if (!tampered.open(QIODevice::ReadWrite) || !tampered.resize(tampered.size()-1)) return false;
    tampered.close();
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=tamper-audit-passed"));
    QFile damagedPhoto(verifiedPhotos.first());
    if (!damagedPhoto.open(QIODevice::ReadOnly)) return false;
    const QByteArray photoBytes=damagedPhoto.readAll();
    damagedPhoto.close();
    if (photoBytes.size()<=33 || !damagedPhoto.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
        damagedPhoto.write(photoBytes.left(33))!=33) return false;
    damagedPhoto.close();
    QJsonObject brokenIndex=originalPhotoIndex;
    QJsonArray brokenEntries=brokenIndex.value(QStringLiteral("photos")).toArray();
    QJsonObject brokenEntry=brokenEntries.first().toObject();
    brokenEntry.insert(QStringLiteral("bytes"),33);
    brokenEntry.insert(QStringLiteral("sha256"),BookProject::sourceDigest(verifiedPhotos.first()));
    brokenEntries[0]=brokenEntry;
    brokenIndex.insert(QStringLiteral("photos"),brokenEntries);
    if (!BookProject::writeObject(indexPath,brokenIndex) ||
        BookProject::verifyOriginalPhotos(retainedProject.path(),checkedOriginals,mappedPages)) return false;
    if (!damagedPhoto.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
        damagedPhoto.write(photoBytes)!=photoBytes.size()) return false;
    damagedPhoto.close();
    if (!BookProject::writeObject(indexPath,originalPhotoIndex) ||
        !BookProject::verifyOriginalPhotos(retainedProject.path(),checkedOriginals,mappedPages)) return false;
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("PHOTO_INTEGRITY_PROBE=truncated-image-rejected-and-restored"));
    trace.stage = QStringLiteral("corrupt retained photo recovery");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    const QString output = dir.filePath(QStringLiteral("book-200.pdf"));
    const QString manual = dir.filePath(QStringLiteral("manual.pdf"));
    if (!tools.imagesToPdf({images.first(), images.last()}, manual, 0, true)) return false;
    QPdfDocument reordered;
    if (reordered.load(manual) != QPdfDocument::Error::None || reordered.pageCount() != 2 ||
        qAbs(reordered.pagePointSize(0).width() - 1050.0) > 1.0 ||
        qAbs(reordered.pagePointSize(1).width() - 51.0) > 1.0) return false;
    reordered.close();
    trace.stage = QStringLiteral("duplicate and similar image inspection");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    const QString duplicate = dir.filePath(QStringLiteral("page-1002.png"));
    if (!QFile::copy(images.last(), duplicate)) return false;
    const QVariantList inspected = tools.inspectBookImages({images.first(), duplicate, images.last()});
    if (inspected.size() != 3 ||
        inspected.at(0).toMap().value(QStringLiteral("name")).toString() != QStringLiteral("page-1.png") ||
        !inspected.at(0).toMap().value(QStringLiteral("duplicate")).toBool() ||
        inspected.at(1).toMap().value(QStringLiteral("duplicate")).toBool() ||
        !inspected.at(2).toMap().value(QStringLiteral("duplicate")).toBool()) return false;
    const QString similar1 = dir.filePath(QStringLiteral("sample-1.png"));
    const QString similar2 = dir.filePath(QStringLiteral("sample-3.png"));
    QImage pattern(180, 160, QImage::Format_RGB32);
    for (int y = 0; y < pattern.height(); ++y)
        for (int x = 0; x < pattern.width(); ++x)
            pattern.setPixelColor(x, y, ((x / 20 + y / 20) % 2) ? QColor(40,40,40) : QColor(220,220,220));
    if (!pattern.save(similar1, "PNG")) return false;
    for (int y = 0; y < pattern.height(); ++y)
        for (int x = 0; x < pattern.width(); ++x)
            pattern.setPixelColor(x, y, ((x / 20 + y / 20) % 2) ? QColor(45,45,45) : QColor(215,215,215));
    if (!pattern.save(similar2, "PNG")) return false;
    const QVariantList candidatePhotos = tools.inspectBookImages({similar2, similar1});
    if (candidatePhotos.size() != 2 ||
        !candidatePhotos.at(0).toMap().value(QStringLiteral("similar")).toBool() ||
        !candidatePhotos.at(1).toMap().value(QStringLiteral("similar")).toBool() ||
        candidatePhotos.at(1).toMap().value(QStringLiteral("duplicate")).toBool() ||
        candidatePhotos.at(1).toMap().value(QStringLiteral("filenameGap")).toInt() != 1) return false;
    trace.stage = QStringLiteral("Arabic filename numbering and collision detection");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    const QString numberedA=dir.filePath(QStringLiteral("numbered-a.png"));
    const QString numberedB=dir.filePath(QStringLiteral("numbered-b.png"));
    const QString numberedC=dir.filePath(QStringLiteral("numbered-c.png"));
    if (!QFile::copy(similar1,numberedA) || !QFile::copy(similar2,numberedB) ||
        !QFile::copy(similar1,numberedC)) return false;
    const QHash<QString,QString> displayNames{
        {numberedA,QStringLiteral("volume/page-١.png")},
        {numberedB,QStringLiteral("volume/page-٣.png")},
        {numberedC,QStringLiteral("volume/page-3.jpg")}};
    const QVariantList numberedPhotos=tools.inspectBookImages({numberedB,numberedC,numberedA},{},displayNames);
    if (numberedPhotos.size()!=3 ||
        numberedPhotos.first().toMap().value(QStringLiteral("filenameNumber")).toInt()!=1 ||
        numberedPhotos.first().toMap().value(QStringLiteral("width")).toInt()!=180 ||
        numberedPhotos.first().toMap().value(QStringLiteral("height")).toInt()!=160 ||
        !numberedPhotos.at(1).toMap().value(QStringLiteral("numberCollision")).toBool() ||
        !numberedPhotos.at(2).toMap().value(QStringLiteral("numberCollision")).toBool() ||
        numberedPhotos.at(1).toMap().value(QStringLiteral("gapFirst")).toInt()!=2 ||
        numberedPhotos.at(1).toMap().value(QStringLiteral("gapLast")).toInt()!=2 ||
        (numberedPhotos.at(0).toMap().value(QStringLiteral("duplicateGroup")).toInt()!=
            numberedPhotos.at(1).toMap().value(QStringLiteral("duplicateGroup")).toInt() &&
         numberedPhotos.at(0).toMap().value(QStringLiteral("duplicateGroup")).toInt()!=
            numberedPhotos.at(2).toMap().value(QStringLiteral("duplicateGroup")).toInt()) ||
        !tools.inspectBookImages({numberedA,numberedA}).isEmpty()) return false;
    trace.stage = QStringLiteral("corrupt input rejection and output preservation");
    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BATCH_IMAGES_STAGE=%1").arg(trace.stage));
    QFile original(output);
    if (!original.open(QIODevice::ReadOnly)) return false;
    const QByteArray bytes = original.readAll();
    original.close();
    QFile corrupt(dir.filePath(QStringLiteral("page-1001.png")));
    if (!corrupt.open(QIODevice::WriteOnly) || corrupt.write("not an image") != 12)
        return false;
    corrupt.close();
    const QStringList badInputs{images.last(), corrupt.fileName()};
    if (tools.imagesToPdf(badInputs, output)) return false;
    if (!original.open(QIODevice::ReadOnly) || original.readAll() != bytes) return false;
    trace.passed = true;
    return true;
}

void showStartupFailure(const QString &details)
{
    AppLogger::write(QStringLiteral("FATAL"), details);
#ifdef Q_OS_WIN
    const QString message = QStringLiteral(
        "MaenPDF could not start.\n\n"
        "%1\n\n"
        "Diagnostic log:\n%2\n\n"
        "Please send the log file when requesting support.")
        .arg(details, QDir::toNativeSeparators(AppLogger::logFilePath()));
    MessageBoxW(nullptr,
                reinterpret_cast<LPCWSTR>(message.utf16()),
                L"MaenPDF Startup Error",
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
#else
    qCritical().noquote() << details;
#endif
}
}

int main(int argc, char *argv[])
{
#ifdef Q_OS_ANDROID
    QGuiApplication app(argc, argv);
#else
    QApplication app(argc, argv);
#endif

    // Set application identity before settings/logger paths are resolved.
    // so every startup message is written to one deterministic path.
    QGuiApplication::setOrganizationName(QStringLiteral("MaenPDF"));
    QGuiApplication::setOrganizationDomain(QStringLiteral("maenpdf.local"));
    QGuiApplication::setApplicationName(QStringLiteral("MaenPDF"));
    QGuiApplication::setApplicationVersion(QStringLiteral("7.5.8"));
    AppLogger::install();

    // Bound image decoder allocations before any user-controlled image is
    // decoded. The adaptive profile uses a stricter cap on 4–6 GB machines.
    const int imageAllocationLimitMB = MemoryPolicy::performanceProfile() == QStringLiteral("eco") ? 96 : 256;
    QImageReader::setAllocationLimit(imageAllocationLimitMB);
    AppLogger::write(QStringLiteral("INFO"),
                     QStringLiteral("Adaptive profile=%1; detectedRamMB=%2; imageAllocationLimitMB=%3")
                         .arg(MemoryPolicy::performanceProfile())
                         .arg(MemoryPolicy::totalSystemMemoryMB())
                         .arg(imageAllocationLimitMB));

    const QStringList launchArguments = QCoreApplication::arguments();
    if (launchArguments.value(1) == QStringLiteral("--book-benchmark")) {
        if (launchArguments.size() != 4) return EXIT_FAILURE;
        bool valid = false;
        const int pages = launchArguments.at(2).toInt(&valid);
        PdfToolsService tools;
        QObject::connect(&tools, &PdfToolsService::operationFailed, &app,
            [](const QString &key, const QVariantList &) { AppLogger::write(QStringLiteral("ERROR"), key); });
        return valid && runBookBenchmark(tools, pages, launchArguments.at(3)) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (launchArguments.value(1) == QStringLiteral("--book-archive-smoke")) {
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_ARGS count=%1").arg(launchArguments.size()));
        if (launchArguments.size() != 8) return EXIT_FAILURE;
        QTemporaryDir destination;
        if (!destination.isValid()) return EXIT_FAILURE;
        QStringList images;
        QHash<QString, QString> entryNames;
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_VALID"));
        if (!BookArchive::extractImages(launchArguments.at(2), destination.path(), images, {}, &entryNames) || images.size() != 2 ||
            entryNames.value(images.first()) != QStringLiteral("book/page2.png") ||
            entryNames.value(images.last()) != QStringLiteral("book/page10.png"))
            return EXIT_FAILURE;
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_SELECTION"));
        if (!BookArchive::validSelection(images, {images.last(), images.first()}) ||
            !BookArchive::validSelection(images, {images.last()}) ||
            BookArchive::validSelection(images, {}) ||
            BookArchive::validSelection({images.first(), images.first()}, {images.first()}) ||
            BookArchive::validSelection({QString(), images.first()}, {images.first()}) ||
            BookArchive::validSelection(images, {images.first(), images.first()}) ||
            BookArchive::validSelection(images, {destination.filePath(QStringLiteral("outside.png"))})) return EXIT_FAILURE;
        const QImage first(images.at(0)), second(images.at(1));
        if (first.width() != 80 || second.width() != 120) return EXIT_FAILURE;
        for (int i = 3; i < launchArguments.size(); ++i) {
            AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_REJECT fixture=%1").arg(i - 2));
            QTemporaryDir invalid;
            QStringList rejected;
            if (!invalid.isValid() || BookArchive::extractImages(launchArguments.at(i), invalid.path(), rejected) ||
                !rejected.isEmpty() || !QDir(invalid.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty())
                return EXIT_FAILURE;
        }
        const QDir fixtureDir = QFileInfo(launchArguments.at(2)).absoluteDir();
        for (const QString &name : {QStringLiteral("format-mismatch.zip"), QStringLiteral("truncated-image.zip"),
             QStringLiteral("case-collision.zip"), QStringLiteral("unicode-collision.zip"),
             QStringLiteral("trailing-dot.zip"), QStringLiteral("trailing-space.zip"),
             QStringLiteral("control-name.zip"), QStringLiteral("late-invalid.zip")}) {
            QTemporaryDir invalid;
            QStringList rejected{QStringLiteral("stale")};
            QHash<QString, QString> rejectedNames{{QStringLiteral("stale"), QStringLiteral("stale")}};
            const QString fixture = fixtureDir.filePath(name);
            if (!QFileInfo::exists(fixture) || !invalid.isValid() ||
                BookArchive::extractImages(fixture, invalid.path(), rejected, {}, &rejectedNames) ||
                !rejected.isEmpty() || !rejectedNames.isEmpty() ||
                !QDir(invalid.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
                return EXIT_FAILURE;
        }
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_CANCEL"));
        QTemporaryDir cancelled;
        QStringList cancelledImages;
        if (!cancelled.isValid() || BookArchive::extractImages(launchArguments.at(2), cancelled.path(), cancelledImages,
            [&] { return !QDir(cancelled.path()).entryList(QDir::Files | QDir::Hidden).isEmpty(); }) ||
            !cancelledImages.isEmpty() || !QDir(cancelled.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty())
            return EXIT_FAILURE;
        PdfToolsService tools;
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_PROVENANCE"));
        const QVariantList inspected = tools.inspectBookImages(images, {}, entryNames);
        if (inspected.size() != 2 || inspected.at(1).toMap().value(QStringLiteral("filenameGap")).toInt() != 7) return EXIT_FAILURE;
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_RETAIN"));
        QTemporaryDir photoProject;
        QStringList retained;
        if (!photoProject.isValid() || BookProject::retainPhotos(images, photoProject.path(), 0, retained, {}, [] { return true; }, entryNames) ||
            !retained.isEmpty() || !QDir(photoProject.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty()) return EXIT_FAILURE;
        if (!BookProject::retainPhotos(images, photoProject.path(), 0, retained, {}, {}, entryNames)) return EXIT_FAILURE;
        const QJsonArray retainedIndex = BookProject::readObject(photoProject.filePath(QStringLiteral("originals/index.json"))).value(QStringLiteral("photos")).toArray();
        if (retainedIndex.size() != 2 || retainedIndex.first().toObject().value(QStringLiteral("name")).toString() != QStringLiteral("book/page2.png")) return EXIT_FAILURE;
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_SPREAD"));
        const QString path = destination.filePath(QStringLiteral("spread.pdf"));
        if (!tools.imagesToPdf(QStringList{images.at(1)}, path, 2)) return EXIT_FAILURE;
        QPdfDocument pdf;
        if (pdf.load(path) != QPdfDocument::Error::None || pdf.pageCount() != 2) return EXIT_FAILURE;
        const QImage right = pdf.render(0, QSize(60, 40));
        const QImage left = pdf.render(1, QSize(60, 40));
        if (right.isNull() || left.isNull() || qBlue(right.pixel(30, 20)) < 180 ||
            qRed(left.pixel(30, 20)) < 180 || qRed(right.pixel(30, 20)) > 80 || qBlue(left.pixel(30, 20)) > 80)
            return EXIT_FAILURE;
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_ARCHIVE_SMOKE_PASS"));
        return EXIT_SUCCESS;
    }
    if (launchArguments.value(1) == QStringLiteral("--book-smoke")) {
        if (launchArguments.size() != 4) return EXIT_FAILURE;
        PdfToolsService tools;
        QObject::connect(&tools, &PdfToolsService::operationFailed, &app,
                         [](const QString &key, const QVariantList &args) {
                             QString detail = key;
                             if ((key == QStringLiteral("book.error.append_merge") ||
                                  key == QStringLiteral("book.error.append_check")) && !args.isEmpty())
                                 detail += QStringLiteral(" exit=") + QString::number(args.first().toInt());
                             AppLogger::write(QStringLiteral("ERROR"), detail);
                         });
        auto checkpoint = [](const QString &name) { AppLogger::write(QStringLiteral("INFO"), name); };
        checkpoint(QStringLiteral("BOOK_SMOKE_SPREAD_GUTTER"));
        QImage spread(600, 400, QImage::Format_RGB32);
        spread.fill(Qt::white);
        { QPainter p(&spread); p.fillRect(354, 0, 12, 400, Qt::black); }
        if (BookProject::spreadSplitColumn(spread, 0) != 0 || BookProject::spreadSplitColumn(spread, 1) != 300 ||
            qAbs(BookProject::spreadSplitColumn(spread, 3) - 360) > 4 ||
            qAbs(BookProject::spreadSplitColumn(spread, 4) - 360) > 4) return EXIT_FAILURE;
        { QPainter p(&spread); p.fillRect(234, 0, 12, 400, Qt::black); }
        if (BookProject::spreadSplitColumn(spread, 3) != 300) return EXIT_FAILURE;
        spread.fill(Qt::white);
        if (BookProject::spreadSplitColumn(spread, 4) != 300) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_CLEAN_SCAN"));
        QImage gradient(240, 240, QImage::Format_Grayscale8);
        for (int y = 0; y < gradient.height(); ++y) {
            uchar *row = gradient.scanLine(y);
            for (int x = 0; x < gradient.width(); ++x)
                row[x] = uchar(x < 120 ? 150 : 230);
            if (y >= 110 && y <= 114) for (int x = 20; x < 220; ++x) row[x] = 30;
        }
        const QImage cleaned = BookProject::cleanScan(gradient);
        if (cleaned.isNull() || qGray(cleaned.pixel(30, 30)) < 220 ||
            qGray(cleaned.pixel(30, 112)) > 100 || qGray(gradient.pixel(30, 30)) != 150) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_GEOMETRY"));
        QImage geometry(200, 200, QImage::Format_RGB32);
        geometry.fill(Qt::black);
        {
            QPainter painter(&geometry);
            painter.fillRect(QRect(35, 35, 130, 130), Qt::white);
        }
        const QVariantList quad{0.20, 0.20, 0.80, 0.25, 0.75, 0.80, 0.25, 0.75};
        const QImage rectified = BookProject::rectifyScan(geometry, quad);
        if (rectified.isNull() || rectified.width() < 100 || rectified.height() < 100 ||
            qGray(rectified.pixel(rectified.width() / 2, rectified.height() / 2)) < 240 ||
            qGray(geometry.pixel(0, 0)) != 0 ||
            !BookProject::rectifyScan(geometry, {0.2, 0.2, 0.8, 0.8, 0.8, 0.2, 0.2, 0.8}).isNull()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_BOW"));
        QImage bent(201, 201, QImage::Format_RGB32);
        bent.fill(Qt::white);
        // Source line bows downward by 12 pixels at the center.
        for (int x = 0; x < bent.width(); ++x) {
            const double t = (x - 100) / 100.0;
            const int y = 100 + qRound(12 * (1 - t*t));
            for (int dy = -2; dy <= 2; ++dy) bent.setPixelColor(x, y+dy, Qt::black);
        }
        bent.setPixelColor(100,0,Qt::red);
        const QImage flattened = BookProject::flattenBow(bent, 6);
        if (flattened.size() != bent.size() || flattened.pixelColor(100,0) != QColor(Qt::red) ||
            qGray(bent.pixel(100,100)) != 255 || !BookProject::flattenBow(bent,9).isNull()) return EXIT_FAILURE;
        for (int x = 0; x < bent.width(); x += 10)
            if (qGray(flattened.pixel(x,100)) > 40) return EXIT_FAILURE;
        // Several rows of consistent symmetric bow, not a single line.
        QImage bowedRows(400,400,QImage::Format_RGB32);
        bowedRows.fill(Qt::white);
        for (int x=40;x<360;++x) {
            const double t=2.0*x/399-1.0;
            const double d=(1-t*t)*399*0.05;
            for (int center:{65,120,180,240,300,340}) {
                const double weight=center<=199.5 ? center/199.5 : (399-center)/199.5;
                const int y=qRound(center+d*weight);
                for (int dy=-1;dy<=1;++dy) bowedRows.setPixel(x,y+dy,qRgb(0,0,0));
            }
        }
        const int bowEstimate=BookProject::suggestBow(bowedRows);
        if (bowEstimate<3 || bowEstimate>7) return EXIT_FAILURE;
        QImage blankBow(400,400,QImage::Format_RGB32);
        blankBow.fill(Qt::white);
        if (BookProject::suggestBow(blankBow)!=0 ||
            BookProject::suggestBow(BookProject::flattenBow(bowedRows,bowEstimate))!=0) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_ENHANCEMENT"));
        QImage noisy(160, 120, QImage::Format_Grayscale8);
        noisy.fill(220);
        noisy.scanLine(10)[10] = 0;
        for (int y = 45; y < 60; ++y)
            for (int x = 35; x < 120; ++x) noisy.scanLine(y)[x] = 30;
        const QImage denoised = BookProject::enhanceScan(noisy, 1);
        const QImage thresholded = BookProject::enhanceScan(noisy, 3);
        const QImage sharpened = BookProject::enhanceScan(noisy, 2);
        QImage faded(100,100,QImage::Format_Grayscale8);
        for (int y = 0; y < faded.height(); ++y)
            for (int x = 0; x < faded.width(); ++x) faded.scanLine(y)[x] = uchar(x < 50 ? 110 : 160);
        const QImage contrasted = BookProject::enhanceScan(faded,4);
        if (contrasted.isNull() || contrasted.constScanLine(20)[80]-contrasted.constScanLine(20)[20] <= 50 ||
            faded.constScanLine(20)[20] != 110) return EXIT_FAILURE;
        QImage flat(40,40,QImage::Format_Grayscale8);
        flat.fill(125);
        if (BookProject::enhanceScan(flat,4) != flat) return EXIT_FAILURE;
        QImage chroma(40,40,QImage::Format_ARGB32);
        chroma.fill(qRgba(130,100,80,180));
        const QImage colorSharp = BookProject::enhanceScan(chroma,5);
        if (colorSharp.isNull() || colorSharp.pixel(20,20) != chroma.pixel(20,20) ||
            !BookProject::enhanceScan(chroma,10).isNull()) return EXIT_FAILURE;
        chroma.setPixel(20,20,qRgba(160,130,110,180));
        const QRgb enhancedPixel = BookProject::enhanceScan(chroma,5).pixel(20,20);
        if (qRed(enhancedPixel) <= 160 || qRed(enhancedPixel)-qGreen(enhancedPixel) != 30 ||
            qAlpha(enhancedPixel) != 180 || qRed(chroma.pixel(20,20)) != 160) return EXIT_FAILURE;
        if (denoised.isNull() || thresholded.isNull() || sharpened.isNull() ||
            denoised.constScanLine(10)[10] != 220 || denoised.constScanLine(50)[50] != 30 ||
            thresholded.constScanLine(50)[50] != 0 || thresholded.constScanLine(20)[20] != 255 ||
            noisy.constScanLine(10)[10] != 0 ||
            !BookProject::enhanceScan(noisy, 10).isNull() ||
            !BookProject::enhanceScan(noisy, -1).isNull()) return EXIT_FAILURE;
        const QString prefix=QStringLiteral("data:image/png;base64,");
        QImage previewFixture(1280,960,QImage::Format_RGB32);
        previewFixture.fill(qRgb(210,200,190));
        const QVariantMap filterPreview=BookProject::scanFilterPreview(previewFixture,9);
        const QString beforeUrl=filterPreview.value(QStringLiteral("before")).toString();
        const QString afterUrl=filterPreview.value(QStringLiteral("after")).toString();
        if (!beforeUrl.startsWith(prefix) || !afterUrl.startsWith(prefix) ||
            filterPreview.value(QStringLiteral("width")).toInt()!=640 ||
            filterPreview.value(QStringLiteral("height")).toInt()!=480 ||
            !filterPreview.value(QStringLiteral("changed")).toBool()) return EXIT_FAILURE;
        const QImage beforeFilter=QImage::fromData(QByteArray::fromBase64(beforeUrl.mid(prefix.size()).toLatin1()),"PNG");
        const QImage afterFilter=QImage::fromData(QByteArray::fromBase64(afterUrl.mid(prefix.size()).toLatin1()),"PNG");
        if (beforeFilter.size()!=QSize(640,480) || afterFilter.size()!=beforeFilter.size() ||
            beforeFilter.pixelColor(10,10)!=QColor(210,200,190) ||
            afterFilter.pixelColor(10,10)!=QColor(45,55,65) ||
            previewFixture.pixelColor(20,20)!=QColor(210,200,190) ||
            BookProject::scanFilterPreview(previewFixture,0).value(QStringLiteral("changed")).toBool() ||
            !BookProject::scanFilterPreview(previewFixture,10).isEmpty() ||
            !BookProject::scanFilterPreview(QImage(),0).isEmpty()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_EXTENDED_ENHANCEMENT"));
        QImage shadowFixture(320,320,QImage::Format_ARGB32);
        for (int y=0;y<320;++y) for (int x=0;x<320;++x)
            shadowFixture.setPixel(x,y,x<160?qRgba(150,140,130,180):qRgba(230,220,210,180));
        const QImage lifted=BookProject::enhanceScan(shadowFixture,6);
        const QRgb liftPixel=lifted.pixel(30,30);
        if (lifted.isNull() || qRed(liftPixel)<=150 || qRed(liftPixel)-qGreen(liftPixel)!=10 ||
            qAlpha(liftPixel)!=180 || shadowFixture.pixel(30,30)!=qRgba(150,140,130,180) ||
            !BookProject::scanQuality(shadowFixture).value(QStringLiteral("unevenIllumination")).toBool() ||
            BookProject::scanQuality(lifted).value(QStringLiteral("illuminationSpread")).toInt()>=
            BookProject::scanQuality(shadowFixture).value(QStringLiteral("illuminationSpread")).toInt()) return EXIT_FAILURE;
        QImage faintFixture(320,320,QImage::Format_Grayscale8);
        faintFixture.fill(210);
        for (int y=140;y<148;++y) for (int x=60;x<260;++x) faintFixture.scanLine(y)[x]=190;
        const QImage faintImproved=BookProject::enhanceScan(faintFixture,7);
        if (faintImproved.isNull() || faintImproved.constScanLine(130)[150]-faintImproved.constScanLine(144)[150]<=20 ||
            faintFixture.constScanLine(144)[150]!=190) return EXIT_FAILURE;
        QImage edgeFixture(320,320,QImage::Format_RGB32);
        edgeFixture.fill(Qt::white);
        for (int y=0;y<6;++y) for (int x=0;x<320;++x) edgeFixture.setPixelColor(x,y,Qt::black);
        edgeFixture.setPixelColor(150,150,Qt::black);
        const QImage whitened=BookProject::enhanceScan(edgeFixture,8);
        if (whitened.isNull() || whitened.size()!=edgeFixture.size() || whitened.pixelColor(10,3)!=QColor(Qt::white) ||
            whitened.pixelColor(150,150)!=QColor(Qt::black) || edgeFixture.pixelColor(10,3)!=QColor(Qt::black)) return EXIT_FAILURE;
        QImage broadEdge(320,320,QImage::Format_RGB32);
        broadEdge.fill(Qt::white);
        for (int y=0;y<30;++y) for (int x=0;x<320;++x) broadEdge.setPixelColor(x,y,Qt::black);
        if (BookProject::enhanceScan(broadEdge,8).pixelColor(10,3)!=QColor(Qt::black)) return EXIT_FAILURE;
        const QImage negative=BookProject::enhanceScan(chroma,9);
        if (negative.isNull() || negative.pixel(20,20)!=qRgba(95,125,145,180) ||
            BookProject::enhanceScan(negative,9)!=chroma) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_ROTATION"));
        QImage direction(120, 80, QImage::Format_RGB32);
        direction.fill(Qt::white);
        direction.setPixelColor(0, 0, Qt::red);
        const QImage rotated = BookProject::rotateScan(direction, 90);
        if (rotated.size() != QSize(80, 120) || rotated.pixelColor(79, 0) != QColor(Qt::red) ||
            direction.pixelColor(0, 0) != QColor(Qt::red) ||
            !BookProject::rotateScan(direction, 13).isNull()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_PAGE_BOUNDARY"));
        QImage photographed(480, 640, QImage::Format_RGB32);
        photographed.fill(QColor(35, 35, 35));
        QPolygon pageQuad;
        pageQuad << QPoint(80,90) << QPoint(410,120) << QPoint(390,550) << QPoint(100,570);
        {
            QPainter painter(&photographed);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::white);
            painter.drawPolygon(pageQuad);
            painter.setBrush(Qt::black);
            for (int y = 180; y < 510; y += 30) painter.drawRect(140, y, 210, 5);
        }
        const QVariantList proposed = BookProject::suggestPageCorners(photographed);
        if (proposed.size() != 8) return EXIT_FAILURE;
        for (int i = 0; i < 4; ++i) {
            if (qAbs(proposed.at(i * 2).toDouble() - double(pageQuad.at(i).x()) / 480) > 0.035 ||
                qAbs(proposed.at(i * 2 + 1).toDouble() - double(pageQuad.at(i).y()) / 640) > 0.035) return EXIT_FAILURE;
        }
        QImage ambiguous(200, 300, QImage::Format_RGB32);
        ambiguous.fill(Qt::white);
        if (!BookProject::suggestPageCorners(ambiguous).isEmpty()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_SCAN_PROFILE"));
        if (!BookProject::validScanProfile({}) ||
            !BookProject::validScanProfile(QJsonObject{{QStringLiteral("defaultEnhancement"),5},{QStringLiteral("defaultSegmentation"),11},{QStringLiteral("autoBow"),true},{QStringLiteral("qualityReview"),true}}) ||
            BookProject::validScanProfile(QJsonObject{{QStringLiteral("defaultEnhancement"),10}}) ||
            !BookProject::validScanProfile(QJsonObject{{QStringLiteral("defaultEnhancement"),9}}) ||
            BookProject::validScanProfile(QJsonObject{{QStringLiteral("defaultSegmentation"),3.5}}) ||
            BookProject::validScanProfile(QJsonObject{{QStringLiteral("autoBow"),1}})) return EXIT_FAILURE;
        QImage qualityFixture(320,320,QImage::Format_RGB32);
        qualityFixture.fill(Qt::white);
        const QJsonObject blankQuality=BookProject::scanQuality(qualityFixture);
        qualityFixture.fill(Qt::black);
        const QJsonObject darkQuality=BookProject::scanQuality(qualityFixture);
        if (!blankQuality.value(QStringLiteral("mostlyWhite")).toBool() ||
            !blankQuality.value(QStringLiteral("lowContrast")).toBool() ||
            !darkQuality.value(QStringLiteral("mostlyDark")).toBool() ||
            !darkQuality.value(QStringLiteral("darkEdges")).toBool() ||
            !BookProject::scanQuality(QImage()).isEmpty()) return EXIT_FAILURE;
        QImage transparentScan(64,64,QImage::Format_ARGB32);
        transparentScan.fill(qRgba(0,0,0,0));
        const QJsonObject transparentQuality=BookProject::scanQuality(transparentScan);
        if (!transparentQuality.value(QStringLiteral("mostlyWhite")).toBool() ||
            transparentQuality.value(QStringLiteral("mostlyDark")).toBool() ||
            transparentQuality.value(QStringLiteral("edgeStrength")).toInt()!=0) return EXIT_FAILURE;
        QImage sparseScan(320,320,QImage::Format_RGB32);
        sparseScan.fill(Qt::white);
        for (int y=145;y<157;++y)
            for (int x=40;x<280;++x) sparseScan.setPixel(x,y,qRgb(0,0,0));
        const QJsonObject sparseQuality=BookProject::scanQuality(sparseScan);
        if (sparseQuality.value(QStringLiteral("contrast")).toInt()!=0 ||
            sparseQuality.value(QStringLiteral("sparseContrast")).toInt()!=255 ||
            sparseQuality.value(QStringLiteral("lowContrast")).toBool() ||
            sparseQuality.value(QStringLiteral("edgeStrength")).toInt()<=0 ||
            !BookProject::scanQuality(QImage(31,31,QImage::Format_RGB32)).isEmpty()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_AUTO_CROP"));
        QTemporaryDir cropTest;
        if (!cropTest.isValid()) return EXIT_FAILURE;
        {
            QPainter painter(&photographed);
            painter.setPen(Qt::black);
            QFont cropFont(QStringLiteral("Arial"));
            cropFont.setPixelSize(24);
            painter.setFont(cropFont);
            painter.drawText(QPoint(155,150), QStringLiteral("Crop test"));
        }
        {
            QPainter painter(&ambiguous);
            painter.setPen(Qt::black);
            painter.drawText(QPoint(30,100), QStringLiteral("No crop"));
        }
        const QString cropPhoto = cropTest.filePath(QStringLiteral("crop.png"));
        const QString fullPhoto = cropTest.filePath(QStringLiteral("full.png"));
        const QString cropSource = cropTest.filePath(QStringLiteral("source.pdf"));
        const QString cropProject = cropTest.filePath(QStringLiteral("project"));
        if (!photographed.save(cropPhoto,"PNG") || !ambiguous.save(fullPhoto,"PNG") ||
            !QDir().mkpath(cropProject) || !tools.imagesToPdf({cropPhoto, fullPhoto}, cropSource, 0, true) ||
            !tools.recognizeBook(cropSource, cropProject, QStringLiteral("eng"), 150, false,
                -1, {}, 0, -1, false, -1, 999, true,{},false,
                {{QStringLiteral("defaultEnhancement"),4},{QStringLiteral("defaultSegmentation"),6},{QStringLiteral("qualityReview"),true}})) return EXIT_FAILURE;
        const QVariantMap cropped = BookProject::page(cropProject,0);
        const QVariantMap uncropped = BookProject::page(cropProject,1);
        if (cropped.value(QStringLiteral("enhancement")).toInt()!=4 ||
            uncropped.value(QStringLiteral("segmentation")).toInt()!=6 ||
            cropped.value(QStringLiteral("scanQuality")).toMap().isEmpty() ||
            cropped.value(QStringLiteral("processedQuality")).toMap().isEmpty() ||
            BookProject::manifest(cropProject).value(QStringLiteral("defaultEnhancement")).toInt()!=4 ||
            !cropped.value(QStringLiteral("autoCropApplied")).toBool() ||
            cropped.value(QStringLiteral("corners")).toList().size() != 8 ||
            uncropped.value(QStringLiteral("autoCropApplied")).toBool() ||
            !uncropped.value(QStringLiteral("corners")).toList().isEmpty()) return EXIT_FAILURE;
        const QJsonObject untouchedCropPage = BookProject::readObject(BookProject::pagePath(cropProject,0,QStringLiteral("json")));
        if (!tools.recognizeBook(cropSource, cropProject, QStringLiteral("eng"), 150, false,
                1, {}, 6, -1, false, -1, 999, true, QStringLiteral("eng+ara")) ||
            BookProject::page(cropProject,1).value(QStringLiteral("ocrLanguage")).toString() != QStringLiteral("eng+ara") ||
            BookProject::readObject(BookProject::pagePath(cropProject,0,QStringLiteral("json"))) != untouchedCropPage ||
            !tools.recognizeBook(cropSource, cropProject, QStringLiteral("eng"), 150, false,
                1, {}, 0, -1, false, -1, 999, true, QStringLiteral("project")) ||
            BookProject::page(cropProject,1).value(QStringLiteral("ocrLanguage")).toString() != QStringLiteral("eng") ||
            tools.recognizeBook(cropSource, cropProject, QStringLiteral("eng"), 150, false,
                -1, {}, 0, -1, false, -1, 999, true, QStringLiteral("ara"))) return EXIT_FAILURE;
        const QString cropRecordPath = BookProject::pagePath(cropProject,0,QStringLiteral("json"));
        QJsonObject cropRecord = BookProject::readObject(cropRecordPath);
        cropRecord.insert(QStringLiteral("lowConfidence"),0);
        cropRecord.insert(QStringLiteral("text"),QStringLiteral("Reviewed crop test"));
        if (!BookProject::writeObject(cropRecordPath,cropRecord)) return EXIT_FAILURE;
        bool cropFlagged = false;
        for (const QVariant &value : BookProject::reviewQueue(cropProject))
            if (value.toMap().value(QStringLiteral("index")).toInt() == 0 &&
                value.toMap().value(QStringLiteral("cropped")).toBool()) cropFlagged = true;
        if (!cropFlagged) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_PROJECT_AUDIT"));
        const QVariantMap validAudit = BookProject::auditProject(cropProject);
        if (!validAudit.value(QStringLiteral("sourceValid")).toBool() ||
            validAudit.value(QStringLiteral("recognized")).toInt() != 2 ||
            validAudit.value(QStringLiteral("invalid")).toInt() != 0) return EXIT_FAILURE;
        const QString auditRecordPath = BookProject::pagePath(cropProject,1,QStringLiteral("json"));
        const QJsonObject savedAuditRecord = BookProject::readObject(auditRecordPath);
        QJsonObject damaged = savedAuditRecord;
        damaged.insert(QStringLiteral("index"),999);
        if (!BookProject::writeObject(auditRecordPath,damaged)) return EXIT_FAILURE;
        const QVariantMap damagedAudit = BookProject::auditProject(cropProject);
        if (damagedAudit.value(QStringLiteral("invalid")).toInt() != 1 ||
            damagedAudit.value(QStringLiteral("recognized")).toInt() != 1 ||
            tools.recognizeBook(cropSource,cropProject,QStringLiteral("eng"),150,false,1,{},0,-1,false,-1,999,true) ||
            BookProject::readObject(auditRecordPath) != damaged ||
            !BookProject::writeObject(auditRecordPath,savedAuditRecord)) return EXIT_FAILURE;
        QJsonObject badCrops=savedAuditRecord;
        badCrops.insert(QStringLiteral("figures"),QJsonArray{QJsonArray{0.9,0.9,0.5,0.5}});
        if (!BookProject::writeObject(auditRecordPath,badCrops) ||
            BookProject::auditProject(cropProject).value(QStringLiteral("invalid")).toInt()!=1 ||
            !BookProject::writeObject(auditRecordPath,savedAuditRecord)) return EXIT_FAILURE;
        if (!BookProject::auditProject(cropProject).value(QStringLiteral("outputOrderValid")).toBool()) return EXIT_FAILURE;
        const QString auditPreviewPath=BookProject::pagePath(cropProject,1,QStringLiteral("png"));
        QFile auditPreview(auditPreviewPath);
        if (!auditPreview.open(QIODevice::ReadOnly)) return EXIT_FAILURE;
        const QByteArray validPreviewBytes=auditPreview.readAll();
        auditPreview.close();
        if (validPreviewBytes.size()<40 || !auditPreview.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
            auditPreview.write(validPreviewBytes.left(24))!=24) return EXIT_FAILURE;
        auditPreview.close();
        if (BookProject::auditProject(cropProject).value(QStringLiteral("invalid")).toInt()!=1 ||
            !auditPreview.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
            auditPreview.write(validPreviewBytes)!=validPreviewBytes.size()) return EXIT_FAILURE;
        auditPreview.close();
        if (BookProject::auditProject(cropProject).value(QStringLiteral("invalid")).toInt()!=0) return EXIT_FAILURE;
        if (!tools.saveBookPage(cropProject,1,QStringLiteral("Keep this corrected text"))) return EXIT_FAILURE;
        const QJsonObject correctedRecord=BookProject::readObject(auditRecordPath);
        const QString absentPreview=BookProject::pagePath(cropProject,1,QStringLiteral("png"));
        if (!QFile::remove(absentPreview) ||
            !tools.recognizeBook(cropSource,cropProject,QStringLiteral("eng"),150,false,-1,{},0,-1,false,-1,999,true) ||
            !QFileInfo::exists(absentPreview) ||
            BookProject::readObject(auditRecordPath)!=correctedRecord ||
            BookProject::page(cropProject,1).value(QStringLiteral("text")).toString()!=QStringLiteral("Keep this corrected text"))
            return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_WORKSPACE_OVERVIEW"));
        const QJsonObject beforeMemoRecord=BookProject::readObject(cropRecordPath);
        const QVariantMap memo{{QStringLiteral("bookmark"),true},{QStringLiteral("priority"),2},
            {QStringLiteral("note"),QStringLiteral("Private note & review")}};
        if (!tools.saveBookPageMemo(cropProject,0,memo) || tools.bookPageMemo(cropProject,0)!=memo ||
            BookProject::readObject(cropRecordPath)!=beforeMemoRecord ||
            tools.saveBookPageMemo(cropProject,2,memo) ||
            tools.saveBookPageMemo(cropProject,0,{{QStringLiteral("priority"),3}}) ||
            tools.saveBookPageMemo(cropProject,0,{{QStringLiteral("note"),QString(1001,QLatin1Char('x'))}}))
            return EXIT_FAILURE;
        if (!tools.saveBookExportOrder(cropProject,{1})) return EXIT_FAILURE;
        const QVariantMap overview=BookProject::pageOverview(cropProject,1,2,QStringLiteral("bookmarked"),true);
        const QVariantList overviewRows=overview.value(QStringLiteral("rows")).toList();
        if (overviewRows.size()!=1 || overviewRows.first().toMap().value(QStringLiteral("index")).toInt()!=0 ||
            overviewRows.first().toMap().value(QStringLiteral("output")).toInt()!=0 ||
            overview.value(QStringLiteral("bookmarks")).toInt()!=1 || overview.value(QStringLiteral("excluded")).toInt()!=1 ||
            !BookProject::pageOverview(cropProject,1,3,QStringLiteral("all"),false).isEmpty() ||
            !tools.saveBookExportOrder(cropProject,{0,1}) || !tools.saveBookPageMemo(cropProject,0,{}) ||
            tools.bookPageMemo(cropProject,0).value(QStringLiteral("bookmark")).toBool() ||
            !tools.bookPageMemo(cropProject,0).value(QStringLiteral("note")).toString().isEmpty()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_MARGIN_ROLES"));
        QTemporaryDir marginFixture;
        if (!marginFixture.isValid()) return EXIT_FAILURE;
        const QString marginFolder=marginFixture.path();
        if (!BookProject::writeObject(QDir(marginFolder).filePath(QStringLiteral("book.json")),
            {{QStringLiteral("schema"),1},{QStringLiteral("pageCount"),4}})) return EXIT_FAILURE;
        const auto regionAt=[](const QString &text,int y) {
            return QJsonObject{{QStringLiteral("type"),QStringLiteral("paragraph")},{QStringLiteral("text"),text},
                {QStringLiteral("x"),30},{QStringLiteral("y"),y},{QStringLiteral("width"),160},{QStringLiteral("height"),20}};
        };
        QImage marginPreview(400,600,QImage::Format_RGB32);
        marginPreview.fill(Qt::white);
        for (int i=0;i<4;++i) {
            QJsonArray regions{regionAt(QStringLiteral("Repeated book header"),20),
                regionAt(QStringLiteral("Body text %1").arg(i+1),240),
                regionAt(QStringLiteral("Footnote %1").arg(i+1),480),
                regionAt(QString::number(i+11),570)};
            const QString text=BookLayout::toText(regions);
            if (!BookProject::writePreview(BookProject::pagePath(marginFolder,i,QStringLiteral("png")),marginPreview) ||
                !BookProject::writeObject(BookProject::pagePath(marginFolder,i,QStringLiteral("json")),
                    {{QStringLiteral("index"),i},{QStringLiteral("text"),text},{QStringLiteral("originalText"),text},
                    {QStringLiteral("layout"),regions},{QStringLiteral("ocrWidth"),400},{QStringLiteral("ocrHeight"),600}}))
                return EXIT_FAILURE;
        }
        const QVariantMap candidates=BookProject::marginCandidates(marginFolder,1,4);
        if (candidates.value(QStringLiteral("matches")).toInt()!=8 ||
            candidates.value(QStringLiteral("eligible")).toInt()!=4 ||
            BookProject::marginCandidates(marginFolder,1,2).value(QStringLiteral("matches")).toInt()!=0) return EXIT_FAILURE;
        const QString marginRecord=BookProject::pagePath(marginFolder,0,QStringLiteral("json"));
        const QJsonObject marginOriginal=BookProject::readObject(marginRecord);
        QJsonArray marked=marginOriginal.value(QStringLiteral("layout")).toArray();
        QJsonObject header=marked.at(0).toObject(),footnote=marked.at(2).toObject(),number=marked.at(3).toObject();
        header.insert(QStringLiteral("marginRole"),QStringLiteral("header"));
        footnote.insert(QStringLiteral("marginRole"),QStringLiteral("footnote"));
        number.insert(QStringLiteral("marginRole"),QStringLiteral("number"));
        marked.replace(0,header);marked.replace(2,footnote);marked.replace(3,number);
        if (!BookLayout::valid(marked) || !tools.saveBookLayout(marginFolder,0,marked.toVariantList())) return EXIT_FAILURE;
        const QJsonObject marginSaved=BookProject::readObject(marginRecord);
        const QString filteredPath=QDir(marginFolder).filePath(QStringLiteral("filtered.txt"));
        if (!tools.exportBook(marginFolder,filteredPath,QStringLiteral("txt"),
            {{QStringLiteral("first"),1},{QStringLiteral("last"),1},{QStringLiteral("omitMargins"),true}})) return EXIT_FAILURE;
        QFile filteredFile(filteredPath);
        if (!filteredFile.open(QIODevice::ReadOnly) ||
            QString::fromUtf8(filteredFile.readAll())!=QStringLiteral("Body text 1\nFootnote 1") ||
            BookProject::readObject(marginRecord)!=marginSaved) return EXIT_FAILURE;
        filteredFile.close();
        if (!tools.restoreBookRevision(marginFolder,0) ||
            BookProject::page(marginFolder,0).value(QStringLiteral("text")).toString()!=marginOriginal.value(QStringLiteral("text")).toString())
            return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_VERIFIED_BACKUP"));
        QTemporaryDir backupParent;
        if (!backupParent.isValid()) return EXIT_FAILURE;
        const QJsonObject savedBeforeBackup=BookProject::manifest(cropProject);
        const QJsonObject recordBeforeBackup=BookProject::readObject(cropRecordPath);
        int backupProgress=0;
        const QVariantMap copiedBackup=BookProject::backupProject(cropProject,backupParent.path(),{},
            [&](int n,int total){if (n<=total) backupProgress=n;});
        const QString copyFolder=copiedBackup.value(QStringLiteral("folder")).toString();
        if (copyFolder.isEmpty() || backupProgress!=copiedBackup.value(QStringLiteral("files")).toInt()*2 ||
            copiedBackup.value(QStringLiteral("pages")).toInt()!=2 ||
            BookProject::verifyBackup(copyFolder)!=copiedBackup ||
            BookProject::manifest(copyFolder)!=savedBeforeBackup ||
            BookProject::readObject(BookProject::pagePath(copyFolder,0,QStringLiteral("json")))!=recordBeforeBackup ||
            BookProject::manifest(cropProject)!=savedBeforeBackup ||
            BookProject::readObject(cropRecordPath)!=recordBeforeBackup ||
            !BookProject::backupProject(cropProject,cropProject).isEmpty() ||
            !BookProject::backupProject(cropProject,backupParent.path(),[]{return true;}).isEmpty())
            return EXIT_FAILURE;
        if (!tools.saveBookPage(copyFolder,0,QStringLiteral("Independent backup edit")) ||
            !BookProject::verifyBackup(copyFolder).isEmpty() ||
            BookProject::readObject(cropRecordPath)!=recordBeforeBackup) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_PRINT_PLAN"));
        QVariantMap bookletPlan{{QStringLiteral("booklet"),true}};
        const QList<QList<int>> expectedBooklet{{7,0},{1,6},{5,2},{3,4}};
        if (PrintService::pagePlan(8,bookletPlan)!=expectedBooklet ||
            PrintService::pagePlan(5,bookletPlan)!=QList<QList<int>>{{-1,0},{1,-1},{-1,2},{3,4}}) return EXIT_FAILURE;
        bookletPlan.insert(QStringLiteral("rightBinding"),true);
        if (PrintService::pagePlan(8,bookletPlan)!=QList<QList<int>>{{0,7},{6,1},{2,5},{4,3}}) return EXIT_FAILURE;
        bookletPlan.insert(QStringLiteral("signature"),4);
        if (PrintService::pagePlan(8,bookletPlan)!=QList<QList<int>>{{0,3},{2,1},{4,7},{6,5}}) return EXIT_FAILURE;
        bookletPlan.insert(QStringLiteral("side"),QStringLiteral("back"));
        if (PrintService::pagePlan(8,bookletPlan)!=QList<QList<int>>{{2,1},{6,5}}) return EXIT_FAILURE;
        bookletPlan.insert(QStringLiteral("from"),3);
        bookletPlan.insert(QStringLiteral("to"),6);
        if (PrintService::pagePlan(8,bookletPlan)!=QList<QList<int>>{{4,3}}) return EXIT_FAILURE;
        bookletPlan.insert(QStringLiteral("signature"),5);
        if (!PrintService::pagePlan(8,bookletPlan).isEmpty() ||
            !PrintService::pagePlan(8,{{QStringLiteral("from"),1.5}}).isEmpty()) return EXIT_FAILURE;
        const QVariantMap oddReverse{{QStringLiteral("subset"),QStringLiteral("odd")},{QStringLiteral("reverse"),true}};
        if (PrintService::pagePlan(5,oddReverse)!=QList<QList<int>>{{4},{2},{0}} ||
            PrintService::pagePlan(5,{{QStringLiteral("subset"),QStringLiteral("even")}})!=QList<QList<int>>{{1},{3}} ||
            PrintService::pagePlan(1,{{QStringLiteral("subset"),QStringLiteral("even")}}).size()!=0) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_CONTINUOUS_FLOW"));
        if (!tools.saveBookPage(cropProject,0,QStringLiteral("First source page")) ||
            !tools.saveBookPage(cropProject,1,QStringLiteral("Second source page"))) return EXIT_FAILURE;
        const QVariantMap continuous{{QStringLiteral("pageBreaks"), false}};
        const QString flowPdf = cropTest.filePath(QStringLiteral("flow.pdf"));
        const QString splitPdf = cropTest.filePath(QStringLiteral("split.pdf"));
        if (!tools.exportBook(cropProject,flowPdf,QStringLiteral("pdf"),continuous) ||
            !tools.exportBook(cropProject,splitPdf,QStringLiteral("pdf"))) return EXIT_FAILURE;
        QPdfDocument flowing, splitDoc;
        if (flowing.load(flowPdf) != QPdfDocument::Error::None || flowing.pageCount() != 1 ||
            !flowing.getAllText(0).text().contains(QStringLiteral("First source page")) ||
            !flowing.getAllText(0).text().contains(QStringLiteral("Second source page")) ||
            splitDoc.load(splitPdf) != QPdfDocument::Error::None || splitDoc.pageCount() != 2) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_LAYOUT"));
        QImage grid(400, 400, QImage::Format_RGB32);
        grid.fill(Qt::white);
        {
            QPainter painter(&grid);
            painter.setPen(QPen(Qt::black, 2));
            for (int k = 0; k <= 2; ++k) {
                painter.drawLine(50, 80 + k * 80, 350, 80 + k * 80);
                painter.drawLine(50 + k * 150, 80, 50 + k * 150, 240);
            }
        }
        QJsonArray words;
        for (int r = 0; r < 2; ++r) for (int c = 0; c < 2; ++c)
            words.append(QJsonObject{{QStringLiteral("word"), QStringLiteral("Cell %1").arg(r * 2 + c)},
                {QStringLiteral("x"), 70 + c * 150}, {QStringLiteral("y"), 100 + r * 80},
                {QStringLiteral("width"), 50}, {QStringLiteral("height"), 16},
                {QStringLiteral("block"), 1}, {QStringLiteral("paragraph"), 1}, {QStringLiteral("line"), r + 1}});
        const QJsonArray detected = BookLayout::analyze(words, grid);
        if (!BookLayout::valid(detected) || detected.size() != 1 ||
            detected.first().toObject().value(QStringLiteral("type")).toString() != QStringLiteral("table")) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_MULTIPLE_RULED_TABLES"));
        QImage doubleGrid(400,720,QImage::Format_RGB32);
        doubleGrid.fill(Qt::white);
        {
            QPainter painter(&doubleGrid);
            painter.setPen(QPen(Qt::black,2));
            for (int offset:{0,360}) for (int k=0;k<=2;++k) {
                painter.drawLine(50,80+offset+k*80,350,80+offset+k*80);
                painter.drawLine(50+k*150,80+offset,50+k*150,240+offset);
            }
        }
        QJsonArray doubleWords=words;
        doubleWords.append(QJsonObject{{QStringLiteral("word"),QStringLiteral("Between tables")},
            {QStringLiteral("x"),70},{QStringLiteral("y"),310},
            {QStringLiteral("width"),120},{QStringLiteral("height"),16},
            {QStringLiteral("block"),2},{QStringLiteral("paragraph"),1},{QStringLiteral("line"),1}});
        for (const QJsonValue &value:words) {
            QJsonObject word=value.toObject();
            word.insert(QStringLiteral("y"),word.value(QStringLiteral("y")).toInt()+360);
            word.insert(QStringLiteral("block"),3);
            doubleWords.append(word);
        }
        const QJsonArray ruled=BookLayout::analyze(doubleWords,doubleGrid);
        if (!BookLayout::valid(ruled) || ruled.size()!=3 ||
            ruled.at(0).toObject().value(QStringLiteral("rows"))!=detected.first().toObject().value(QStringLiteral("rows")) ||
            ruled.at(2).toObject().value(QStringLiteral("rows"))!=detected.first().toObject().value(QStringLiteral("rows")) ||
            ruled.at(1).toObject().value(QStringLiteral("text")).toString()!=QStringLiteral("Between tables"))
            return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_SIDE_BY_SIDE_TABLES"));
        QImage sideGrid(840,400,QImage::Format_RGB32);
        sideGrid.fill(Qt::white);
        {
            QPainter painter(&sideGrid);
            painter.setPen(QPen(Qt::black,2));
            for (int offset:{0,440}) for (int k=0;k<=2;++k) {
                painter.drawLine(50+offset,80+k*80,350+offset,80+k*80);
                painter.drawLine(50+offset+k*150,80,50+offset+k*150,240);
            }
        }
        QJsonArray sideWords=words;
        for (const QJsonValue &value:words) {
            QJsonObject word=value.toObject();
            word.insert(QStringLiteral("x"),word.value(QStringLiteral("x")).toInt()+440);
            word.insert(QStringLiteral("block"),2);
            sideWords.append(word);
        }
        const QJsonArray sideTables=BookLayout::analyze(sideWords,sideGrid);
        if (!BookLayout::valid(sideTables) || sideTables.size()!=2 ||
            sideTables.at(0).toObject().value(QStringLiteral("rows"))!=detected.first().toObject().value(QStringLiteral("rows")) ||
            sideTables.at(1).toObject().value(QStringLiteral("rows"))!=detected.first().toObject().value(QStringLiteral("rows")))
            return EXIT_FAILURE;
        // A missing outer rule must not be invented. Preserve the OCR words.
        {
            QPainter painter(&sideGrid);
            painter.fillRect(QRect(487,78,8,165),Qt::white);
        }
        const QJsonArray damagedSide=BookLayout::analyze(sideWords,sideGrid);
        int acceptedTables=0;
        for (const QJsonValue &value:damagedSide)
            if (value.toObject().value(QStringLiteral("type")).toString()==QStringLiteral("table")) ++acceptedTables;
        if (!BookLayout::valid(damagedSide) || acceptedTables!=1 ||
            BookLayout::toText(damagedSide).count(QStringLiteral("Cell "))!=8) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_BORDERLESS_TABLE"));
        QImage blankGrid(400,400,QImage::Format_RGB32);
        blankGrid.fill(Qt::white);
        QJsonArray borderless;
        for (int r=0;r<3;++r) for (int c=0;c<2;++c) {
            const QString text = c==0 ? QStringLiteral("Item%1").arg(r) : QString::number(r*10+10);
            borderless.append(QJsonObject{{QStringLiteral("word"),text},
                {QStringLiteral("x"),60+c*190},{QStringLiteral("y"),60+r*40},
                {QStringLiteral("width"),50},{QStringLiteral("height"),16},
                {QStringLiteral("block"),1},{QStringLiteral("paragraph"),1},{QStringLiteral("line"),r+1}});
        }
        const QJsonArray inferred=BookLayout::analyze(borderless,blankGrid);
        if (!BookLayout::valid(inferred) || inferred.size()!=1 ||
            !inferred.first().toObject().value(QStringLiteral("inferred")).toBool() ||
            inferred.first().toObject().value(QStringLiteral("rows")).toArray().size()!=3) return EXIT_FAILURE;
        QJsonArray nonnumeric=borderless;
        for (int k=1;k<nonnumeric.size();k+=2) {
            QJsonObject word=nonnumeric.at(k).toObject();
            word.insert(QStringLiteral("word"),QStringLiteral("Text"));
            nonnumeric.replace(k,word);
        }
        for (const QJsonValue &region:BookLayout::analyze(nonnumeric,blankGrid))
            if (region.toObject().value(QStringLiteral("inferred")).toBool()) return EXIT_FAILURE;
        // Two independent numeric tables separated by a large vertical gap.
        QJsonArray twoTables = borderless;
        for (const QJsonValue &value : borderless) {
            QJsonObject word = value.toObject();
            word.insert(QStringLiteral("y"), word.value(QStringLiteral("y")).toInt() + 200);
            twoTables.append(word);
        }
        const QJsonArray multiple = BookLayout::analyze(twoTables, blankGrid);
        if (!BookLayout::valid(multiple) || multiple.size() != 2) return EXIT_FAILURE;
        for (const QJsonValue &value : multiple)
            if (value.toObject().value(QStringLiteral("rows")).toArray().size() != 3) return EXIT_FAILURE;
        QJsonArray listWords;
        for (int n = 0; n < 3; ++n) {
            const QString prefix = n == 0 ? (QStringLiteral("١") + QChar(0x29)) :
                n == 1 ? QStringLiteral("▪") : QStringLiteral("(3)");
            listWords.append(QJsonObject{{QStringLiteral("word"), prefix + QStringLiteral(" item")},
                {QStringLiteral("x"), 20}, {QStringLiteral("y"), 20 + n * 40},
                {QStringLiteral("width"), 70}, {QStringLiteral("height"), 16},
                {QStringLiteral("block"), 1}, {QStringLiteral("paragraph"), n + 1},
                {QStringLiteral("line"), 1}});
        }
        const QJsonArray lists = BookLayout::analyze(listWords, blankGrid);
        if (!BookLayout::valid(lists) || lists.size() != 3) return EXIT_FAILURE;
        for (const QJsonValue &value : lists)
            if (value.toObject().value(QStringLiteral("type")).toString() != QStringLiteral("list")) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_ORIENTATION_COLUMNS"));
        const auto osd=BookProject::orientationFromOsd(QStringLiteral("Orientation in degrees: 270\nRotate: 90\nOrientation confidence: 18.5\n"));
        if (osd.value(QStringLiteral("rotation")).toInt()!=90 ||
            !BookProject::orientationFromOsd(QStringLiteral("Rotate: 180\nOrientation confidence: 2.1\n")).isEmpty() ||
            !BookProject::orientationFromOsd(QStringLiteral("Rotate: 45\nOrientation confidence: 30\n")).isEmpty()) return EXIT_FAILURE;
        if (!BookProject::orientationFromOsd(QStringLiteral("Rotate: 90\nRotate: 180\nOrientation confidence: 30\n")).isEmpty() ||
            !BookProject::orientationFromOsd(QStringLiteral("Rotate: 90\nOrientation confidence: 30\nOrientation confidence: 31\n")).isEmpty())
            return EXIT_FAILURE;
        if (BookProject::bilingualOrderFromOsd(QStringLiteral("Script: Arabic\nScript confidence: 17.5\n"))!=QStringLiteral("ara+eng") ||
            BookProject::bilingualOrderFromOsd(QStringLiteral("Script: Arabic\nScript confidence: 2.1\n"))!=QStringLiteral("eng+ara") ||
            BookProject::bilingualOrderFromOsd(QStringLiteral("Script: Arabic\nScript: Latin\nScript confidence: 30\n"))!=QStringLiteral("eng+ara") ||
            BookProject::bilingualOrderFromOsd(QStringLiteral("Script: Latin\nScript confidence: 30\n"))!=QStringLiteral("eng+ara"))
            return EXIT_FAILURE;
        QJsonArray columns;
        for (int row=0;row<2;++row) for (int col=0;col<2;++col)
            columns.append(QJsonObject{{QStringLiteral("type"),QStringLiteral("paragraph")},
                {QStringLiteral("text"),QStringLiteral("%1-%2").arg(col).arg(row)},
                {QStringLiteral("x"),20+col*220},{QStringLiteral("y"),30+row*60},
                {QStringLiteral("width"),140},{QStringLiteral("height"),40}});
        const QJsonArray ltrColumns=BookLayout::proposeColumns(columns,false);
        const QJsonArray rtlColumns=BookLayout::proposeColumns(columns,true);
        if (BookLayout::toText(ltrColumns)!=QStringLiteral("0-0\n0-1\n1-0\n1-1") ||
            BookLayout::toText(rtlColumns)!=QStringLiteral("1-0\n1-1\n0-0\n0-1") ||
            !BookLayout::proposeColumns(BookLayout::plain(QStringLiteral("a\nb\nc\nd")),false).isEmpty()) return EXIT_FAILURE;
        QJsonArray withHeadings = columns;
        QJsonObject fullHeading{{QStringLiteral("type"), QStringLiteral("heading")},
            {QStringLiteral("text"), QStringLiteral("Title")}, {QStringLiteral("x"), 20},
            {QStringLiteral("y"), 0}, {QStringLiteral("width"), 360}, {QStringLiteral("height"), 20}};
        withHeadings.append(fullHeading);
        QJsonObject closing = fullHeading;
        closing.insert(QStringLiteral("text"), QStringLiteral("End"));
        closing.insert(QStringLiteral("y"), 150);
        withHeadings.append(closing);
        if (BookLayout::toText(BookLayout::proposeColumns(withHeadings, true)) !=
                QStringLiteral("Title\n1-0\n1-1\n0-0\n0-1\nEnd")) return EXIT_FAILURE;
        fullHeading.insert(QStringLiteral("y"), 75);
        withHeadings.replace(4, fullHeading);
        if (!BookLayout::proposeColumns(withHeadings, false).isEmpty()) return EXIT_FAILURE;
        // Three/four-column proposals must preserve every original region.
        for (int count : {3,4}) {
            QJsonArray many;
            QStringList expectedLtr, expectedRtl;
            for (int row=0;row<3;++row) for (int col=0;col<count;++col) {
                QJsonObject item=columns.first().toObject();
                item.insert(QStringLiteral("text"),QStringLiteral("%1-%2").arg(col).arg(row));
                item.insert(QStringLiteral("x"),20+col*220);
                item.insert(QStringLiteral("y"),30+row*60);
                many.append(item);
            }
            for (int col=0;col<count;++col) for (int row=0;row<3;++row) {
                expectedLtr.append(QStringLiteral("%1-%2").arg(col).arg(row));
                expectedRtl.append(QStringLiteral("%1-%2").arg(count-1-col).arg(row));
            }
            const auto ltr=BookLayout::proposeColumns(many,false);
            const auto rtl=BookLayout::proposeColumns(many,true);
            if (ltr.size()!=many.size() || rtl.size()!=many.size() ||
                BookLayout::toText(ltr)!=expectedLtr.join(QLatin1Char('\n')) ||
                BookLayout::toText(rtl)!=expectedRtl.join(QLatin1Char('\n'))) return EXIT_FAILURE;
            QJsonObject isolated=many.first().toObject();
            isolated.insert(QStringLiteral("x"),20+count*220);
            many.append(isolated);
            if (!BookLayout::proposeColumns(many,false).isEmpty()) return EXIT_FAILURE;
        }
        QJsonObject invalidFamily = columns.first().toObject();
        invalidFamily.insert(QStringLiteral("style"), QJsonObject{{QStringLiteral("family"), 123}});
        if (BookLayout::valid(QJsonArray{invalidFamily})) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_RECOGNIZE"));
        const QString folder = launchArguments.at(3);
        if (!tools.recognizeBook(launchArguments.at(2), folder, QStringLiteral("eng+ara"), 150)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_RETAINED_SOURCE"));
        const QJsonObject retainedProject = BookProject::manifest(folder);
        const QString retainedSource = QDir(folder).filePath(QStringLiteral("source.pdf"));
        if (!retainedProject.value(QStringLiteral("retainedSource")).toBool() ||
            BookProject::projectSource(folder, retainedProject) != retainedSource ||
            BookProject::sourceDigest(retainedSource) != BookProject::sourceDigest(launchArguments.at(2))) return EXIT_FAILURE;
        QTemporaryDir moved;
        if (!moved.isValid() || !QFile::copy(retainedSource, moved.filePath(QStringLiteral("source.pdf"))) ||
            BookProject::projectSource(moved.path(), retainedProject) != moved.filePath(QStringLiteral("source.pdf"))) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_VERIFY_OCR"));
        const QVariantMap first = tools.bookPage(folder, 0);
        if (!first.value(QStringLiteral("text")).toString().contains(QStringLiteral("Invoice"), Qt::CaseInsensitive) ||
            first.value(QStringLiteral("words")).toList().isEmpty() ||
            first.value(QStringLiteral("ocrWordCount")).toInt()!=first.value(QStringLiteral("words")).toList().size() ||
            first.value(QStringLiteral("meanConfidence")).toDouble()<0 ||
            first.value(QStringLiteral("meanConfidence")).toDouble()>100 ||
            first.value(QStringLiteral("latinWordCount")).toInt()<1 ||
            first.value(QStringLiteral("ocrWidth")).toInt()<1 ||
            first.value(QStringLiteral("ocrHeight")).toInt()<1) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_REGION_OCR"));
        const QString originalRecordPath = BookProject::pagePath(folder,0,QStringLiteral("json"));
        const QJsonObject originalRecord = BookProject::readObject(originalRecordPath);
        const QVariantMap regionText = tools.recognizeBookRegion(folder,0,{0.0,0.0,1.0,1.0});
        if (!regionText.value(QStringLiteral("text")).toString().contains(QStringLiteral("Invoice"),Qt::CaseInsensitive) ||
            !tools.recognizeBookRegion(folder,0,{0.9,0.9,0.5,0.5}).isEmpty() ||
            BookProject::readObject(originalRecordPath) != originalRecord) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_EDIT_RESUME"));
        const QString edited = QStringLiteral("MaenPDF edited text");
        if (!tools.saveBookPage(folder, 0, edited) ||
            !tools.recognizeBook(launchArguments.at(2), folder, QStringLiteral("eng+ara"), 150) ||
            tools.bookPage(folder, 0).value(QStringLiteral("text")).toString() != edited) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_PREVIEW_RECOVERY"));
        const QString recoveryRecord = BookProject::pagePath(folder,0,QStringLiteral("json"));
        const QString recoveryPreview = BookProject::pagePath(folder,0,QStringLiteral("png"));
        const QJsonObject savedRecovery = BookProject::readObject(recoveryRecord);
        if (!QFile::remove(recoveryPreview) ||
            !tools.recognizeBook(launchArguments.at(2),folder,QStringLiteral("eng+ara"),150) ||
            !QFileInfo(recoveryPreview).isFile() || BookProject::readObject(recoveryRecord)!=savedRecovery)
            return EXIT_FAILURE;
        QJsonObject malformedRecovery = savedRecovery;
        malformedRecovery.insert(QStringLiteral("index"),0.5);
        if (BookProject::validPageRecord(malformedRecovery,0) ||
            !BookProject::writeObject(recoveryRecord,malformedRecovery) ||
            tools.recognizeBook(launchArguments.at(2),folder,QStringLiteral("eng+ara"),150) ||
            BookProject::readObject(recoveryRecord)!=malformedRecovery ||
            !BookProject::writeObject(recoveryRecord,savedRecovery)) return EXIT_FAILURE;
        if (BookProject::scriptEvidence(12,0,14)!=QStringLiteral("arabic") ||
            BookProject::scriptEvidence(0,12,14)!=QStringLiteral("latin") ||
            BookProject::scriptEvidence(8,6,14)!=QStringLiteral("mixed") ||
            BookProject::scriptEvidence(2,0,2)!=QStringLiteral("unknown") ||
            BookProject::scriptEvidence(20,0,10)!=QStringLiteral("unknown")) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_DICTIONARY"));
        if (!BookProject::addDictionaryWord(folder, QStringLiteral("Invoice")) ||
            !BookProject::suggest(folder, 0, QStringLiteral("Invoce")).contains(QStringLiteral("Invoice")) ||
            !BookProject::addDictionaryWord(folder, QStringLiteral("invoice")) ||
            !BookProject::suggest(folder, 0, QStringLiteral("Invocie")).contains(QStringLiteral("Invoice"))) return EXIT_FAILURE;
        const QJsonArray dictionary = BookProject::readObject(QDir(folder).filePath(QStringLiteral("dictionary.json")))
            .value(QStringLiteral("words")).toArray();
        if (dictionary.size() != 1 || dictionary.first().toString() != QStringLiteral("Invoice")) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_REVISION"));
        if (!tools.saveBookPage(folder, 0, QStringLiteral("MaenPDF temporary revision")) ||
            !tools.restoreBookRevision(folder, 0) ||
            tools.bookPage(folder, 0).value(QStringLiteral("text")).toString() != edited ||
            !tools.redoBookRevision(folder, 0) ||
            tools.bookPage(folder, 0).value(QStringLiteral("text")).toString() != QStringLiteral("MaenPDF temporary revision") ||
            !tools.restoreBookRevision(folder, 0) ||
            !tools.saveBookPage(folder, 0, QStringLiteral("New edit invalidates redo")) ||
            tools.redoBookRevision(folder, 0) ||
            !tools.restoreBookRevision(folder, 0) ||
            tools.bookPage(folder, 0).value(QStringLiteral("text")).toString() != edited) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_REPLACE"));
        int replacementCount = 0, changedPages = 0;
        if (!BookProject::replaceAll(folder, edited, QStringLiteral("MaenPDF replaced"), replacementCount, changedPages) ||
            replacementCount != 1 || changedPages != 1 ||
            !tools.restoreBookRevision(folder, 0) ||
            tools.bookPage(folder, 0).value(QStringLiteral("text")).toString() != edited) return EXIT_FAILURE;
        const QString secondRecordPath = BookProject::pagePath(folder, 1, QStringLiteral("json"));
        const QJsonObject secondRecord = BookProject::readObject(secondRecordPath);
        QJsonObject brokenRecord = secondRecord;
        brokenRecord.insert(QStringLiteral("index"), 99);
        if (!BookProject::writeObject(secondRecordPath, brokenRecord)) return EXIT_FAILURE;
        const QJsonObject firstBefore = BookProject::readObject(BookProject::pagePath(folder, 0, QStringLiteral("json")));
        if (BookProject::replaceAll(folder, edited, QStringLiteral("Unexpected replacement"), replacementCount, changedPages) ||
            replacementCount != 0 || changedPages != 0 ||
            BookProject::readObject(BookProject::pagePath(folder, 0, QStringLiteral("json"))) != firstBefore ||
            !BookProject::writeObject(secondRecordPath, secondRecord)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_SCOPED_REPLACEMENT"));
        const QVariantMap scope{{QStringLiteral("first"),1},{QStringLiteral("last"),1},
            {QStringLiteral("caseSensitive"),false},{QStringLiteral("wholeWord"),true},
            {QStringLiteral("skipReviewed"),false},{QStringLiteral("keepLayout"),true}};
        const QVariantMap planned=BookProject::previewReplacement(folder,QStringLiteral("EDITED"),QStringLiteral("corrected"),scope);
        if (planned.value(QStringLiteral("occurrences")).toInt()!=1 ||
            planned.value(QStringLiteral("pages")).toInt()!=1 ||
            BookProject::readObject(BookProject::pagePath(folder,0,QStringLiteral("json")))!=firstBefore ||
            !BookProject::searchBook(folder,QStringLiteral("edit"),false,true).value(QStringLiteral("hits")).toList().isEmpty())
            return EXIT_FAILURE;
        QVariantMap applyScope=scope;
        applyScope.insert(QStringLiteral("previewToken"),QStringLiteral("stale"));
        if (BookProject::replaceAll(folder,QStringLiteral("EDITED"),QStringLiteral("corrected"),replacementCount,changedPages,applyScope) ||
            replacementCount!=0 || changedPages!=0) return EXIT_FAILURE;
        applyScope.insert(QStringLiteral("previewToken"),planned.value(QStringLiteral("token")));
        if (!BookProject::replaceAll(folder,QStringLiteral("EDITED"),QStringLiteral("corrected"),replacementCount,changedPages,applyScope) ||
            replacementCount!=1 || changedPages!=1 ||
            !tools.restoreBookRevision(folder,0) ||
            tools.bookPage(folder,0).value(QStringLiteral("text")).toString()!=edited) return EXIT_FAILURE;
        if (!tools.markBookReviewed(folder,0,true)) return EXIT_FAILURE;
        QVariantMap protect=scope;
        protect.insert(QStringLiteral("skipReviewed"),true);
        const QVariantMap protectedPreview=BookProject::previewReplacement(folder,QStringLiteral("edited"),QStringLiteral("test"),protect);
        if (protectedPreview.value(QStringLiteral("occurrences")).toInt()!=0 ||
            protectedPreview.value(QStringLiteral("protectedPages")).toInt()!=1 ||
            !tools.markBookReviewed(folder,0,false)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_SAVE_TABLE"));
        QJsonArray styledTable=detected;
        QJsonObject tableRegion=styledTable.first().toObject();
        const QJsonObject tableStyle{{QStringLiteral("header"),true},{QStringLiteral("borders"),false},
            {QStringLiteral("direction"),QStringLiteral("rtl")},{QStringLiteral("alignment"),QStringLiteral("center")},
            {QStringLiteral("padding"),5},{QStringLiteral("widthPercent"),80},
            {QStringLiteral("fontSize"),13},{QStringLiteral("borderEighthPt"),8},
            {QStringLiteral("cellAlignment"),QStringLiteral("center")},{QStringLiteral("verticalAlignment"),QStringLiteral("center")},
            {QStringLiteral("headerFill"),QStringLiteral("#DCEEFF")},{QStringLiteral("bodyFill"),QStringLiteral("#FFFFFF")},
            {QStringLiteral("alternateFill"),QStringLiteral("#F2F2F2")},{QStringLiteral("textColor"),QStringLiteral("#123456")},
            {QStringLiteral("borderColor"),QStringLiteral("#445566")}};
        tableRegion.insert(QStringLiteral("tableStyle"),tableStyle);
        styledTable.replace(0,tableRegion);
        QJsonObject badTable=tableRegion;
        QJsonObject badTableStyle=tableStyle;
        badTableStyle.insert(QStringLiteral("padding"),13);
        badTable.insert(QStringLiteral("tableStyle"),badTableStyle);
        if (BookLayout::valid(QJsonArray{badTable}) ||
            !tools.saveBookLayout(folder,1,styledTable.toVariantList())) return EXIT_FAILURE;
        const QList<QPair<QString,QJsonValue>> badTableOptions{
            {QStringLiteral("widthPercent"),QJsonValue(24)},{QStringLiteral("fontSize"),QJsonValue(25)},
            {QStringLiteral("borderEighthPt"),QJsonValue(2.5)},{QStringLiteral("headerFill"),QJsonValue(QStringLiteral("red"))},
            {QStringLiteral("textColor"),QJsonValue(1)},{QStringLiteral("verticalAlignment"),QJsonValue(QStringLiteral("middle"))},
            {QStringLiteral("cellAlignment"),QJsonValue(QStringLiteral("justify"))}};
        for (const auto &pair:badTableOptions) {
            QJsonObject invalid=tableStyle;
            invalid.insert(pair.first,pair.second);
            QJsonObject region=tableRegion;
            region.insert(QStringLiteral("tableStyle"),invalid);
            if (BookLayout::valid(QJsonArray{region})) return EXIT_FAILURE;
        }
        QJsonArray formatted = BookLayout::plain(edited);
        QJsonObject paragraph = formatted.first().toObject();
        paragraph.insert(QStringLiteral("style"), QJsonObject{
            {QStringLiteral("family"), QStringLiteral("Arial")}, {QStringLiteral("size"), 18},
            {QStringLiteral("bold"), true}, {QStringLiteral("italic"), true},
            {QStringLiteral("underline"), true}, {QStringLiteral("color"), QStringLiteral("#174EA6")},
            {QStringLiteral("alignment"), QStringLiteral("center")},
            {QStringLiteral("linePercent"), 150}, {QStringLiteral("afterPt"), 12},
            {QStringLiteral("direction"), QStringLiteral("rtl")}, {QStringLiteral("beforePt"), 6},
            {QStringLiteral("leftPt"), 8}, {QStringLiteral("rightPt"), 10}, {QStringLiteral("firstPt"), -4},
            {QStringLiteral("strike"), true}, {QStringLiteral("highlight"), QStringLiteral("#FFF59D")},
            {QStringLiteral("keepLines"), true}, {QStringLiteral("pageBreakBefore"), true},
            {QStringLiteral("letterSpacingPt"), 1}});
        formatted.replace(0, paragraph);
        QJsonArray invalidSpacing = formatted;
        QJsonObject invalidParagraph = paragraph;
        QJsonObject invalidStyle = invalidParagraph.value(QStringLiteral("style")).toObject();
        invalidStyle.insert(QStringLiteral("linePercent"), 201);
        invalidParagraph.insert(QStringLiteral("style"), invalidStyle);
        invalidSpacing.replace(0, invalidParagraph);
        if (BookLayout::valid(invalidSpacing)) return EXIT_FAILURE;
        const QList<QPair<QString,QJsonValue>> invalidAdvanced{
            {QStringLiteral("direction"), QJsonValue(QStringLiteral("bad"))},
            {QStringLiteral("beforePt"), QJsonValue(37)}, {QStringLiteral("leftPt"), QJsonValue(73)},
            {QStringLiteral("rightPt"), QJsonValue(-1)}, {QStringLiteral("firstPt"), QJsonValue(-37)},
            {QStringLiteral("strike"), QJsonValue(1)}, {QStringLiteral("highlight"), QJsonValue(QStringLiteral("bad"))},
            {QStringLiteral("keepLines"), QJsonValue(1)}, {QStringLiteral("pageBreakBefore"), QJsonValue(1)},
            {QStringLiteral("letterSpacingPt"), QJsonValue(6)}};
        for (const auto &pair : invalidAdvanced) {
            QJsonObject bad = paragraph;
            QJsonObject style = bad.value(QStringLiteral("style")).toObject();
            style.insert(pair.first,pair.second);
            bad.insert(QStringLiteral("style"),style);
            if (BookLayout::valid(QJsonArray{bad})) return EXIT_FAILURE;
        }
        if (!tools.saveBookLayout(folder, 0, formatted.toVariantList())) return EXIT_FAILURE;
        const QString formattedPath = BookProject::pagePath(folder, 0, QStringLiteral("json"));
        const QJsonObject beforeFormatted = BookProject::readObject(formattedPath);
        if (!BookProject::replaceAll(folder, edited, QStringLiteral("Reviewed replacement"), replacementCount, changedPages))
            return EXIT_FAILURE;
        const QJsonObject afterFormatted = BookProject::readObject(formattedPath);
        if (!afterFormatted.value(QStringLiteral("layoutEdited")).toBool() ||
            afterFormatted.value(QStringLiteral("layout")).toArray().first().toObject().value(QStringLiteral("style")) !=
                beforeFormatted.value(QStringLiteral("layout")).toArray().first().toObject().value(QStringLiteral("style")) ||
            !tools.restoreBookRevision(folder, 0)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_INLINE_FORMAT"));
        QJsonObject inlineParagraph=BookLayout::plain(QStringLiteral("Alpha beta gamma")).first().toObject();
        const QJsonObject run{{QStringLiteral("start"),6},{QStringLiteral("length"),4},{QStringLiteral("bold"),true},{QStringLiteral("underline"),true}};
        inlineParagraph.insert(QStringLiteral("inlineRuns"),QJsonArray{run});
        QJsonArray inlineLayout{inlineParagraph};
        if (!BookLayout::valid(inlineLayout)) return EXIT_FAILURE;
        const QJsonArray originalRuns{run};
        const auto prefixInsert=BookLayout::remapInline(QStringLiteral("Alpha beta gamma"),QStringLiteral("New Alpha beta gamma"),originalRuns);
        const auto suffixEdit=BookLayout::remapInline(QStringLiteral("Alpha beta gamma"),QStringLiteral("Alpha beta delta"),originalRuns);
        const auto changedWord=BookLayout::remapInline(QStringLiteral("Alpha beta gamma"),QStringLiteral("Alpha zeta gamma"),originalRuns);
        if (prefixInsert.size()!=1 || prefixInsert.first().toObject().value(QStringLiteral("start")).toInt()!=10 ||
            suffixEdit!=originalRuns || !changedWord.isEmpty() ||
            BookLayout::remapInline(QStringLiteral("Alpha beta gamma"),QStringLiteral("Alpha beta gamma"),originalRuns)!=originalRuns) return EXIT_FAILURE;
        QJsonObject invalidRun=run;
        invalidRun.insert(QStringLiteral("start"),7);
        QJsonObject invalidInline=inlineParagraph;
        invalidInline.insert(QStringLiteral("inlineRuns"),QJsonArray{run,invalidRun});
        if (BookLayout::valid(QJsonArray{invalidInline})) return EXIT_FAILURE;
        invalidRun.insert(QStringLiteral("start"),0.5);
        invalidInline.insert(QStringLiteral("inlineRuns"),QJsonArray{invalidRun});
        if (BookLayout::valid(QJsonArray{invalidInline})) return EXIT_FAILURE;
        if (!tools.saveBookLayout(folder,0,inlineLayout.toVariantList()) ||
            !tools.markBookReviewed(folder,0,true)) return EXIT_FAILURE;
        const QJsonObject identicalLayout=BookProject::readObject(formattedPath);
        if (!tools.saveBookLayout(folder,0,inlineLayout.toVariantList()) ||
            BookProject::readObject(formattedPath)!=identicalLayout ||
            tools.saveBookLayout(folder,0,{}) ||
            !tools.markBookReviewed(folder,0,false)) return EXIT_FAILURE;
        if (!tools.saveBookPage(folder,0,QStringLiteral("New Alpha beta gamma"))) return EXIT_FAILURE;
        const QJsonObject preservedInline=BookProject::readObject(formattedPath);
        if (!preservedInline.value(QStringLiteral("layoutEdited")).toBool() ||
            preservedInline.value(QStringLiteral("layout")).toArray().first().toObject()
                .value(QStringLiteral("inlineRuns")).toArray()!=prefixInsert ||
            !tools.restoreBookRevision(folder,0)) return EXIT_FAILURE;
        const QVariantMap inlineSelection{{QStringLiteral("first"),1},{QStringLiteral("last"),1}};
        for (const QString &kind:{QStringLiteral("docx"),QStringLiteral("html"),QStringLiteral("epub"),QStringLiteral("odt"),QStringLiteral("pdf")})
            if (!tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("inline.")+kind),kind,inlineSelection)) return EXIT_FAILURE;
        if (!BookProject::replaceAll(folder,QStringLiteral("beta"),QStringLiteral("new word"),replacementCount,changedPages) ||
            BookProject::readObject(formattedPath).value(QStringLiteral("layout")).toArray().first().toObject().contains(QStringLiteral("inlineRuns")) ||
            !tools.restoreBookRevision(folder,0) || !tools.restoreBookRevision(folder,0)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_METADATA"));
        const QVariantMap details{{QStringLiteral("title"),QStringLiteral("MaenPDF & test book")},
            {QStringLiteral("author"),QStringLiteral("Test author")},{QStringLiteral("subject"),QStringLiteral("Test subject")}};
        if (!tools.saveBookMetadata(folder,details) ||
            tools.saveBookMetadata(folder,{{QStringLiteral("title"),QString(161,QLatin1Char('x'))}}) ||
            BookProject::manifest(folder).value(QStringLiteral("bookMetadata")).toObject()!=QJsonObject::fromVariantMap(details)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_EXPORT"));
        if (!tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("editable.docx")), QStringLiteral("docx")) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("digital.pdf")), QStringLiteral("pdf")) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("editable.txt")), QStringLiteral("txt")) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("editable.html")), QStringLiteral("html")) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("editable.epub")), QStringLiteral("epub")) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("editable.odt")), QStringLiteral("odt")) ||
            tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("source.pdf")), QStringLiteral("pdf"))) return EXIT_FAILURE;
        const QVariantMap selection{{QStringLiteral("first"), 1}, {QStringLiteral("last"), 1},
            {QStringLiteral("paper"), QStringLiteral("A5")}, {QStringLiteral("margin"), 12},
            {QStringLiteral("monochrome"), true}};
        const QString selectedPdf = QDir(folder).filePath(QStringLiteral("selected.pdf"));
        if (!tools.exportBook(folder, selectedPdf, QStringLiteral("pdf"), selection) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("selected.docx")), QStringLiteral("docx"), selection)) return EXIT_FAILURE;
        QPdfDocument selectedDocument;
        if (selectedDocument.load(selectedPdf) != QPdfDocument::Error::None || selectedDocument.pageCount() != 1 ||
            qAbs(selectedDocument.pagePointSize(0).width() - 148.0 * 72 / 25.4) > 2 ||
            qAbs(selectedDocument.pagePointSize(0).height() - 210.0 * 72 / 25.4) > 2) return EXIT_FAILURE;
        QVariantMap cleanPrint = selection;
        cleanPrint.insert(QStringLiteral("orientation"),QStringLiteral("landscape"));
        cleanPrint.insert(QStringLiteral("cleanEdition"),true);
        const QString cleanPdf=QDir(folder).filePath(QStringLiteral("clean-print.pdf"));
        if (!tools.exportBook(folder,cleanPdf,QStringLiteral("pdf"),cleanPrint) ||
            !tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("clean-print.docx")),QStringLiteral("docx"),cleanPrint) ||
            tools.bookPage(folder,0).value(QStringLiteral("layout")).toList()!=formatted.toVariantList()) return EXIT_FAILURE;
        QPdfDocument cleanDocument;
        if (cleanDocument.load(cleanPdf)!=QPdfDocument::Error::None || cleanDocument.pageCount()!=1 ||
            qAbs(cleanDocument.pagePointSize(0).width()-210.0*72/25.4)>2 ||
            qAbs(cleanDocument.pagePointSize(0).height()-148.0*72/25.4)>2) return EXIT_FAILURE;
        QVariantMap invalid = selection;
        invalid.insert(QStringLiteral("last"), 9999);
        if (tools.exportBook(folder, selectedPdf, QStringLiteral("pdf"), invalid)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_PUBLICATION"));
        const QVariantMap wordPublication{{QStringLiteral("runningHeader"),true},{QStringLiteral("headerText"),QStringLiteral("Book & header")},
            {QStringLiteral("headerAlign"),QStringLiteral("right")},{QStringLiteral("pageNumbers"),true},
            {QStringLiteral("footerAlign"),QStringLiteral("left")},{QStringLiteral("pageStart"),7},
            {QStringLiteral("numberFormat"),QStringLiteral("upperRoman")}};
        if (!tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("publication.docx")),QStringLiteral("docx"),wordPublication))
            return EXIT_FAILURE;
        QVariantMap invalidPublication=wordPublication;
        invalidPublication.insert(QStringLiteral("margin"),5);
        if (tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("invalid-publication.docx")),QStringLiteral("docx"),invalidPublication))
            return EXIT_FAILURE;
        const QVariantMap webPublication{{QStringLiteral("contents"),true},{QStringLiteral("sourceLabels"),true},
            {QStringLiteral("readingDirection"),QStringLiteral("rtl")},{QStringLiteral("documentLanguage"),QStringLiteral("ar")}};
        if (!tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("publication.html")),QStringLiteral("html"),webPublication))
            return EXIT_FAILURE;
        QVariantMap epubPublication=webPublication;
        epubPublication.remove(QStringLiteral("contents"));
        if (!tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("publication.epub")),QStringLiteral("epub"),epubPublication))
            return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_REGION_EDIT"));
        const QVariantList newRegions{
            QVariantMap{{QStringLiteral("type"), QStringLiteral("heading")}, {QStringLiteral("headingLevel"), 1}, {QStringLiteral("text"), QStringLiteral("Inserted paragraph")}},
            QVariantMap{{QStringLiteral("type"), QStringLiteral("table")}, {QStringLiteral("rows"),
                QVariantList{QVariantList{QStringLiteral("A"), QStringLiteral("B")},
                             QVariantList{QStringLiteral("C"), QStringLiteral("D")}}}}
        };
        if (!tools.saveBookLayout(folder, 0, newRegions) ||
            !tools.bookPage(folder,0).value(QStringLiteral("text")).toString().contains(QStringLiteral("Inserted paragraph")) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("new-regions.docx")), QStringLiteral("docx")) ||
            !tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("new-regions.epub")), QStringLiteral("epub")) ||
            !tools.restoreBookRevision(folder,0)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_SEARCH"));
        const QVariantMap search = BookProject::searchBook(folder, QStringLiteral("MAENPDF EDITED TEXT"), false);
        const QVariantList hits = search.value(QStringLiteral("hits")).toList();
        if (hits.isEmpty() || hits.first().toMap().value(QStringLiteral("index")).toInt() != 0 ||
            !BookProject::searchBook(folder, QStringLiteral("MAENPDF EDITED TEXT"), true)
                .value(QStringLiteral("hits")).toList().isEmpty() ||
            !BookProject::searchBook(folder, QStringLiteral(" "), false).isEmpty()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_FIGURE_SUGGESTION"));
        QImage illustratedFixture(480,480,QImage::Format_RGB32);
        illustratedFixture.fill(Qt::white);
        {
            QPainter painter(&illustratedFixture);
            painter.fillRect(QRect(96,132,144,144),QColor(70,90,100));
        }
        const QJsonArray fixtureWords{QJsonObject{{QStringLiteral("x"),24},{QStringLiteral("y"),48},
            {QStringLiteral("width"),120},{QStringLiteral("height"),24}}};
        const QVariantList proposals=BookProject::suggestFigures(illustratedFixture,fixtureWords,{});
        if (proposals.size()!=1 || proposals.first().toList().size()!=4 ||
            qAbs(proposals.first().toList().at(0).toDouble()-0.2)>0.03 ||
            qAbs(proposals.first().toList().at(2).toDouble()-0.3)>0.03 ||
            !BookProject::suggestFigures(illustratedFixture,fixtureWords,QJsonArray::fromVariantList(proposals)).isEmpty() ||
            !BookProject::suggestFigures(illustratedFixture,{},{}).isEmpty()) return EXIT_FAILURE;
        illustratedFixture.fill(Qt::white);
        if (!BookProject::suggestFigures(illustratedFixture,fixtureWords,{}).isEmpty()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_FIGURES"));
        if (!BookProject::addFigure(folder, 0, {0.1,0.1,0.35,0.35}) ||
            BookProject::addFigure(folder, 0, {0.9,0.9,0.3,0.3}) ||
            tools.bookPage(folder,0).value(QStringLiteral("figures")).toList().size() != 1) return EXIT_FAILURE;
        const QVariantList firstCrop{0.1,0.1,0.35,0.35}, secondCrop{0.45,0.1,0.25,0.25};
        const QVariantList reordered{QVariant(secondCrop), QVariant(firstCrop)};
        if (!tools.saveBookFigures(folder,0,reordered) ||
            tools.bookPage(folder,0).value(QStringLiteral("figures")).toList() != reordered ||
            tools.saveBookFigures(folder,0,{QVariant(QVariantList{0.9,0.9,0.5,0.5})}) ||
            tools.bookPage(folder,0).value(QStringLiteral("figures")).toList() != reordered ||
            !tools.saveBookFigures(folder,0,{QVariant(firstCrop)})) return EXIT_FAILURE;
        if (!tools.restoreBookRevision(folder,0) ||
            tools.bookPage(folder,0).value(QStringLiteral("figures")).toList()!=reordered ||
            !tools.redoBookRevision(folder,0) ||
            tools.bookPage(folder,0).value(QStringLiteral("figures")).toList()!=QVariantList{QVariant(firstCrop)}) return EXIT_FAILURE;
        for (const QString &format : {QStringLiteral("docx"), QStringLiteral("html"), QStringLiteral("epub"),
                                     QStringLiteral("odt"), QStringLiteral("pdf")})
            if (!tools.exportBook(folder, QDir(folder).filePath(QStringLiteral("illustrated.") + format), format))
                return EXIT_FAILURE;
        if (!BookProject::removeLastFigure(folder,0) ||
            !tools.bookPage(folder,0).value(QStringLiteral("figures")).toList().isEmpty()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_REVIEW_QUEUE"));
        const QString reviewPath = BookProject::pagePath(folder, 0, QStringLiteral("json"));
        QJsonObject reviewRecord = BookProject::readObject(reviewPath);
        reviewRecord.insert(QStringLiteral("lowConfidence"), 2);
        if (!BookProject::writeObject(reviewPath, reviewRecord)) return EXIT_FAILURE;
        auto flagged = [&]() {
            for (const QVariant &entry : BookProject::reviewQueue(folder))
                if (entry.toMap().value(QStringLiteral("index")).toInt() == 0) return true;
            return false;
        };
        if (!flagged() || !BookProject::markReviewed(folder, 0, true) || flagged() ||
            !tools.saveBookPage(folder, 0, QStringLiteral("Reviewed text changed")) || !flagged()) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_VERIFY_PDF"));
        QPdfDocument digital;
        if (digital.load(QDir(folder).filePath(QStringLiteral("digital.pdf"))) != QPdfDocument::Error::None ||
            !digital.getAllText(0).text().contains(edited)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_SOURCE_PUBLICATION"));
        QTemporaryDir publishTest;
        const QString publishName = QStringLiteral("source-12345678-1234-1234-1234-123456789abc.pdf");
        const QString publishDigest = BookProject::sourceDigest(retainedSource);
        if (!publishTest.isValid() ||
            BookProject::publishSourceVersion(retainedSource,publishTest.path(),QStringLiteral("../source.pdf"),publishDigest) ||
            BookProject::publishSourceVersion(retainedSource,publishTest.path(),publishName,QString(64,QLatin1Char('0'))) ||
            QFileInfo::exists(publishTest.filePath(publishName)) ||
            !BookProject::publishSourceVersion(retainedSource,publishTest.path(),publishName,publishDigest) ||
            BookProject::sourceDigest(publishTest.filePath(publishName)) != publishDigest ||
            BookProject::publishSourceVersion(retainedSource,publishTest.path(),publishName,publishDigest)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_CANCEL_RECOGNITION"));
        const QString cancelRecordPath = BookProject::pagePath(folder, 0, QStringLiteral("json"));
        const QJsonObject beforeCancel = BookProject::readObject(cancelRecordPath);
        bool cancelDelivered = false;
        bool pauseReported = false;
        const auto pauseSignal = QObject::connect(&tools, &PdfToolsService::operationFinished, &tools,
            [&](const QString &key, const QVariantList &) { if (key == QStringLiteral("book.done.paused")) pauseReported = true; });
        const auto cancelSignal = QObject::connect(&tools, &PdfToolsService::bookTiming, &tools,
            [&](int completed, int, qint64, qint64) {
                if (completed == 0) QTimer::singleShot(0, &tools, [&] { cancelDelivered = true; tools.cancelBookOcr(); });
            });
        const bool cancelOk = tools.recognizeBook(retainedSource, folder, QStringLiteral("eng+ara"), 150, false, 0);
        QObject::disconnect(cancelSignal);
        QObject::disconnect(pauseSignal);
        if (!cancelOk || !cancelDelivered || !pauseReported || BookProject::readObject(cancelRecordPath) != beforeCancel)
            return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_OUTPUT_ORDER"));
        const QVariantList originalOrder = tools.bookExportOrder(folder);
        if (originalOrder.size() != 2 || tools.saveBookExportOrder(folder, {}) ||
            tools.saveBookExportOrder(folder, {1, 1}) || tools.saveBookExportOrder(folder, {2}) ||
            tools.saveBookExportOrder(folder, {0.5}) || tools.bookExportOrder(folder) != originalOrder ||
            !tools.saveBookExportOrder(folder, {1})) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_EXPORT_PREFLIGHT"));
        const QJsonObject beforePreflight=BookProject::readObject(BookProject::pagePath(folder,1,QStringLiteral("json")));
        const QVariantMap readiness=BookProject::exportReadiness(folder,1,1);
        if (readiness.value(QStringLiteral("count")).toInt()!=1 ||
            readiness.value(QStringLiteral("invalid")).toInt()!=0 ||
            readiness.value(QStringLiteral("missing")).toInt()!=0 ||
            !BookProject::exportReadiness(folder,1,2).isEmpty() ||
            BookProject::readObject(BookProject::pagePath(folder,1,QStringLiteral("json")))!=beforePreflight)
            return EXIT_FAILURE;
        const QString processedName=QStringLiteral("page-000002.processed-00000000-0000-4000-8000-000000000001.png");
        const QString processedPath=QDir(folder).filePath(processedName);
        QJsonObject processedRecord=beforePreflight;
        processedRecord.insert(QStringLiteral("processedFile"),processedName);
        if (!QFile::copy(BookProject::pagePath(folder,1,QStringLiteral("png")),processedPath) ||
            !BookProject::writeObject(BookProject::pagePath(folder,1,QStringLiteral("json")),processedRecord) ||
            BookProject::exportReadiness(folder,1,1).value(QStringLiteral("processedMissing")).toInt()!=0)
            return EXIT_FAILURE;
        QFile processedImage(processedPath);
        if (!processedImage.open(QIODevice::ReadOnly)) return EXIT_FAILURE;
        const QByteArray processedBytes=processedImage.readAll();
        processedImage.close();
        if (processedBytes.size()<=33 || !processedImage.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
            processedImage.write(processedBytes.left(33))!=33) return EXIT_FAILURE;
        processedImage.close();
        if (BookProject::exportReadiness(folder,1,1).value(QStringLiteral("processedMissing")).toInt()!=1 ||
            !processedImage.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
            processedImage.write(processedBytes)!=processedBytes.size()) return EXIT_FAILURE;
        processedImage.close();
        if (!BookProject::writeObject(BookProject::pagePath(folder,1,QStringLiteral("json")),beforePreflight) ||
            !QFile::remove(processedPath)) return EXIT_FAILURE;
        if (!tools.markBookReviewed(folder,1,false)) return EXIT_FAILURE;
        const QString strictPath=QDir(folder).filePath(QStringLiteral("strict-export.txt"));
        const QVariantMap strictOptions{{QStringLiteral("requireReviewed"),true}};
        if (tools.exportBook(folder,strictPath,QStringLiteral("txt"),strictOptions) ||
            QFileInfo::exists(strictPath) ||
            !tools.markBookReviewed(folder,1,true) ||
            !tools.exportBook(folder,strictPath,QStringLiteral("txt"),strictOptions) ||
            tools.exportBook(folder,strictPath,QStringLiteral("txt"),{{QStringLiteral("first"),1.5}}) ||
            tools.exportBook(folder,strictPath,QStringLiteral("txt"),{{QStringLiteral("requireReviewed"),QStringLiteral("true")}}) ||
            !tools.markBookReviewed(folder,1,beforePreflight.value(QStringLiteral("reviewed")).toBool()))
            return EXIT_FAILURE;
        const QString orderedTxt = QDir(folder).filePath(QStringLiteral("ordered.txt"));
        if (!tools.exportBook(folder, orderedTxt, QStringLiteral("txt"))) return EXIT_FAILURE;
        QFile orderedFile(orderedTxt);
        if (!orderedFile.open(QIODevice::ReadOnly) || QString::fromUtf8(orderedFile.readAll()) !=
            BookProject::page(folder,1).value(QStringLiteral("text")).toString()) return EXIT_FAILURE;
        orderedFile.close();
        checkpoint(QStringLiteral("BOOK_SMOKE_IMAGE_EXPORT"));
        const QString imageArchive=QDir(folder).filePath(QStringLiteral("ordered-images.zip"));
        const QJsonObject imageBefore=BookProject::readObject(BookProject::pagePath(folder,1,QStringLiteral("json")));
        QTemporaryDir imageRoundtrip;
        QStringList exportedImages;
        QHash<QString,QString> exportedNames;
        if (!imageRoundtrip.isValid() ||
            !tools.exportBook(folder,imageArchive,QStringLiteral("zip")) ||
            !BookArchive::extractImages(imageArchive,imageRoundtrip.path(),exportedImages,{},&exportedNames) ||
            exportedImages.size()!=1 ||
            exportedNames.value(exportedImages.first())!=QStringLiteral("page-000001.png") ||
            QImage(exportedImages.first())!=QImage(BookProject::pagePath(folder,1,QStringLiteral("png"))) ||
            BookProject::readObject(BookProject::pagePath(folder,1,QStringLiteral("json")))!=imageBefore ||
            tools.exportBook(folder,imageArchive,QStringLiteral("zip"),{{QStringLiteral("last"),2}})) return EXIT_FAILURE;
        const QString monoArchive=QDir(folder).filePath(QStringLiteral("mono-images.zip"));
        if (!tools.exportBook(folder,monoArchive,QStringLiteral("zip"),
            {{QStringLiteral("processedImages"),true},{QStringLiteral("monochrome"),true}})) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_APPEND"));
        const QJsonObject beforeAppend = BookProject::manifest(folder);
        const int beforeCount = beforeAppend.value(QStringLiteral("pageCount")).toInt();
        const QJsonObject beforePage = BookProject::readObject(BookProject::pagePath(folder,0,QStringLiteral("json")));
        QPdfDocument sourceBeforeAppend, sourceAddition;
        if (sourceBeforeAppend.load(retainedSource)!=QPdfDocument::Error::None ||
            sourceAddition.load(launchArguments.at(2))!=QPdfDocument::Error::None) return EXIT_FAILURE;
        if (!tools.appendBookPdf(folder, launchArguments.at(2))) return EXIT_FAILURE;
        const QJsonObject afterAppend = BookProject::manifest(folder);
        const QString afterSource = BookProject::projectSource(folder,afterAppend);
        QPdfDocument mergedAppend;
        if (mergedAppend.load(afterSource)!=QPdfDocument::Error::None ||
            mergedAppend.pageCount()!=sourceBeforeAppend.pageCount()+sourceAddition.pageCount()) return EXIT_FAILURE;
        for (int page=0;page<sourceBeforeAppend.pageCount();++page) {
            const QSizeF beforeSize=sourceBeforeAppend.pagePointSize(page),afterSize=mergedAppend.pagePointSize(page);
            if (qAbs(beforeSize.width()-afterSize.width())>.1 || qAbs(beforeSize.height()-afterSize.height())>.1 ||
                sourceBeforeAppend.getAllText(page).text().simplified()!=mergedAppend.getAllText(page).text().simplified())
                return EXIT_FAILURE;
        }
        for (int page=0;page<sourceAddition.pageCount();++page) {
            const QSizeF beforeSize=sourceAddition.pagePointSize(page),afterSize=mergedAppend.pagePointSize(sourceBeforeAppend.pageCount()+page);
            if (qAbs(beforeSize.width()-afterSize.width())>.1 || qAbs(beforeSize.height()-afterSize.height())>.1 ||
                sourceAddition.getAllText(page).text().simplified()!=
                    mergedAppend.getAllText(sourceBeforeAppend.pageCount()+page).text().simplified()) return EXIT_FAILURE;
        }
        mergedAppend.close();
        sourceAddition.close();
        sourceBeforeAppend.close();
        if (afterAppend.value(QStringLiteral("pageCount")).toInt() != beforeCount * 2 ||
            afterAppend.value(QStringLiteral("sourceVersion")).toString().isEmpty() ||
            BookProject::sourceDigest(afterSource) != afterAppend.value(QStringLiteral("sha256")).toString() ||
            BookProject::readObject(BookProject::pagePath(folder,0,QStringLiteral("json"))) != beforePage ||
            BookProject::page(folder,beforeCount).isEmpty() ||
            BookProject::sourceDigest(retainedSource) != beforeAppend.value(QStringLiteral("sha256")).toString() ||
            tools.exportBook(folder, afterSource, QStringLiteral("pdf")) ||
            tools.appendBookPdf(folder,afterSource)) return EXIT_FAILURE;
        if (tools.bookExportOrder(folder) != QVariantList{1, 2, 3} ||
            !tools.saveBookExportOrder(folder, {0, 1, 2, 3})) return EXIT_FAILURE;
        const QVariantMap noBreaks{{QStringLiteral("pageBreaks"), false}};
        if (!tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("flow.docx")),QStringLiteral("docx"),noBreaks) ||
            !tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("flow.html")),QStringLiteral("html"),noBreaks) ||
            !tools.exportBook(folder,QDir(folder).filePath(QStringLiteral("flow.txt")),QStringLiteral("txt"),noBreaks)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_APPEND_PHOTOS"));
        const QJsonObject beforePhotoAppend = BookProject::manifest(folder);
        const QJsonObject savedFirstPage = BookProject::readObject(BookProject::pagePath(folder,0,QStringLiteral("json")));
        const int beforePhotoCount = beforePhotoAppend.value(QStringLiteral("pageCount")).toInt();
        // A pre-existing orphan must block append, but the append's own temporary
        // photos-XXXXXX staging directory must not be mistaken for an orphan.
        const QString orphanBeforeAppend=QDir(folder).filePath(QStringLiteral("photos-ZZZ999"));
        if (!QDir(folder).mkdir(QStringLiteral("photos-ZZZ999")) ||
            tools.appendBookImages(folder,{BookProject::pagePath(folder,0,QStringLiteral("png"))}) ||
            BookProject::manifest(folder)!=beforePhotoAppend ||
            !QDir().rmdir(orphanBeforeAppend) ||
            tools.appendBookImages(folder,{QDir(folder).filePath(QStringLiteral("missing-photo.png"))}) ||
            BookProject::manifest(folder) != beforePhotoAppend ||
            !tools.appendBookImages(folder,{BookProject::pagePath(folder,0,QStringLiteral("png"))})) return EXIT_FAILURE;
        const QJsonObject afterPhotoAppend = BookProject::manifest(folder);
        const QVariantMap photoAudit=BookProject::auditProject(folder);
        if (photoAudit.value(QStringLiteral("appendedBatchCount")).toInt()!=1 ||
            photoAudit.value(QStringLiteral("appendedPhotoCount")).toInt()!=1 ||
            photoAudit.value(QStringLiteral("appendedPhotoPages")).toInt()!=1 ||
            afterPhotoAppend.value(QStringLiteral("pageCount")).toInt() != beforePhotoCount+1 ||
            BookProject::page(folder,beforePhotoCount).isEmpty() ||
            BookProject::readObject(BookProject::pagePath(folder,0,QStringLiteral("json"))) != savedFirstPage ||
            BookProject::sourceDigest(BookProject::projectSource(folder,afterPhotoAppend)) != afterPhotoAppend.value(QStringLiteral("sha256")).toString() ||
            tools.bookExportOrder(folder).size() != beforePhotoCount+1 ||
            !BookProject::verifyAppendedPhotoBatches(folder,afterPhotoAppend) ||
            !BookProject::auditProject(folder).value(QStringLiteral("appendedPhotosValid")).toBool()) return EXIT_FAILURE;
        const QJsonArray batches = afterPhotoAppend.value(QStringLiteral("appendedPhotoBatches")).toArray();
        if (batches.size() != 1) return EXIT_FAILURE;
        const QString batchFolder = QDir(folder).filePath(batches.first().toObject().value(QStringLiteral("folder")).toString());
        const QString batchIndex = QDir(batchFolder).filePath(QStringLiteral("originals/index.json"));
        const QJsonArray photos = BookProject::readObject(batchIndex).value(QStringLiteral("photos")).toArray();
        if (photos.size() != 1) return EXIT_FAILURE;
        const QString photoPath = QDir(batchFolder).filePath(QStringLiteral("originals/") + photos.first().toObject().value(QStringLiteral("file")).toString());
        if (BookProject::sourceDigest(photoPath) != BookProject::sourceDigest(BookProject::pagePath(folder,0,QStringLiteral("png"))) ||
            tools.exportBook(folder,QDir(batchFolder).filePath(QStringLiteral("protected.txt")),QStringLiteral("txt"))) return EXIT_FAILURE;
        QFile tamperedPhoto(photoPath);
        if (!tamperedPhoto.open(QIODevice::Append) || tamperedPhoto.write("x",1) != 1) return EXIT_FAILURE;
        tamperedPhoto.close();
        const QJsonObject protectedManifest=BookProject::manifest(folder);
        if (BookProject::auditProject(folder).value(QStringLiteral("appendedPhotosValid")).toBool() ||
            tools.appendBookImages(folder,{BookProject::pagePath(folder,0,QStringLiteral("png"))}) ||
            BookProject::manifest(folder)!=protectedManifest) return EXIT_FAILURE;
        if (!tamperedPhoto.open(QIODevice::ReadWrite) || !tamperedPhoto.resize(tamperedPhoto.size()-1)) return EXIT_FAILURE;
        tamperedPhoto.close();
        if (!BookProject::verifyAppendedPhotoBatches(folder,afterPhotoAppend)) return EXIT_FAILURE;
        const QString unexpectedBatchFile=QDir(batchFolder).filePath(QStringLiteral("originals/unindexed.bin"));
        QFile unexpected(unexpectedBatchFile);
        if (!unexpected.open(QIODevice::WriteOnly) || unexpected.write("unindexed",9)!=9) return EXIT_FAILURE;
        unexpected.close();
        if (BookProject::verifyAppendedPhotoBatches(folder,afterPhotoAppend) ||
            BookProject::auditProject(folder).value(QStringLiteral("appendedPhotosValid")).toBool() ||
            !QFile::remove(unexpectedBatchFile) ||
            !BookProject::verifyAppendedPhotoBatches(folder,afterPhotoAppend)) return EXIT_FAILURE;
        const QString orphanBatch=QDir(folder).filePath(QStringLiteral("photos-ZZZ999"));
        if (QFileInfo::exists(orphanBatch) || !QDir(folder).mkdir(QStringLiteral("photos-ZZZ999")) ||
            BookProject::verifyAppendedPhotoBatches(folder,afterPhotoAppend) ||
            !QDir().rmdir(orphanBatch) ||
            !BookProject::verifyAppendedPhotoBatches(folder,afterPhotoAppend)) return EXIT_FAILURE;
        checkpoint(QStringLiteral("BOOK_SMOKE_APPEND_ZIP"));
        // The earlier raster export is a valid ZIP; append it to the existing project.
        const QJsonObject zipBefore=BookProject::manifest(folder);
        const int zipOldCount=zipBefore.value(QStringLiteral("pageCount")).toInt();
        const QJsonObject oldEdit=BookProject::readObject(BookProject::pagePath(folder,0,QStringLiteral("json")));
        if (tools.appendBookZip(folder,QDir(folder).filePath(QStringLiteral("missing.zip"))) ||
            BookProject::manifest(folder)!=zipBefore ||
            !tools.appendBookZip(folder,imageArchive)) return EXIT_FAILURE;
        const QJsonObject zipAfter=BookProject::manifest(folder);
        const QJsonArray zipBatches=zipAfter.value(QStringLiteral("appendedPhotoBatches")).toArray();
        if (zipBatches.size()!=2 || zipAfter.value(QStringLiteral("pageCount")).toInt()!=zipOldCount+1 ||
            BookProject::readObject(BookProject::pagePath(folder,0,QStringLiteral("json")))!=oldEdit ||
            BookProject::page(folder,zipOldCount).isEmpty() ||
            !BookProject::verifyAppendedPhotoBatches(folder,zipAfter)) return EXIT_FAILURE;
        const QDir zipFolder(QDir(folder).filePath(zipBatches.last().toObject().value(QStringLiteral("folder")).toString()));
        const QJsonArray zipPhotos=BookProject::readObject(zipFolder.filePath(QStringLiteral("originals/index.json")))
            .value(QStringLiteral("photos")).toArray();
        if (zipPhotos.size()!=1 || zipPhotos.first().toObject().value(QStringLiteral("name")).toString()!=
                QStringLiteral("page-000001.png")) return EXIT_FAILURE;
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("BOOK_SMOKE_PASS"));
        return EXIT_SUCCESS;
    }
    if (launchArguments.value(1) == QStringLiteral("--batch-images-smoke")) {
        PdfToolsService tools;
        const bool passed = runBatchImagesSmoke(tools);
        AppLogger::write(passed ? QStringLiteral("INFO") : QStringLiteral("ERROR"),
                         passed ? QStringLiteral("BATCH_IMAGES_SMOKE_PASS") : QStringLiteral("BATCH_IMAGES_SMOKE_FAILED"));
        return passed ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (launchArguments.value(1) == QStringLiteral("--ocr-smoke")) {
        PdfToolsService tools;
        QObject::connect(&tools, &PdfToolsService::operationFailed, &app,
                         [](const QString &key, const QVariantList &) {
                             AppLogger::write(QStringLiteral("ERROR"), key);
                         });
        if (launchArguments.size() != 4 ||
            !runOcrSmoke(tools, launchArguments.at(2), launchArguments.at(3))) {
            AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("OCR_SMOKE_FAILED"));
            return EXIT_FAILURE;
        }
        AppLogger::write(QStringLiteral("INFO"), QStringLiteral("OCR_SMOKE_PASS"));
        return EXIT_SUCCESS;
    }

#ifdef Q_OS_WIN
    // Use Qt's accelerated renderer by default. Software rendering is kept as a
    // deterministic safe mode for old/broken GPU drivers. A startup marker lets
    // the next launch recover automatically if the previous graphics startup
    // terminated before the first window was created.
    const QString graphicsMarker = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                                       .filePath(QStringLiteral("graphics-startup.pending"));
    QDir().mkpath(QFileInfo(graphicsMarker).dir().absolutePath());
    const bool commandSafe = QCoreApplication::arguments().contains(QStringLiteral("--safe-graphics"));
    const bool previousGraphicsStartupFailed = QFileInfo::exists(graphicsMarker);
    const bool safeGraphics = commandSafe || previousGraphicsStartupFailed
        || QSettings().value(QStringLiteral("performance/safeGraphics"), false).toBool();
    if (safeGraphics) {
        qputenv("QT_QUICK_BACKEND", QByteArrayLiteral("software"));
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    }
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QFile marker(graphicsMarker);
    if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        marker.write("pending\n");
        marker.close();
    }
#else
    const QString graphicsMarker;
#endif

    // Make startup independent of how the process was launched (desktop
    // shortcut, Start menu, Explorer, terminal, file association, etc.).
    QDir::setCurrent(QCoreApplication::applicationDirPath());

    AppLogger::write(QStringLiteral("INFO"),
                     QStringLiteral("MaenPDF %1 startup; Qt %2; appDir=%3; cwd=%4; QT_QUICK_BACKEND=%5")
                         .arg(QCoreApplication::applicationVersion(), QString::fromLatin1(qVersion()),
                              QCoreApplication::applicationDirPath(),
                              QDir::currentPath(),
                              qEnvironmentVariable("QT_QUICK_BACKEND")));

    QGuiApplication::setWindowIcon(
        QIcon(QStringLiteral(":/qt/qml/PDFStudio/assets/maenpdf-logo.svg")));

    LanguageManager languageManager;
    AppSettings appSettings;
    DocumentManager documentManager(&appSettings);
    PdfToolsService pdfTools;
    PrintService printService;
    WebPdfImporter webPdfImporter;
    UpdateManager updateManager;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("documentManager"), &documentManager);
    engine.rootContext()->setContextProperty(QStringLiteral("appSettings"), &appSettings);
    engine.rootContext()->setContextProperty(QStringLiteral("pdfTools"), &pdfTools);
    engine.rootContext()->setContextProperty(QStringLiteral("printService"), &printService);
    engine.rootContext()->setContextProperty(QStringLiteral("i18n"), &languageManager);
    engine.rootContext()->setContextProperty(QStringLiteral("webPdfImporter"), &webPdfImporter);
    engine.rootContext()->setContextProperty(QStringLiteral("updateManager"), &updateManager);
    engine.addImageProvider(QStringLiteral("maenpdf"),
                            new SessionImageProvider(&documentManager));

    engine.loadFromModule(QStringLiteral("PDFStudio"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty()) {
        showStartupFailure(QStringLiteral(
            "The main interface could not be created. This is usually caused by "
            "a missing Qt runtime/plugin or a QML startup error."));
        return EXIT_FAILURE;
    }

    AppLogger::write(QStringLiteral("INFO"), QStringLiteral("Main window created successfully"));
#ifdef Q_OS_WIN
    QFile::remove(graphicsMarker);
#endif

    if (launchArguments.size() > 1) {
        const QString firstArgument = launchArguments.at(1);
        if (firstArgument == QStringLiteral("--interaction-smoke")) {
            if (launchArguments.size() < 3 || !documentManager.openDocument(launchArguments.at(2))) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_OPEN_FAILED"));
                return EXIT_FAILURE;
            }
            if (!engine.rootObjects().isEmpty())
                engine.rootObjects().first()->setProperty("homeVisible", false);

            PdfDocument *document = documentManager.currentPdfDocument();
            if (!document || document->pageCount() < 3) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_PAGE_COUNT_FAILED"));
                return EXIT_FAILURE;
            }

            const QVariantMap selection = document->textSelection(0, 0.02, 0.02, 0.98, 0.98);
            const QVariantList selectionRects = selection.value(QStringLiteral("rects")).toList();
            if (!selection.value(QStringLiteral("valid")).toBool() || selectionRects.isEmpty()) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_TEXT_SELECTION_FAILED"));
                return EXIT_FAILURE;
            }

            document->addHighlightRects(0, selectionRects, QStringLiteral("#FFD54F"), 42);
            const QString insertedTextId = document->addText(0, 0.20, 0.30, QStringLiteral("interaction text"), 18);
            if (insertedTextId.isEmpty() || document->textAnnotations(0).isEmpty()
                || !document->deleteTextAnnotation(0, insertedTextId) || !document->textAnnotations(0).isEmpty()) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_TEXT_DELETE_FAILED"));
                return EXIT_FAILURE;
            }
            const QString editableTextId = document->addText(0, 0.18, 0.38, QStringLiteral("movable text"), 18);
            if (editableTextId.isEmpty()
                || !document->updateTextAnnotation(0, editableTextId, QStringLiteral("movable text"), 0.22, 0.40, 24, 0, 7)
                || !document->moveTextAnnotation(0, editableTextId, 0.28, 0.44)
                || !document->resizeTextAnnotation(0, editableTextId, 28)) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_TEXT_EDIT_FAILED"));
                return EXIT_FAILURE;
            }
            const QVariantMap editedText = document->textAnnotation(0, editableTextId);
            if (editedText.value(QStringLiteral("fontSize")).toInt() != 28
                || editedText.value(QStringLiteral("strikeLength")).toInt() != 7) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_TEXT_STATE_FAILED"));
                return EXIT_FAILURE;
            }

            const QString formText = document->addFormField(0, QStringLiteral("text"), 0.10, 0.62, 0.28, 0.05);
            const QString formCheck = document->addFormField(0, QStringLiteral("checkbox"), 0.10, 0.70, 0.045, 0.045);
            const QString formRadio = document->addFormField(0, QStringLiteral("radio"), 0.18, 0.70, 0.045, 0.045);
            const QString formDrop = document->addFormField(0, QStringLiteral("dropdown"), 0.28, 0.70, 0.28, 0.05);
            if (formText.isEmpty() || formCheck.isEmpty() || formRadio.isEmpty() || formDrop.isEmpty()
                || !document->updateFormField(0, formText, QStringLiteral("John Doe"), false, 0)
                || !document->updateFormField(0, formCheck, QString(), true, 0)
                || !document->updateFormField(0, formRadio, QString(), true, 0)
                || !document->updateFormField(0, formDrop, QString(), false, 1)
                || document->formAnnotations(0).size() < 4) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_FORMS_FAILED"));
                return EXIT_FAILURE;
            }

            if (!document->canUndo()) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_UNDO_MISSING"));
                return EXIT_FAILURE;
            }
            document->undo();
            if (!document->canRedo()) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_REDO_MISSING"));
                return EXIT_FAILURE;
            }
            document->redo();

            document->addInkStyled(0, QVariantList{0.15, 0.20, 0.30, 0.24, 0.45, 0.21},
                                   QStringLiteral("#2563EB"), 0.004, 100);
            document->addHighlightInkStyled(0, QVariantList{0.18, 0.27, 0.32, 0.28, 0.48, 0.27},
                                            QStringLiteral("#81C784"), 0.018, 34);
            document->addRedaction(1, 0.12, 0.12, 0.22, 0.08);
            document->cropPage(2, 0.05, 0.05, 0.90, 0.90);
            document->setCurrentPage(2);

            // Stress the committed ink path with a realistic long stroke. The
            // live QML path is incremental; this catches regressions in the
            // backend/undo overlay commit without requiring GUI automation.
            QVariantList longStroke;
            longStroke.reserve(4000);
            for (int i = 0; i < 2000; ++i) {
                const double t = i / 1999.0;
                longStroke << (0.08 + 0.84 * t) << (0.50 + 0.08 * qSin(t * 24.0));
            }
            QElapsedTimer inkTimer;
            inkTimer.start();
            document->addInkStyled(0, longStroke, QStringLiteral("#2563EB"), 0.003, 100);
            const qint64 inkMs = inkTimer.elapsed();
            AppLogger::write(QStringLiteral("INFO"), QStringLiteral("INTERACTION_SMOKE_LONG_INK_MS=%1").arg(inkMs));
            if (inkMs > 5000) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_LONG_INK_TOO_SLOW"));
                return EXIT_FAILURE;
            }

            if (!document->modified() || document->currentPage() != 2 || !document->canUndo()) {
                AppLogger::write(QStringLiteral("FATAL"), QStringLiteral("INTERACTION_SMOKE_EDIT_STATE_FAILED"));
                return EXIT_FAILURE;
            }

            AppLogger::write(QStringLiteral("INFO"), QStringLiteral("INTERACTION_SMOKE_PASS"));
            QTimer::singleShot(250, &app, [&app] { app.quit(); });
        } else {
            const bool opened = documentManager.openDocument(firstArgument);
            if (opened && !engine.rootObjects().isEmpty())
                engine.rootObjects().first()->setProperty("homeVisible", false);
        }
    }

    return app.exec();
}
