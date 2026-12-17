#include "PdfToolsService.h"
#include "MemoryPolicy.h"
#include "BookProject.h"
#include "BookLayout.h"
#include "BookArchive.h"
#include "PdfPagePlan.h"
#include <QJsonArray>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QUuid>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QCollator>
#include <QLocale>
#include <QSaveFile>
#include <QPageLayout>
#include <algorithm>
#include <QPainter>
#include <QPageSize>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QDateTime>
#include <QUrl>
#include <QtMath>
#include <utility>
#include <cmath>
#include <QtConcurrent>
#include <QPointer>
#include <QMetaObject>

namespace {

QString findProviderExecutable(const QStringList &relativeCandidates, const QString &systemName) {
    const QDir appDir(QCoreApplication::applicationDirPath());
    for (const QString &relative : relativeCandidates) {
        const QString candidate = appDir.filePath(relative);
        if (QFileInfo::exists(candidate))
            return QFileInfo(candidate).absoluteFilePath();
#ifdef Q_OS_WIN
        if (!candidate.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) && QFileInfo::exists(candidate + QStringLiteral(".exe")))
            return QFileInfo(candidate + QStringLiteral(".exe")).absoluteFilePath();
#endif
    }
    return QStandardPaths::findExecutable(systemName);
}

bool contentUri(const QString &path) {
    return QUrl(path).scheme().compare(QStringLiteral("content"),Qt::CaseInsensitive)==0;
}
QString stageContentArchive(const QString &uri,QTemporaryDir &stage,const std::function<bool()> &cancelled) {
    if (!stage.isValid()) return {};
    QFile source(uri);
    if (!source.open(QIODevice::ReadOnly)) return {};
    const QString path=stage.filePath(QStringLiteral("selected.zip"));
    return BookArchive::copyBounded(source,path,8LL*1024*1024*1024,cancelled)?path:QString();
}
QString ensurePdfSuffix(QString path) {
    if (!path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    return path;
}

bool ensureParent(const QString &path) {
    QFileInfo info(path);
    QDir dir = info.dir();
    return dir.exists() || dir.mkpath(QStringLiteral("."));
}
constexpr qint64 maxPdfToolBytes=8LL*1024*1024*1024;
bool safeLocalPdfTarget(const QString &input,const QString &output) {
    const QFileInfo source(input),target(output);
    return !output.isEmpty() && !target.isSymLink() &&
        (!target.exists() || target.isFile()) &&
        (source.canonicalFilePath().isEmpty() ||
         source.canonicalFilePath()!=target.canonicalFilePath()) &&
        ensureParent(output);
}
bool publishLocalPdf(const QString &candidate,const QString &output) {
    const QFileInfo source(candidate),target(output);
    if (!source.isFile() || source.isSymLink() || source.size()<=0 ||
        source.size()>maxPdfToolBytes || !safeLocalPdfTarget(candidate,output)) return false;
    QFile input(candidate);
    QSaveFile destination(output);
    destination.setDirectWriteFallback(false);
    return input.open(QIODevice::ReadOnly) && destination.open(QIODevice::WriteOnly) &&
        BookArchive::copyExact(input,destination,source.size()) && destination.commit();
}
bool verifyPdfPageRange(QPdfDocument &source,int sourceFirst,QPdfDocument &candidate,int candidateFirst,
                         int count,qint64 &characters) {
    if (sourceFirst<0 || candidateFirst<0 || count<1 ||
        sourceFirst>source.pageCount()-count || candidateFirst>candidate.pageCount()-count) return false;
    for (int offset=0;offset<count;++offset) {
        const QSizeF a=source.pagePointSize(sourceFirst+offset),b=candidate.pagePointSize(candidateFirst+offset);
        if (!a.isValid() || !b.isValid() || qAbs(a.width()-b.width())>.1 ||
            qAbs(a.height()-b.height())>.1) return false;
        const QString expected=source.getAllText(sourceFirst+offset).text().simplified();
        const QString actual=candidate.getAllText(candidateFirst+offset).text().simplified();
        characters+=expected.size()+actual.size();
        if (characters>64LL*1024*1024 || expected!=actual) return false;
    }
    return true;
}
bool verifyPdfPages(QPdfDocument &original,QPdfDocument &candidate) {
    if (original.pageCount()<1 || original.pageCount()>100000 ||
        original.pageCount()!=candidate.pageCount()) return false;
    qint64 characters=0;
    return verifyPdfPageRange(original,0,candidate,0,original.pageCount(),characters);
}
}

PdfToolsService::PdfToolsService(QObject *parent) : QObject(parent) {
    refreshProviders();
}

void PdfToolsService::refreshProviders() {
    const QString oldQpdf = m_qpdf;
    const QString oldTesseract = m_tesseract;
    const QString oldSoffice = m_soffice;
    m_qpdf = findProviderExecutable({QStringLiteral("tools/qpdf/qpdf"), QStringLiteral("providers/qpdf/qpdf")}, QStringLiteral("qpdf"));
    m_tesseract = findProviderExecutable({QStringLiteral("tools/tesseract/tesseract"), QStringLiteral("providers/tesseract/tesseract")}, QStringLiteral("tesseract"));
    m_soffice = findProviderExecutable({QStringLiteral("tools/libreoffice/program/soffice"), QStringLiteral("providers/libreoffice/program/soffice")}, QStringLiteral("soffice"));
    if (m_qpdf != oldQpdf || m_tesseract != oldTesseract || m_soffice != oldSoffice)
        emit providersChanged();
}

QVariantMap PdfToolsService::providers() const {
    return {
        {QStringLiteral("qpdf"), !m_qpdf.isEmpty()},
        {QStringLiteral("tesseract"), !m_tesseract.isEmpty()},
        {QStringLiteral("libreOffice"), !m_soffice.isEmpty()},
        {QStringLiteral("localOnly"), true},
        {QStringLiteral("cloud"), false}
    };
}

QString PdfToolsService::normalizePath(const QString &path) const {
    const QString nativePath = QDir::fromNativeSeparators(path);
    if (QDir::isAbsolutePath(nativePath))
        return QFileInfo(nativePath).absoluteFilePath();
    const QUrl url(path);
    if (url.isLocalFile())
        return QFileInfo(url.toLocalFile()).absoluteFilePath();
    if (url.scheme().isEmpty())
        return QFileInfo(path).absoluteFilePath();
    return {};
}

void PdfToolsService::fail(const QString &key, const QVariantList &args) {
    emit operationFailed(key, args);
}

void PdfToolsService::done(const QString &key, const QVariantList &args) {
    emit operationFinished(key, args);
}

bool PdfToolsService::runProcess(const QString &program, const QStringList &arguments, int timeoutMs,
                                 QByteArray *standardOutput, QByteArray *standardError, int *exitCode, bool cancellable) const {
    if (exitCode) *exitCode = -1;
    if (program.isEmpty() || (cancellable && m_cancelBook.load()))
        return false;
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    if (program == m_tesseract) {
        const QString tessdata = QFileInfo(program).dir().filePath(QStringLiteral("tessdata"));
        if (QDir(tessdata).exists()) {
            QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
            environment.insert(QStringLiteral("TESSDATA_PREFIX"), tessdata);
            process.setProcessEnvironment(environment);
        }
    }
    process.start(program, arguments);
    if (!process.waitForStarted(5000))
        return false;
    QElapsedTimer timer;
    timer.start();
    QByteArray capturedOut,capturedErr;
    constexpr qint64 outputLimit=64LL*1024*1024;
    qint64 outBytes=0,errBytes=0;
    auto drain=[&] {
        const QByteArray out=process.readAllStandardOutput(),err=process.readAllStandardError();
        if (out.size()>outputLimit-outBytes || err.size()>outputLimit-errBytes) return false;
        outBytes+=out.size();errBytes+=err.size();
        if (standardOutput) capturedOut.append(out);
        if (standardError) capturedErr.append(err);
        return true;
    };
    bool bounded=true;
    while (process.state() != QProcess::NotRunning && timer.elapsed() < timeoutMs &&
           !(cancellable && m_cancelBook.load())) {
        process.waitForFinished(35);
        if (!drain()) {bounded=false;break;}
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(3000);
        return false;
    }
    if (!bounded || !drain() || (cancellable && m_cancelBook.load())) return false;
    if (standardOutput) *standardOutput=capturedOut;
    if (standardError) *standardError=capturedErr;
    if (exitCode && process.exitStatus() == QProcess::NormalExit) *exitCode = process.exitCode();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

bool PdfToolsService::loadPdf(QPdfDocument &document, const QString &path, const QString &password,
                              QString *errorKey) const {
    const QString local = normalizePath(path);
    if (local.isEmpty() || !QFileInfo::exists(local)) {
        if (errorKey) *errorKey = QStringLiteral("tools.error.input_missing");
        return false;
    }
    if (!password.isEmpty())
        document.setPassword(password);
    const auto result = document.load(local);
    if (result == QPdfDocument::Error::None)
        return true;
    if (errorKey) {
        if (result == QPdfDocument::Error::IncorrectPassword)
            *errorKey = QStringLiteral("tools.error.password");
        else if (result == QPdfDocument::Error::UnsupportedSecurityScheme)
            *errorKey = QStringLiteral("tools.error.security_scheme");
        else
            *errorKey = QStringLiteral("tools.error.invalid_pdf");
    }
    return false;
}

QSize PdfToolsService::renderSize(QPdfDocument &document, int page, int dpi) const {
    const QSizeF points = document.pagePointSize(page);
    if (!points.isValid() || !std::isfinite(points.width()) || !std::isfinite(points.height()) ||
        points.width()<=0 || points.height()<=0) return {};
    const qreal scale=qBound(0.5,dpi/72.0,6.0);
    const int maxDim=qMax(1600,MemoryPolicy::maxRenderDimension());
    const qreal bounded=qMin(scale,qMin(maxDim/points.width(),maxDim/points.height()));
    return QSize(qBound(1,qRound(points.width()*bounded),maxDim),
                 qBound(1,qRound(points.height()*bounded),maxDim));
}

bool PdfToolsService::writeFlattened(QPdfDocument &document,const QString &outputPath,int dpi) const {
    const QString normalized=outputPath.trimmed().isEmpty()?QString():normalizePath(outputPath);
    const QString output=normalized.isEmpty()?QString():ensurePdfSuffix(normalized);
    if (document.pageCount()<1 || document.pageCount()>100000 || !safeLocalPdfTarget(QString(),output)) return false;
    QTemporaryDir stage(QFileInfo(output).dir().filePath(QStringLiteral(".pdf-flatten-XXXXXX")));
    if (!stage.isValid()) return false;
    const QString candidate=stage.filePath(QStringLiteral("flattened.pdf"));
    {
        QPdfWriter writer(candidate);
        writer.setResolution(qBound(96,dpi,300));
        writer.setCreator(QStringLiteral("MaenPDF 7"));
        writer.setTitle(QStringLiteral("MaenPDF flattened PDF"));
        writer.setPageSize(QPageSize(document.pagePointSize(0),QPageSize::Point));
        QPainter painter(&writer);
        if (!painter.isActive()) return false;
        for (int page=0;page<document.pageCount();++page) {
            if (page>0) {
                writer.setPageSize(QPageSize(document.pagePointSize(page),QPageSize::Point));
                if (!writer.newPage()) return false;
            }
            const QImage image=document.render(page,renderSize(document,page,dpi));
            if (image.isNull()) return false;
            painter.drawImage(QRect(0,0,writer.width(),writer.height()),image);
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents,8);
        }
        if (!painter.end()) return false;
    }
    QPdfDocument verified;
    QString error;
    if (QFileInfo(candidate).size()>maxPdfToolBytes ||
        !loadPdf(verified,candidate,QString(),&error) || verified.pageCount()!=document.pageCount()) return false;
    for (int page=0;page<verified.pageCount();++page)
        if (!verified.getAllText(page).text().trimmed().isEmpty()) return false;
    verified.close();
    return publishLocalPdf(candidate,output);
}

bool PdfToolsService::rewritePdfVerified(const QString &inputPath,const QString &outputPath,
        const QStringList &arguments,const QString &password,bool repair) {
    if (m_qpdf.isEmpty()) return false;
    const QString input=inputPath.trimmed().isEmpty()?QString():normalizePath(inputPath);
    const QString normalized=outputPath.trimmed().isEmpty()?QString():normalizePath(outputPath);
    const QString output=normalized.isEmpty()?QString():ensurePdfSuffix(normalized);
    const QFileInfo source(input);
    if (!source.isFile() || source.isSymLink() || source.size()<=0 ||
        source.size()>maxPdfToolBytes || !safeLocalPdfTarget(input,output)) return false;
    QPdfDocument original;
    QString error;
    const bool readable=loadPdf(original,input,password,&error);
    if (!readable && !repair) return false;
    // A repair may recover a file which Qt cannot open; do not claim text
    // equivalence in that case, but still require a clean readable candidate.
    QTemporaryDir stage(QFileInfo(output).dir().filePath(QStringLiteral(".pdf-rewrite-XXXXXX")));
    if (!stage.isValid()) return false;
    const QString candidate=stage.filePath(QStringLiteral("result.pdf"));
    QStringList args=arguments;
    args<<input<<candidate;
    int exitCode=-1;
    if (!runProcess(m_qpdf,args,180000,nullptr,nullptr,&exitCode) &&
        (!repair || exitCode!=3)) return false;
    const QFileInfo staged(candidate);
    if (!staged.isFile() || staged.isSymLink() || staged.size()<=0 ||
        staged.size()>maxPdfToolBytes ||
        !runProcess(m_qpdf,{QStringLiteral("--check"),candidate},180000)) return false;
    QPdfDocument result;
    if (!loadPdf(result,candidate,QString(),&error) || result.pageCount()<1 ||
        (readable && !verifyPdfPages(original,result))) return false;
    result.close();
    original.close();
    return safeLocalPdfTarget(input,output) && publishLocalPdf(candidate,output);
}
bool PdfToolsService::optimizePdf(const QString &inputPath, const QString &outputPath) {
    if (m_qpdf.isEmpty()) { fail(QStringLiteral("tools.error.qpdf_missing")); return false; }
    const bool ok=rewritePdfVerified(inputPath,outputPath,{QStringLiteral("--object-streams=generate"),
        QStringLiteral("--compress-streams=y"),QStringLiteral("--recompress-flate"),QStringLiteral("--linearize")});
    if (ok) done(QStringLiteral("tools.done.optimize")); else fail(QStringLiteral("tools.error.process"));
    return ok;
}

bool PdfToolsService::linearizePdf(const QString &inputPath, const QString &outputPath) {
    if (m_qpdf.isEmpty()) { fail(QStringLiteral("tools.error.qpdf_missing")); return false; }
    const bool ok=rewritePdfVerified(inputPath,outputPath,{QStringLiteral("--linearize")});
    if (ok) done(QStringLiteral("tools.done.linearize")); else fail(QStringLiteral("tools.error.process"));
    return ok;
}

bool PdfToolsService::repairPdf(const QString &inputPath, const QString &outputPath) {
    const QString input=inputPath.trimmed().isEmpty()?QString():normalizePath(inputPath);
    const QString normalized=outputPath.trimmed().isEmpty()?QString():normalizePath(outputPath);
    const QString output=normalized.isEmpty()?QString():ensurePdfSuffix(normalized);
    if (input.isEmpty() || !safeLocalPdfTarget(input,output)) {fail(QStringLiteral("tools.error.path"));return false;}

    bool ok = false;
    if (!m_qpdf.isEmpty()) {
        ok=rewritePdfVerified(input,output,{},QString(),true);
    } else {
        // Built-in appearance-preserving recovery fallback. It deliberately
        // flattens the readable pages into a fresh PDF instead of pretending to
        // perform qpdf's structural repair. This keeps Repair useful offline on
        // installations without optional providers.
        QPdfDocument document;
        QString errorKey;
        if (!loadPdf(document, input, QString(), &errorKey)) {
            fail(errorKey);
            return false;
        }
        ok = writeFlattened(document, output, 144);
    }
    if (ok) done(QStringLiteral("tools.done.repair")); else fail(QStringLiteral("tools.error.process"));
    return ok;
}

bool PdfToolsService::decryptPdf(const QString &inputPath, const QString &outputPath, const QString &password) {
    if (m_qpdf.isEmpty()) { fail(QStringLiteral("tools.error.qpdf_missing")); return false; }
    const bool ok=rewritePdfVerified(inputPath,outputPath,
        {QStringLiteral("--password=")+password,QStringLiteral("--decrypt")},password);
    if (ok) done(QStringLiteral("tools.done.decrypt")); else fail(QStringLiteral("tools.error.password_or_process"));
    return ok;
}

QString PdfToolsService::checkPdf(const QString &inputPath) {
    const QString input = normalizePath(inputPath);
    if (input.isEmpty()) { fail(QStringLiteral("tools.error.path")); return {}; }

    if (!m_qpdf.isEmpty()) {
        QByteArray out, err;
        const bool ok = runProcess(m_qpdf, {QStringLiteral("--check"), input}, 120000, &out, &err);
        const QString report = QString::fromUtf8(out + err).trimmed();
        if (ok) done(QStringLiteral("tools.done.check")); else fail(QStringLiteral("tools.error.check_failed"));
        return report;
    }

    QPdfDocument document;
    QString errorKey;
    if (!loadPdf(document, input, QString(), &errorKey)) {
        fail(errorKey);
        return {};
    }
    // Keep the fallback report intentionally compact and language-neutral.
    const QString report = QStringLiteral("PDF OK\npages=%1\nengine=Qt PDF\nmode=local").arg(document.pageCount());
    done(QStringLiteral("tools.done.check"));
    return report;
}

bool PdfToolsService::selectPdfPages(const QString &inputPath,const QString &outputPath,const QString &selection) {
    if (!busy()) m_cancelBook.store(false);
    const auto cancelled=[this]{return m_cancelBook.load();};
    const auto paused=[this]{done(QStringLiteral("tools.done.page_plan_cancelled"));return false;};
    if (cancelled()) return paused();
    if (m_qpdf.isEmpty()) {fail(QStringLiteral("tools.error.qpdf_missing"));return false;}
    constexpr qint64 maxBytes=8LL*1024*1024*1024;
    QTemporaryDir inputStage;
    QString input=inputPath.trimmed().isEmpty()?QString():normalizePath(inputPath);
    if (contentUri(inputPath)) {
        QFile stream(inputPath);
        input=inputStage.filePath(QStringLiteral("source.pdf"));
        if (!inputStage.isValid() || !stream.open(QIODevice::ReadOnly) ||
            !BookArchive::copyBounded(stream,input,maxBytes,cancelled)) {
            if (cancelled()) return paused();
            fail(QStringLiteral("error.content_read"));return false;
        }
    }
    const bool external=contentUri(outputPath);
    const QString rawOutput=outputPath.trimmed().isEmpty()?QString():normalizePath(outputPath);
    const QString output=rawOutput.isEmpty()?QString():ensurePdfSuffix(rawOutput);
    const QFileInfo source(input),destination(output);
    if (input.isEmpty() || !source.isFile() || source.isSymLink() ||
        source.size()<=0 || source.size()>maxBytes ||
        (external && QUrl(inputPath)==QUrl(outputPath)) ||
        (!external && (output.isEmpty() || destination.isSymLink() ||
         (destination.exists() && !destination.isFile()) ||
         source.canonicalFilePath()==destination.canonicalFilePath() || !ensureParent(output)))) {fail(QStringLiteral("tools.error.path"));return false;}
    QPdfDocument original;
    QString error;
    if (!loadPdf(original,input,QString(),&error)) {fail(error);return false;}
    const QList<int> pages=PdfPagePlan::parse(selection,original.pageCount());
    const QString range=PdfPagePlan::providerRange(pages);
    if (range.isEmpty()) {fail(QStringLiteral("tools.error.page_plan"));return false;}
    QTemporaryDir stage((external?QDir(QDir::tempPath()):destination.dir()).filePath(QStringLiteral(".page-selection-XXXXXX")));
    if (!stage.isValid()) {fail(QStringLiteral("tools.error.temp"));return false;}
    const QString candidate=stage.filePath(QStringLiteral("selected.pdf"));
    // Build a new document from page objects, not rasterized images.
    if (!runProcess(m_qpdf,{QStringLiteral("--empty"),QStringLiteral("--pages"),input,range,
                            QStringLiteral("--"),candidate},240000,nullptr,nullptr,nullptr,true) ||
        QFileInfo(candidate).size()<=0 || QFileInfo(candidate).size()>maxBytes ||
        !runProcess(m_qpdf,{QStringLiteral("--check"),candidate},240000,nullptr,nullptr,nullptr,true)) {
        if (cancelled()) return paused();
        fail(QStringLiteral("tools.error.process"));return false;
    }
    QPdfDocument verified;
    if (!loadPdf(verified,candidate,QString(),&error) || verified.pageCount()!=pages.size()) {
        fail(QStringLiteral("tools.error.page_verify"));return false;
    }
    qint64 verifiedCharacters=0;
    for (int i=0;i<pages.size();++i) {
        if (cancelled()) return paused();
        const QSizeF sourceSize=original.pagePointSize(pages.at(i)-1);
        const QSizeF actualSize=verified.pagePointSize(i);
        const QString expected=original.getAllText(pages.at(i)-1).text().simplified();
        const QString actual=verified.getAllText(i).text().simplified();
        verifiedCharacters+=expected.size()+actual.size();
        if (qAbs(sourceSize.width()-actualSize.width())>.1 ||
            qAbs(sourceSize.height()-actualSize.height())>.1 ||
            verifiedCharacters>64LL*1024*1024 || expected!=actual) {
            fail(QStringLiteral("tools.error.page_verify"));return false;
        }
    }
    verified.close();
    original.close();
    if (cancelled()) return paused();
    QFile file(candidate);
    if (external) {
        QFile target(outputPath);
        const qint64 size=file.size();
        if (!file.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
            !BookArchive::copyExact(file,target,size) || !target.flush()) {
            fail(QStringLiteral("book.error.external_export"));return false;
        }
        target.close();
        if (!file.seek(0) || !target.open(QIODevice::ReadOnly) ||
            !BookArchive::sameStream(file,target,size)) {
            fail(QStringLiteral("book.error.external_export"));return false;
        }
        done(QStringLiteral("tools.done.page_plan"));return true;
    }
    QSaveFile target(output);
    target.setDirectWriteFallback(false);
    if (QFileInfo(output).isSymLink() || !file.open(QIODevice::ReadOnly) ||
        !target.open(QIODevice::WriteOnly) || !BookArchive::copyExact(file,target,file.size()) ||
        !target.commit()) {fail(QStringLiteral("tools.error.write_pdf"));return false;}
    done(QStringLiteral("tools.done.page_plan"));return true;
}
bool PdfToolsService::splitPdf(const QString &inputPath,const QString &outputDirectory,int pagesPerFile) {
    if (m_qpdf.isEmpty()) {fail(QStringLiteral("tools.error.qpdf_missing"));return false;}
    const QString input=inputPath.trimmed().isEmpty()?QString():normalizePath(inputPath);
    const QString dirPath=outputDirectory.trimmed().isEmpty()?QString():normalizePath(outputDirectory);
    const QFileInfo source(input);
    QDir dir(dirPath);
    if (!source.isFile() || source.isSymLink() || source.size()<=0 || source.size()>maxPdfToolBytes ||
        dirPath.isEmpty() || QFileInfo(dirPath).isSymLink() || pagesPerFile<1 || pagesPerFile>100 ||
        (!dir.exists() && !dir.mkpath(QStringLiteral(".")))) {fail(QStringLiteral("tools.error.path"));return false;}
    QPdfDocument original;
    QString error;
    if (!loadPdf(original,input,QString(),&error)) {fail(error);return false;}
    const int count=original.pageCount();
    if (count<1 || count>100000 || (count+pagesPerFile-1)/pagesPerFile>2000) {
        fail(QStringLiteral("tools.error.page_plan"));return false;
    }
    QTemporaryDir stage(dir.filePath(QStringLiteral(".pdf-split-XXXXXX")));
    if (!stage.isValid()) {fail(QStringLiteral("tools.error.temp"));return false;}
    const QDir staging(stage.path());
    const QString pattern=staging.filePath(QStringLiteral("page-%d.pdf"));
    if (!runProcess(m_qpdf,{QStringLiteral("--split-pages=")+QString::number(pagesPerFile),input,pattern},180000)) {
        fail(QStringLiteral("tools.error.process"));return false;
    }
    const QStringList files=staging.entryList(QDir::Files|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
    const QRegularExpression namePattern(QStringLiteral("^page-([0-9]+)(?:-([0-9]+))?\\.pdf$"));
    QMap<int,QString> ordered;
    qint64 bytes=0,characters=0;
    for (const QString &name:files) {
        const auto match=namePattern.match(name);
        const QFileInfo file(staging.filePath(name));
        const int first=match.captured(1).toInt();
        if (!match.hasMatch() || first<1 || first>count || ordered.contains(first) ||
            !file.isFile() || file.isSymLink() || file.size()<=0 || file.size()>maxPdfToolBytes-bytes) {
            fail(QStringLiteral("tools.error.page_verify"));return false;
        }
        ordered.insert(first,name);bytes+=file.size();
    }
    if (ordered.size()!=(count+pagesPerFile-1)/pagesPerFile) {fail(QStringLiteral("tools.error.page_verify"));return false;}
    int next=1;
    for (auto it=ordered.cbegin();it!=ordered.cend();++it) {
        const QString name=it.value(),candidate=staging.filePath(name),output=dir.filePath(name);
        QPdfDocument part;
        if (it.key()!=next || QFileInfo(output).exists() || QFileInfo(output).isSymLink() ||
            !runProcess(m_qpdf,{QStringLiteral("--check"),candidate},180000) ||
            !loadPdf(part,candidate,QString(),&error) || part.pageCount()!=qMin(pagesPerFile,count-next+1)) {
            fail(QStringLiteral("tools.error.page_verify"));return false;
        }
        for (int page=0;page<part.pageCount();++page) {
            const QSizeF a=original.pagePointSize(next+page-1),b=part.pagePointSize(page);
            const QString expected=original.getAllText(next+page-1).text().simplified(),actual=part.getAllText(page).text().simplified();
            characters+=expected.size()+actual.size();
            if (!a.isValid() || !b.isValid() || qAbs(a.width()-b.width())>.1 || qAbs(a.height()-b.height())>.1 ||
                characters>64LL*1024*1024 || expected!=actual) {fail(QStringLiteral("tools.error.page_verify"));return false;}
        }
        next+=part.pageCount();
    }
    original.close();
    if (next!=count+1) {fail(QStringLiteral("tools.error.page_verify"));return false;}
    QStringList published;
    for (const QString &name:ordered) {
        const QString output=dir.filePath(name);
        // Same-volume rename refuses an existing target. Only remove files
        // from our own successful publications on a later failure.
        if (QFileInfo(output).exists() || QFileInfo(output).isSymLink() || !QFile::rename(staging.filePath(name),output)) {
            for (const QString &file:published) QFile::remove(file);
            fail(QStringLiteral("tools.error.process"));return false;
        }
        published.append(output);
    }
    done(QStringLiteral("tools.done.split"));return true;
}

bool PdfToolsService::exportImages(const QString &inputPath, const QString &outputDirectory, int dpi,
                                   const QString &password) {
    QPdfDocument document;
    QString errorKey;
    if (!loadPdf(document, inputPath, password, &errorKey)) { fail(errorKey); return false; }
    const QString dirPath = normalizePath(outputDirectory);
    QDir dir(dirPath);
    if (dirPath.isEmpty() || (!dir.exists() && !dir.mkpath(QStringLiteral(".")))) { fail(QStringLiteral("tools.error.path")); return false; }
    for (int page = 0; page < document.pageCount(); ++page) {
        const QImage image = document.render(page, renderSize(document, page, qBound(72, dpi, 300)));
        const QString name = dir.filePath(QStringLiteral("page-%1.png").arg(page + 1, 4, 10, QLatin1Char('0')));
        if (image.isNull() || !image.save(name, "PNG")) { fail(QStringLiteral("tools.error.image_write")); return false; }
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 8);
    }
    done(QStringLiteral("tools.done.images"), {document.pageCount()});
    return true;
}

bool PdfToolsService::imageToPdf(const QString &imagePath, const QString &outputPath) {
    return imagesToPdf(QStringList{imagePath}, outputPath);
}

bool PdfToolsService::imagesToPdf(const QStringList &imagePaths, const QString &outputPath, int spreadOrder, bool preserveOrder) {
    return writeImagesPdf(imagePaths, outputPath, spreadOrder, preserveOrder, false);
}
bool PdfToolsService::writeImagesPdf(const QStringList &imagePaths, const QString &outputPath, int spreadOrder, bool preserveOrder, bool cancellable) {
    const QString normalizedOutput = outputPath.trimmed().isEmpty() ? QString() : normalizePath(outputPath);
    if (imagePaths.isEmpty() || normalizedOutput.isEmpty() || spreadOrder < 0 || spreadOrder > 4) {
        fail(QStringLiteral("tools.error.path"));
        return false;
    }
    const QString output = ensurePdfSuffix(normalizedOutput);
    QStringList inputs;
    const QString outputCanonical = QFileInfo(output).canonicalFilePath();
    for (const QString &entry : imagePaths) {
        if (cancellable && m_cancelBook.load()) return false;
        const QString input = entry.trimmed().isEmpty() ? QString() : normalizePath(entry);
        const QFileInfo info(input);
        if (input.isEmpty() || !info.isFile() || !info.isReadable() ||
            (!outputCanonical.isEmpty() && info.canonicalFilePath() == outputCanonical)) {
            fail(QStringLiteral("tools.error.image_read"));
            return false;
        }
        inputs << input;
    }
    QCollator collator{QLocale(QLocale::English)};
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    if (!preserveOrder) {
        std::stable_sort(inputs.begin(), inputs.end(), [&collator](const QString &a, const QString &b) {
            const int order = collator.compare(QFileInfo(a).fileName(), QFileInfo(b).fileName());
            return order == 0 ? a < b : order < 0;
        });
    }
    if (!ensureParent(output)) {
        fail(QStringLiteral("tools.error.path"));
        return false;
    }
    QSaveFile destination(output);
    destination.setDirectWriteFallback(false);
    if (!destination.open(QIODevice::WriteOnly)) {
        fail(QStringLiteral("tools.error.write_pdf"));
        return false;
    }
    int writtenPages = 0;
    {
        QPdfWriter writer(&destination);
        writer.setResolution(144);
        writer.setCreator(QStringLiteral("MaenPDF"));
        QPainter painter;
        for (qsizetype page = 0; page < inputs.size(); ++page) {
            if (cancellable && m_cancelBook.load()) return false;
            // Decode only one input image at a time; the global decoder allocation cap still applies.
            QImageReader reader(inputs.at(page));
            reader.setAutoTransform(true);
            const QImage image = reader.read();
            if (image.isNull()) {
                fail(QStringLiteral("tools.error.book_image_page"), {page + 1});
                return false;
            }
            // Keep original pixels; estimate a gutter only for explicit modes 3/4.
            const int splitColumn = BookProject::spreadSplitColumn(image, spreadOrder);
            const bool split = splitColumn > 0;
            const int parts = split ? 2 : 1;
            for (int part = 0; part < parts; ++part) {
                if (cancellable && m_cancelBook.load()) return false;
                QRect sourceRect = image.rect();
                if (split) {
                    const int middle = splitColumn;
                    const bool right = (spreadOrder == 2 || spreadOrder == 4) ? part == 0 : part == 1;
                    sourceRect = right ? QRect(middle, 0, image.width() - middle, image.height())
                                       : QRect(0, 0, middle, image.height());
                }
                const QSizeF points(sourceRect.width() * 72.0 / 144.0, sourceRect.height() * 72.0 / 144.0);
                if (!writer.setPageSize(QPageSize(points, QPageSize::Point, QString(), QPageSize::ExactMatch)) ||
                    !writer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Point)) {
                    fail(QStringLiteral("tools.error.write_pdf")); return false;
                }
                if (writtenPages == 0 ? !painter.begin(&writer) : !writer.newPage()) {
                    fail(QStringLiteral("tools.error.write_pdf")); return false;
                }
                painter.drawImage(QRect(0, 0, writer.width(), writer.height()), image, sourceRect);
                ++writtenPages;
            }
        }
        if (!painter.end()) {
            fail(QStringLiteral("tools.error.write_pdf"));
            return false;
        }
    }
    // Commit only after the writer is destroyed and the full PDF has been written.
    if (cancellable && m_cancelBook.load()) return false;
    if (!destination.commit()) {
        fail(QStringLiteral("tools.error.write_pdf"));
        return false;
    }
    if (writtenPages == 1)
        done(QStringLiteral("tools.done.image_pdf"));
    else
        done(QStringLiteral("tools.done.book_images_pdf"), {writtenPages});
    return true;
}

bool PdfToolsService::safeFlattenPdf(const QString &inputPath, const QString &outputPath, int dpi,
                                     const QString &password) {
    const QString input=inputPath.trimmed().isEmpty()?QString():normalizePath(inputPath);
    const QString normalized=outputPath.trimmed().isEmpty()?QString():normalizePath(outputPath);
    const QString output=normalized.isEmpty()?QString():ensurePdfSuffix(normalized);
    if (input.isEmpty() || !safeLocalPdfTarget(input,output)) {fail(QStringLiteral("tools.error.path"));return false;}
    QPdfDocument document;
    QString errorKey;
    if (!loadPdf(document, input, password, &errorKey)) { fail(errorKey); return false; }
    const bool ok = writeFlattened(document, output, dpi);
    if (ok) done(QStringLiteral("tools.done.safe_flatten")); else fail(QStringLiteral("tools.error.write_pdf"));
    return ok;
}

QVariantList PdfToolsService::comparePdf(const QString &firstPath, const QString &secondPath, int maxPages,
                                         const QString &firstPassword, const QString &secondPassword) {
    QVariantList results;
    QPdfDocument first, second;
    QString errorKey;
    if (!loadPdf(first, firstPath, firstPassword, &errorKey)) { fail(errorKey); return results; }
    if (!loadPdf(second, secondPath, secondPassword, &errorKey)) { fail(errorKey); return results; }

    int pages = qMax(first.pageCount(), second.pageCount());
    if (maxPages > 0)
        pages = qMin(pages, maxPages);

    for (int page = 0; page < pages; ++page) {
        QVariantMap row;
        row.insert(QStringLiteral("page"), page);
        if (page >= first.pageCount() || page >= second.pageCount()) {
            row.insert(QStringLiteral("differencePercent"), 100.0);
            row.insert(QStringLiteral("same"), false);
            row.insert(QStringLiteral("missingPage"), true);
            results.push_back(row);
            continue;
        }

        QSize size(900, 1200);
        const QSizeF aPoints = first.pagePointSize(page);
        if (aPoints.width() > 0 && aPoints.height() > 0)
            size = QSize(qRound(900.0), qRound(900.0 * aPoints.height() / aPoints.width()));
        size.setHeight(qBound(400, size.height(), 1400));
        QImage a = first.render(page, size).convertToFormat(QImage::Format_ARGB32);
        QImage b = second.render(page, size).convertToFormat(QImage::Format_ARGB32);
        if (a.isNull() || b.isNull()) {
            row.insert(QStringLiteral("differencePercent"), 100.0);
            row.insert(QStringLiteral("same"), false);
            row.insert(QStringLiteral("renderError"), true);
            results.push_back(row);
            continue;
        }
        if (b.size() != a.size())
            b = b.scaled(a.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

        quint64 totalDifference = 0;
        quint64 samples = 0;
        for (int y = 0; y < a.height(); y += 4) {
            const QRgb *arow = reinterpret_cast<const QRgb *>(a.constScanLine(y));
            const QRgb *brow = reinterpret_cast<const QRgb *>(b.constScanLine(y));
            for (int x = 0; x < a.width(); x += 4) {
                totalDifference += qAbs(qRed(arow[x]) - qRed(brow[x]));
                totalDifference += qAbs(qGreen(arow[x]) - qGreen(brow[x]));
                totalDifference += qAbs(qBlue(arow[x]) - qBlue(brow[x]));
                samples += 3;
            }
            if ((y & 63) == 0)
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 4);
        }
        const double percent = samples ? (100.0 * totalDifference / (255.0 * samples)) : 0.0;
        row.insert(QStringLiteral("differencePercent"), percent);
        row.insert(QStringLiteral("same"), percent < 0.35);
        row.insert(QStringLiteral("missingPage"), false);
        results.push_back(row);
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 8);
    }
    done(QStringLiteral("tools.done.compare"), {results.size()});
    return results;
}

bool PdfToolsService::mergePdfs(const QStringList &files,const QString &output,const QString &temporaryDirectory,bool cancellable) const {
    if (files.isEmpty() || m_qpdf.isEmpty() || (cancellable && m_cancelBook.load()))
        return false;
    if (files.size() == 1) {
        QFile::remove(output);
        return QFile::copy(files.first(), output);
    }

    QStringList current = files;
    int round = 0;
    while (current.size() > 1) {
        QStringList next;
        for (int start = 0; start < current.size(); start += 30) {
            const QStringList group = current.mid(start, 30);
            const QString groupOut = QDir(temporaryDirectory).filePath(
                QStringLiteral("merge-%1-%2.pdf").arg(round).arg(start / 30));
            QStringList args{QStringLiteral("--empty"), QStringLiteral("--pages")};
            for (const QString &file : group) {
                args << file << QStringLiteral("1-z");
            }
            args << QStringLiteral("--") << groupOut;
            if (!runProcess(m_qpdf,args,240000,nullptr,nullptr,nullptr,cancellable))
                return false;
            next << groupOut;
        }
        current = next;
        ++round;
    }
    QFile::remove(output);
    return QFile::copy(current.first(), output);
}

bool PdfToolsService::ocrToSearchablePdf(const QString &inputPath, const QString &outputPath,
                                         const QString &languages, int dpi, const QString &password,bool preserveExistingText) {
    if (!busy()) m_cancelBook.store(false);
    const auto cancelled=[this]{return m_cancelBook.load();};
    const auto paused=[this]{done(QStringLiteral("tools.done.ocr_cancelled"));return false;};
    if (cancelled()) return paused();
    if (!preserveExistingText && m_tesseract.isEmpty()) { fail(QStringLiteral("tools.error.tesseract_missing")); return false; }
    if (preserveExistingText && !password.isEmpty()) {fail(QStringLiteral("tools.error.password"));return false;}
    if (m_qpdf.isEmpty()) { fail(QStringLiteral("tools.error.qpdf_missing")); return false; }
    static const QRegularExpression languagePattern(QStringLiteral("^[A-Za-z0-9_+.-]+$"));
    if (!languagePattern.match(languages).hasMatch()) { fail(QStringLiteral("tools.error.ocr_language")); return false; }

    const QString input=inputPath.trimmed().isEmpty()?QString():normalizePath(inputPath);
    const QString localOutput=outputPath.trimmed().isEmpty()?QString():normalizePath(outputPath);
    const QString output=localOutput.isEmpty()?QString():ensurePdfSuffix(localOutput);
    const QFileInfo source(input);
    if (!source.isFile() || source.isSymLink() || source.size()<=0 ||
        source.size()>maxPdfToolBytes || !safeLocalPdfTarget(input,output)) {
        fail(QStringLiteral("tools.error.path"));return false;
    }
    QPdfDocument document;
    QString errorKey;
    if (!loadPdf(document,input,password,&errorKey)) {fail(errorKey);return false;}
    if (document.pageCount()<1 || document.pageCount()>10000) {
        fail(QStringLiteral("tools.error.page_plan"));return false;
    }

    QTemporaryDir temporary;
    if (!temporary.isValid()) { fail(QStringLiteral("tools.error.temp")); return false; }
    QStringList pagePdfs;
    qint64 totalBytes=0,retainedCharacters=0;
    QMap<int,QString> retainedText;
    QMap<int,QSizeF> retainedSize;
    emit bookProgress(0,document.pageCount());
    for (int page = 0; page < document.pageCount(); ++page) {
        if (cancelled()) return paused();
        const QString imagePath = QDir(temporary.path()).filePath(QStringLiteral("ocr-%1.png").arg(page, 5, 10, QLatin1Char('0')));
        const QString base = QDir(temporary.path()).filePath(QStringLiteral("ocr-%1").arg(page, 5, 10, QLatin1Char('0')));
        const QString pagePdf=base+QStringLiteral(".pdf");
        const QString existingText=preserveExistingText?document.getAllText(page).text().simplified():QString();
        const bool preserved=preserveExistingText && !existingText.isEmpty();
        if (preserved) {
            if (!runProcess(m_qpdf,{QStringLiteral("--empty"),QStringLiteral("--pages"),input,
                    QString::number(page+1),QStringLiteral("--"),pagePdf},240000,nullptr,nullptr,nullptr,true)) {
                if (cancelled()) return paused();
                fail(QStringLiteral("tools.error.ocr_process"),{page+1});return false;
            }
        } else {
        if (m_tesseract.isEmpty()) {fail(QStringLiteral("tools.error.tesseract_missing"));return false;}
        const QSize pixels=renderSize(document,page,qBound(100,dpi,300));
        if (!pixels.isValid()) {fail(QStringLiteral("tools.error.image_write"));return false;}
        const QImage image = document.render(page, pixels);
        if (image.isNull() || !image.save(imagePath, "PNG")) { fail(QStringLiteral("tools.error.image_write")); return false; }
        if (!runProcess(m_tesseract, {imagePath, base, QStringLiteral("-l"), languages,
                                      QStringLiteral("--dpi"), QString::number(qBound(100, dpi, 300)), QStringLiteral("pdf")},240000,nullptr,nullptr,nullptr,true)) {
            if (cancelled()) return paused();
            fail(QStringLiteral("tools.error.ocr_process"), {page + 1});
            return false;
        }
        }
        const QFileInfo pageFile(pagePdf);
        if (!pageFile.isFile() || pageFile.isSymLink() || pageFile.size()<=0 ||
            pageFile.size()>maxPdfToolBytes-totalBytes) {
            fail(QStringLiteral("tools.error.ocr_process"),{page+1});return false;
        }
        QPdfDocument recognized;
        if (!loadPdf(recognized,pagePdf,QString(),&errorKey) || recognized.pageCount()!=1) {
            fail(QStringLiteral("tools.error.ocr_process"),{page+1});return false;
        }
        if (preserved) {
            const QSizeF before=document.pagePointSize(page),after=recognized.pagePointSize(0);
            retainedCharacters+=existingText.size();
            if (retainedCharacters>64LL*1024*1024 || !before.isValid() || !after.isValid() ||
                qAbs(before.width()-after.width())>.1 || qAbs(before.height()-after.height())>.1 ||
                recognized.getAllText(0).text().simplified()!=existingText) {
                fail(QStringLiteral("tools.error.page_verify"));return false;
            }
            retainedText.insert(page,existingText);
            retainedSize.insert(page,before);
        }
        recognized.close();
        totalBytes+=pageFile.size();
        pagePdfs<<pagePdf;
        if (!preserved && !QFile::remove(imagePath)) {fail(QStringLiteral("tools.error.process"));return false;}
        emit bookProgress(page+1,document.pageCount());
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 8);
    }
    const QString candidate=temporary.filePath(QStringLiteral("searchable.pdf"));
    QPdfDocument verified;
    const int count=document.pageCount();
    if (!mergePdfs(pagePdfs,candidate,temporary.path(),true) ||
        QFileInfo(candidate).size()<=0 || QFileInfo(candidate).size()>maxPdfToolBytes ||
        !runProcess(m_qpdf,{QStringLiteral("--check"),candidate},180000,nullptr,nullptr,nullptr,true) ||
        !loadPdf(verified,candidate,QString(),&errorKey) || verified.pageCount()!=count) {
        if (cancelled()) return paused();
        fail(QStringLiteral("tools.error.merge"));return false;
    }
    for (auto it=retainedText.cbegin();it!=retainedText.cend();++it) {
        if (cancelled()) return paused();
        const QSizeF before=retainedSize.value(it.key()),after=verified.pagePointSize(it.key());
        if (!after.isValid() || qAbs(before.width()-after.width())>.1 ||
            qAbs(before.height()-after.height())>.1 ||
            verified.getAllText(it.key()).text().simplified()!=it.value()) {
            fail(QStringLiteral("tools.error.page_verify"));return false;
        }
    }
    verified.close();
    document.close();
    if (cancelled()) return paused();
    if (!safeLocalPdfTarget(input,output) || !publishLocalPdf(candidate,output)) {
        fail(QStringLiteral("tools.error.write_pdf"));return false;
    }
    if (preserveExistingText) done(QStringLiteral("tools.done.ocr_hybrid"),{count,int(retainedText.size()),count-int(retainedText.size())});
    else done(QStringLiteral("tools.done.ocr"),{count});
    return true;
}

bool PdfToolsService::recognizeBook(const QString &inputPath, const QString &folderPath,
                                    const QString &languages, int dpi, bool clean, int targetPage, const QVariantList &corners, int segmentation, int rotation, bool resetCorners, int enhancement, int bow, bool autoCrop, const QString &pageLanguage, bool autoOrientation, const QVariantMap &scanProfile) {
    // Direct command-line tests are independent runs; the async wrapper already
    // owns cancellation state while busy.
    if (!busy()) m_cancelBook.store(false);
    const bool embedded=languages==QStringLiteral("embedded");
    if (!embedded && m_tesseract.isEmpty()) { fail(QStringLiteral("tools.error.tesseract_missing")); return false; }
    if (embedded && (!pageLanguage.isEmpty() && pageLanguage!=QStringLiteral("project") &&
                     pageLanguage!=QStringLiteral("embedded"))) {
        fail(QStringLiteral("book.error.embedded")); return false;
    }
    if (embedded && rotation==-2) {fail(QStringLiteral("book.error.embedded"));return false;}
    if (embedded) autoOrientation=false;
    static const QRegularExpression languagePattern(QStringLiteral("^[A-Za-z0-9_+.-]+$"));
    if (!languagePattern.match(languages).hasMatch() || languages.size() > 100 ||
        (!pageLanguage.isEmpty() && (targetPage < 0 ||
            (pageLanguage != QStringLiteral("project") &&
             (!languagePattern.match(pageLanguage).hasMatch() || pageLanguage.size() > 100))))) {
        fail(QStringLiteral("tools.error.ocr_language")); return false;
    }
    const QString input = normalizePath(inputPath);
    const QString folder = folderPath.trimmed().isEmpty() ? QString() : normalizePath(folderPath);
    if (folder.isEmpty() || !QFileInfo(folder).isDir() || QFileInfo(folder).isSymLink()) {
        fail(QStringLiteral("tools.error.path")); return false;
    }
    QPdfDocument document;
    QString errorKey;
    if (!loadPdf(document, input, QString(), &errorKey)) { fail(errorKey); return false; }
    if (document.pageCount() < 1 || document.pageCount() > 100000) {
        fail(QStringLiteral("tools.error.invalid_pdf")); return false;
    }
    dpi = qBound(100, dpi, 300);
    const QString digest = BookProject::sourceDigest(input);
    if (digest.isEmpty()) { fail(QStringLiteral("tools.error.input_missing")); return false; }
    QDir dir(folder);
    const QString metadata = dir.filePath(QStringLiteral("book.json"));
    const QJsonObject existing = BookProject::manifest(folder);
    if (!existing.isEmpty() && !embedded) autoOrientation=existing.value(QStringLiteral("autoOrientation")).toBool();
    const QJsonObject profile=existing.isEmpty()?QJsonObject::fromVariantMap(scanProfile):existing;
    if (!BookProject::validScanProfile(profile)) { fail(QStringLiteral("book.error.folder")); return false; }
    const int defaultEnhancement=profile.value(QStringLiteral("defaultEnhancement")).toInt(0);
    const int defaultSegmentation=profile.value(QStringLiteral("defaultSegmentation")).toInt(3);
    const bool defaultAutoBow=profile.value(QStringLiteral("autoBow")).toBool();
    const bool reviewQuality=profile.value(QStringLiteral("qualityReview")).toBool();
    if (existing.isEmpty()) {
        const QStringList contents = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        const bool onlySource = contents.size() == 1 && contents.first() == QStringLiteral("source.pdf");
        const QFileInfo originals(dir.filePath(QStringLiteral("originals")));
        const bool photoProject = contents.size() == 2 && contents.contains(QStringLiteral("source.pdf")) &&
            contents.contains(QStringLiteral("originals")) && originals.isDir() && !originals.isSymLink() &&
            BookProject::readObject(QDir(originals.absoluteFilePath()).filePath(QStringLiteral("index.json")))
                .value(QStringLiteral("schema")).toInt() == 1;
        if (!contents.isEmpty() && !onlySource && !photoProject) {
            fail(QStringLiteral("book.error.folder")); return false;
        }
        if (!BookProject::retainSource(input, folder, digest)) {
            fail(QStringLiteral("book.error.save")); return false;
        }
        const QString retained = dir.filePath(QStringLiteral("source.pdf"));
        document.close();
        if (!loadPdf(document, retained, QString(), &errorKey) ||
            document.pageCount() < 1 || document.pageCount() > 100000) {
            fail(QStringLiteral("tools.error.invalid_pdf")); return false;
        }
        QJsonObject project{
            {QStringLiteral("schema"), 1}, {QStringLiteral("source"), input},
            {QStringLiteral("retainedSource"), true},
            {QStringLiteral("sha256"), digest}, {QStringLiteral("pageCount"), document.pageCount()},
            {QStringLiteral("languages"), languages}, {QStringLiteral("dpi"), dpi}, {QStringLiteral("clean"), clean},
            {QStringLiteral("autoCrop"), autoCrop},{QStringLiteral("autoOrientation"),autoOrientation},
            {QStringLiteral("defaultEnhancement"),defaultEnhancement},{QStringLiteral("defaultSegmentation"),defaultSegmentation},
            {QStringLiteral("autoBow"),defaultAutoBow},{QStringLiteral("qualityReview"),reviewQuality}
        };
        if (photoProject) {
            const QString indexDigest = BookProject::sourceDigest(QDir(originals.absoluteFilePath()).filePath(QStringLiteral("index.json")));
            if (indexDigest.isEmpty()) { fail(QStringLiteral("book.error.save")); return false; }
            project.insert(QStringLiteral("retainedPhotos"), true);
            project.insert(QStringLiteral("photoIndexSha256"), indexDigest);
        }
        if (!BookProject::writeObject(metadata, project)) { fail(QStringLiteral("book.error.save")); return false; }
    } else if (existing.value(QStringLiteral("sha256")).toString() != digest ||
               existing.value(QStringLiteral("pageCount")).toInt() != document.pageCount() ||
               existing.value(QStringLiteral("languages")).toString() != languages ||
               existing.value(QStringLiteral("dpi")).toInt() != dpi || existing.value(QStringLiteral("clean")).toBool() != clean ||
               existing.value(QStringLiteral("autoCrop")).toBool() != autoCrop) {
        fail(QStringLiteral("book.error.mismatch")); return false;
    }
    if ((bow != 999 && bow != 998 && (bow < -8 || bow > 8)) || (bow == 998 && targetPage < 0) || enhancement < -1 || enhancement > 9 ||
        (rotation != -2 && rotation != -1 && rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270) ||
        (rotation == -2 && targetPage < 0) ||
        (resetCorners && (!corners.isEmpty() || targetPage < 0)) ||
        (segmentation != 0 && segmentation != 3 && segmentation != 6 && segmentation != 11) ||
        targetPage >= document.pageCount() || targetPage < -1 ||
        (!corners.isEmpty() && (corners.size() != 8 || targetPage < 0))) {
        fail(QStringLiteral("book.error.folder")); return false;
    }
    QTemporaryDir temporary;
    if (!temporary.isValid()) { fail(QStringLiteral("tools.error.temp")); return false; }
    QElapsedTimer bookClock;
    bookClock.start();
    qint64 recognizedMs = 0;
    int recognizedCount = 0, completed = 0;
    const int totalWork = targetPage >= 0 ? 1 : document.pageCount();
    // Resume must not replace a reviewed record merely because its preview
    // was lost. Preflight existing records before recognizing any new page.
    if (targetPage < 0) {
        for (int i = 0; i < document.pageCount(); ++i) {
            if (m_cancelBook.load()) {
                emit bookReady(folder,document.pageCount());
                done(QStringLiteral("book.done.paused")); return true;
            }
            const QString path = BookProject::pagePath(folder,i,QStringLiteral("json"));
            const QFileInfo recordFile(path);
            if (!recordFile.exists() && !recordFile.isSymLink()) continue;
            const QJsonObject record = BookProject::readObject(path);
            const QFileInfo preview(BookProject::pagePath(folder,i,QStringLiteral("png")));
            if (!recordFile.isFile() || recordFile.isSymLink() ||
                !BookProject::validPageRecord(record,i) || preview.isSymLink() ||
                (preview.exists() && !preview.isFile())) {
                fail(QStringLiteral("book.error.resume_record"), {i+1}); return false;
            }
            if (preview.isFile()) ++completed;
        }
    }
    emit bookTiming(completed, totalWork, bookClock.elapsed(), completed == totalWork ? 0 : -1);
    for (int page = 0; page < document.pageCount(); ++page) {
        if (targetPage >= 0 && page != targetPage) continue;
        if (m_cancelBook.load()) {
            emit bookReady(folder, document.pageCount());
            done(QStringLiteral("book.done.paused"));
            return true;
        }
        const QString savedPath = BookProject::pagePath(folder,page,QStringLiteral("json"));
        const QFileInfo savedFile(savedPath);
        const bool recordPresent = savedFile.exists() || savedFile.isSymLink();
        const QJsonObject previous = BookProject::readObject(savedPath);
        if (recordPresent && (!savedFile.isFile() || savedFile.isSymLink() ||
                              !BookProject::validPageRecord(previous,page))) {
            // Explicit re-recognition must not silently replace a malformed
            // saved record that may contain the user's only copy of an edit.
            fail(QStringLiteral("book.error.protected_record"), {page+1});
            return false;
        }
        if (targetPage < 0 && recordPresent) {
            const QJsonObject saved = previous;
            const QString original = BookProject::pagePath(folder,page,QStringLiteral("png"));
            const QFileInfo originalInfo(original);
            if (originalInfo.isSymLink() || (originalInfo.exists() && !originalInfo.isFile())) {
                fail(QStringLiteral("book.error.resume_record"), {page+1}); return false;
            }
            if (!originalInfo.exists()) {
                const QImage restored = document.render(page,renderSize(document,page,dpi));
                if (restored.isNull() || !BookProject::writePreview(original,restored)) {
                    fail(QStringLiteral("book.error.save")); return false;
                }
                ++completed;
            }
        } else {
            QElapsedTimer pageClock;
            pageClock.start();
            const QString recordPath = BookProject::pagePath(folder, page, QStringLiteral("json"));
            const QString storedLanguage = previous.value(QStringLiteral("ocrLanguage")).toString();
            QString selectedLanguage = pageLanguage == QStringLiteral("project") ? languages :
                (!pageLanguage.isEmpty() ? pageLanguage :
                 (storedLanguage.size() <= 100 && languagePattern.match(storedLanguage).hasMatch() ? storedLanguage : languages));
            if (embedded) selectedLanguage=QStringLiteral("embedded");
            const bool autoLanguage = !embedded && (selectedLanguage == QStringLiteral("auto") ||
                (pageLanguage.isEmpty() && previous.value(QStringLiteral("autoLanguage")).toBool()));
            if (autoLanguage) selectedLanguage = QStringLiteral("eng+ara");
            const int savedMode = previous.value(QStringLiteral("segmentation")).toInt();
            const int mode=segmentation?segmentation:
                (savedMode==3 || savedMode==6 || savedMode==11?savedMode:defaultSegmentation);
            QVariantList selectedCorners = resetCorners ? QVariantList() : (!corners.isEmpty() ? corners :
                previous.value(QStringLiteral("corners")).toArray().toVariantList());
            int selectedBow = (bow == 999 || bow == 998) ? qBound(-8, previous.value(QStringLiteral("bow")).toInt(), 8) : bow;
            bool bowReview = previous.value(QStringLiteral("bowReview")).toBool();
            if (bow >= -8 && bow <= 8) bowReview = false;
            const int storedEnhancement = previous.value(QStringLiteral("enhancement")).toInt(defaultEnhancement);
            const int selectedEnhancement = enhancement >= 0 ? enhancement : qBound(0, storedEnhancement, 9);
            const int savedRotation = previous.value(QStringLiteral("rotation")).toInt();
            int selectedRotation = rotation >= 0 ? rotation :
                (savedRotation == 90 || savedRotation == 180 || savedRotation == 270 ? savedRotation : 0);
            const QImage image = document.render(page, renderSize(document, page, dpi));
            const QString preview = BookProject::pagePath(folder, page, QStringLiteral("png"));
            if (image.isNull() || !BookProject::writePreview(preview, image)) {
                fail(QStringLiteral("book.error.save")); return false;
            }
            QString recognitionImage = preview;
            QImage layoutImage = image;
            bool correctedNow = false;
            bool autoCropApplied = !resetCorners && corners.isEmpty() &&
                previous.value(QStringLiteral("autoCropApplied")).toBool();
            if (autoCrop && targetPage < 0 && previous.isEmpty() && selectedCorners.isEmpty()) {
                const QVariantList proposed = BookProject::suggestPageCorners(image);
                if (!proposed.isEmpty()) {
                    const QImage candidate = BookProject::rectifyScan(image, proposed);
                    if (!candidate.isNull()) {
                        selectedCorners = proposed;
                        layoutImage = candidate;
                        autoCropApplied = true;
                        correctedNow = true;
                    }
                }
            }
            if (!selectedCorners.isEmpty() && !correctedNow) {
                layoutImage = BookProject::rectifyScan(layoutImage, selectedCorners);
                if (layoutImage.isNull()) { fail(QStringLiteral("book.error.geometry")); return false; }
            }
            bool orientationReview=previous.value(QStringLiteral("orientationReview")).toBool();
            if (rotation>=0) orientationReview=false;
            QVariantMap orientation;
            if (rotation==-2 || (autoOrientation && targetPage<0 && previous.isEmpty())) {
                const QString osdInput=temporary.filePath(QStringLiteral("orientation.png"));
                QByteArray report;
                if (BookProject::writePreview(osdInput,layoutImage) &&
                    runProcess(m_tesseract,{osdInput,QStringLiteral("stdout"),QStringLiteral("-l"),QStringLiteral("osd"),
                        QStringLiteral("--psm"),QStringLiteral("0"),QStringLiteral("--dpi"),QString::number(dpi)},
                        45000,&report,nullptr,nullptr,true))
                    orientation=BookProject::orientationFromOsd(QString::fromUtf8(report));
                QFile::remove(osdInput);
                if (m_cancelBook.load()) {
                    emit bookReady(folder,document.pageCount());
                    done(QStringLiteral("book.done.paused")); return true;
                }
                if (orientation.isEmpty() && rotation==-2) {
                    emit bookReady(folder,document.pageCount());
                    fail(QStringLiteral("book.error.orientation")); return false;
                }
                if (!orientation.isEmpty()) selectedRotation=orientation.value(QStringLiteral("rotation")).toInt();
                // Review automatic rotation, and review uncertain/missing OSD.
                orientationReview=orientation.isEmpty() || selectedRotation!=0;
            }
            if (selectedRotation) layoutImage = BookProject::rotateScan(layoutImage, selectedRotation);
            if (bow == 998 || (bow == 999 && previous.isEmpty() && defaultAutoBow)) {
                const int suggested = BookProject::suggestBow(layoutImage);
                if (suggested) selectedBow = suggested;
                // Keep the prior manual correction if evidence is ambiguous.
                bowReview = bow==998 || suggested!=0;
            }
            if (selectedBow) layoutImage = BookProject::flattenBow(layoutImage, selectedBow);
            if (clean) layoutImage = BookProject::cleanScan(layoutImage);
            if (selectedEnhancement) layoutImage = BookProject::enhanceScan(layoutImage, selectedEnhancement);
            const bool processed = clean || !selectedCorners.isEmpty() || selectedRotation != 0 || selectedEnhancement != 0 || selectedBow != 0;
            QString processedFile;
            if (processed) {
                recognitionImage = temporary.filePath(QStringLiteral("processed-%1.png").arg(page));
                if (layoutImage.isNull() || !BookProject::writePreview(recognitionImage, layoutImage)) {
                    fail(QStringLiteral("book.error.save")); return false;
                }
                processedFile = QFileInfo(BookProject::pagePath(folder, page, QStringLiteral("processed-%1.png")
                    .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))).fileName();
            }
            // Use a local script hint to prioritize one language, never to
            // remove the other from a potentially bilingual page.
            if (autoLanguage) {
                QByteArray scriptReport;
                if (runProcess(m_tesseract,{recognitionImage,QStringLiteral("stdout"),QStringLiteral("-l"),
                    QStringLiteral("osd"),QStringLiteral("--psm"),QStringLiteral("0"),
                    QStringLiteral("--dpi"),QString::number(dpi)},45000,&scriptReport,nullptr,nullptr,true))
                    selectedLanguage=BookProject::bilingualOrderFromOsd(QString::fromUtf8(scriptReport));
                if (m_cancelBook.load()) {
                    emit bookReady(folder,document.pageCount());
                    done(QStringLiteral("book.done.paused")); return true;
                }
            }
            QString recognized;
            QJsonArray words;
            int low=0,arabicWords=0,latinWords=0;
            double confidenceSum=0;
            const QString out = temporary.filePath(QStringLiteral("ocr-%1").arg(page));
            QFile txt(out + QStringLiteral(".txt"));
            QFile tsv(out + QStringLiteral(".tsv"));
            if (embedded) {
                recognized=document.getAllText(page).text().remove(QChar(0x0c)).trimmed();
                if (recognized.size()>1000000) {fail(QStringLiteral("book.error.embedded"));return false;}
            } else {
            if (!runProcess(m_tesseract, {recognitionImage, out, QStringLiteral("-l"), selectedLanguage,
                    QStringLiteral("--dpi"), QString::number(dpi), QStringLiteral("--psm"), QString::number(mode),
                    QStringLiteral("-c"), QStringLiteral("tessedit_create_txt=1"),
                    QStringLiteral("-c"), QStringLiteral("tessedit_create_tsv=1")}, 240000,
                    nullptr, nullptr, nullptr, true)) {
                if (m_cancelBook.load()) {
                    emit bookReady(folder, document.pageCount());
                    done(QStringLiteral("book.done.paused"));
                    return true;
                }
                fail(QStringLiteral("tools.error.ocr_process"), {page + 1}); return false;
            }
            if (!txt.open(QIODevice::ReadOnly) || !tsv.open(QIODevice::ReadOnly) ||
                txt.size() > 8 * 1024 * 1024 || tsv.size() > 16 * 1024 * 1024) {
                fail(QStringLiteral("tools.error.ocr_process"), {page + 1}); return false;
            }
            recognized = QString::fromUtf8(txt.readAll()).remove(QChar(0x0c)).trimmed();
            static const QRegularExpression arabicScript(QStringLiteral("[\\p{Arabic}]"));
            static const QRegularExpression latinScript(QStringLiteral("[\\p{Latin}]"));
            while (!tsv.atEnd()) {
                if (m_cancelBook.load()) break;
                const QString line = QString::fromUtf8(tsv.readLine()).trimmed();
                const QStringList fields = line.split(QLatin1Char('\t'));
                if (fields.size() < 12 || fields.at(0) != QStringLiteral("5")) continue;
                bool valid = false;
                const double confidence = fields.at(10).toDouble(&valid);
                if (!valid || !std::isfinite(confidence) || confidence < 0 || confidence > 100) continue;
                const QString word = fields.mid(11).join(QLatin1Char('\t'));
                if (word.isEmpty() || word.size()>4096) continue;
                bool okBlock=false,okParagraph=false,okLine=false;
                const int block=fields.at(2).toInt(&okBlock),paragraph=fields.at(3).toInt(&okParagraph),
                    lineNumber=fields.at(4).toInt(&okLine);
                if (!okBlock || !okParagraph || !okLine || block<1 || paragraph<1 || lineNumber<1) continue;
                if (words.size()>=50000) {fail(QStringLiteral("tools.error.ocr_process"),{page+1});return false;}
                bool okX=false,okY=false,okW=false,okH=false;
                const int x=fields.at(6).toInt(&okX), y=fields.at(7).toInt(&okY);
                const int w=fields.at(8).toInt(&okW), h=fields.at(9).toInt(&okH);
                if (!okX || !okY || !okW || !okH || x<0 || y<0 || w<=0 || h<=0 ||
                    x>=layoutImage.width() || y>=layoutImage.height() ||
                    w>layoutImage.width()-x || h>layoutImage.height()-y) continue;
                if (confidence < 70) ++low;
                confidenceSum += confidence;
                if (arabicScript.match(word).hasMatch()) ++arabicWords;
                if (latinScript.match(word).hasMatch()) ++latinWords;
                words.append(QJsonObject{
                    {QStringLiteral("word"), word}, {QStringLiteral("confidence"), confidence},
                    {QStringLiteral("x"), x}, {QStringLiteral("y"), y},
                    {QStringLiteral("width"), w}, {QStringLiteral("height"), h},
                    {QStringLiteral("block"), block}, {QStringLiteral("paragraph"), paragraph},
                    {QStringLiteral("line"), lineNumber}
                });
            }
            }
            if (m_cancelBook.load()) {
                emit bookReady(folder, document.pageCount());
                done(QStringLiteral("book.done.paused"));
                return true;
            }
            QJsonObject record{{QStringLiteral("index"), page},
                {QStringLiteral("originalText"), recognized}, {QStringLiteral("text"), recognized},
                {QStringLiteral("lowConfidence"), low}, {QStringLiteral("words"), words},
                {QStringLiteral("layout"), embedded?BookLayout::plain(recognized):BookLayout::analyze(words, layoutImage)}};
            if (embedded) {
                record.insert(QStringLiteral("textSource"),QStringLiteral("embedded"));
                // Geometry-only reprocessing never replaces manually corrected text or layout.
                if (!previous.isEmpty()) {
                    for (const QString &key:{QStringLiteral("text"),QStringLiteral("originalText"),
                            QStringLiteral("layout"),QStringLiteral("layoutEdited"),QStringLiteral("history"),QStringLiteral("redo")})
                        if (previous.contains(key)) record.insert(key,previous.value(key));
                }
            }
            record.insert(QStringLiteral("ocrWordCount"),int(words.size()));
            if (!words.isEmpty()) record.insert(QStringLiteral("meanConfidence"),confidenceSum/words.size());
            record.insert(QStringLiteral("arabicWordCount"),arabicWords);
            record.insert(QStringLiteral("latinWordCount"),latinWords);
            record.insert(QStringLiteral("scriptEvidence"),BookProject::scriptEvidence(arabicWords,latinWords,int(words.size())));
            record.insert(QStringLiteral("figures"), previous.value(QStringLiteral("figures")).toArray());
            record.insert(QStringLiteral("ocrLanguage"), selectedLanguage);
            record.insert(QStringLiteral("autoLanguage"), autoLanguage);
            record.insert(QStringLiteral("segmentation"), mode);
            if (reviewQuality) {
                const QJsonObject quality=BookProject::scanQuality(image);
                record.insert(QStringLiteral("scanQuality"),quality);
                if (processed) record.insert(QStringLiteral("processedQuality"),BookProject::scanQuality(layoutImage));
                record.insert(QStringLiteral("qualityReview"),quality.value(QStringLiteral("unevenIllumination")).toBool() ||
                    quality.value(QStringLiteral("lowContrast")).toBool() ||
                    quality.value(QStringLiteral("mostlyDark")).toBool() || quality.value(QStringLiteral("mostlyWhite")).toBool() ||
                    quality.value(QStringLiteral("darkEdges")).toBool());
            }
            record.insert(QStringLiteral("rotation"), selectedRotation);
            record.insert(QStringLiteral("orientationReview"),orientationReview);
            if (!orientation.isEmpty()) record.insert(QStringLiteral("orientationConfidence"),orientation.value(QStringLiteral("confidence")).toDouble());
            else if (rotation==-1 && previous.contains(QStringLiteral("orientationConfidence")))
                record.insert(QStringLiteral("orientationConfidence"),previous.value(QStringLiteral("orientationConfidence")));
            record.insert(QStringLiteral("ocrWidth"),layoutImage.width());
            record.insert(QStringLiteral("ocrHeight"),layoutImage.height());
            record.insert(QStringLiteral("enhancement"), selectedEnhancement);
            record.insert(QStringLiteral("bow"), selectedBow);
            record.insert(QStringLiteral("bowReview"), bowReview);
            record.insert(QStringLiteral("corners"), QJsonArray::fromVariantList(selectedCorners));
            record.insert(QStringLiteral("autoCropApplied"), autoCropApplied);
            record.insert(QStringLiteral("processedFile"), processedFile);
            if (targetPage == page && !embedded) BookProject::rememberPrevious(record, previous);
            const QString newProcessed = processedFile.isEmpty() ? QString() : dir.filePath(processedFile);
            if (processed && !BookProject::writePreview(newProcessed, layoutImage)) {
                fail(QStringLiteral("book.error.save")); return false;
            }
            if (!BookProject::writeObject(recordPath, record)) {
                if (!newProcessed.isEmpty()) QFile::remove(newProcessed);
                fail(QStringLiteral("book.error.save")); return false;
            }
            const QString oldFile = previous.value(QStringLiteral("processedFile")).toString();
            const QString pattern = QStringLiteral("^page-%1\\.processed-[a-f0-9-]{36}\\.png$").arg(page + 1, 6, 10, QLatin1Char('0'));
            if (!oldFile.isEmpty() && oldFile != processedFile && QRegularExpression(pattern).match(oldFile).hasMatch())
                QFile::remove(dir.filePath(oldFile));
            if (processed) QFile::remove(recognitionImage);
            txt.close(); tsv.close();
            QFile::remove(out + QStringLiteral(".txt"));
            QFile::remove(out + QStringLiteral(".tsv"));
            ++completed;
            ++recognizedCount;
            recognizedMs += pageClock.elapsed();
        }
        emit bookProgress(page + 1, document.pageCount());
        const int remaining = qMax(0, totalWork - completed);
        const qint64 eta = remaining == 0 ? 0 :
            recognizedCount == 0 ? -1 : qint64(double(recognizedMs) / recognizedCount * remaining);
        emit bookTiming(completed, totalWork, bookClock.elapsed(), eta);
    }
    emit bookReady(folder, document.pageCount());
    done(embedded?QStringLiteral("book.done.embedded"):QStringLiteral("book.done.ocr"), {targetPage >= 0 ? 1 : document.pageCount()});
    return true;
}

bool PdfToolsService::startBookOcr(const QString &input, const QString &folder, const QString &languages, int dpi, bool clean, bool autoCrop, bool autoOrientation, const QVariantMap &scanProfile) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, input, folder, languages, dpi, clean, autoCrop, autoOrientation, scanProfile] {
        QTemporaryDir sourceStage;
        QString local=input;
        if (contentUri(input)) {
            QFile source(input);
            local=sourceStage.filePath(QStringLiteral("selected.pdf"));
            if (!sourceStage.isValid() || !source.open(QIODevice::ReadOnly) ||
                !BookArchive::copyBounded(source,local,8LL*1024*1024*1024,[this]{return m_cancelBook.load();})) {
                if (m_cancelBook.load()) done(QStringLiteral("book.done.paused"));
                else fail(QStringLiteral("error.content_read"));
                return;
            }
        }
        recognizeBook(local, folder, languages, dpi, clean, -1, {}, 0, -1, false, -1, 999, autoCrop,{},autoOrientation,scanProfile);
    });
}
QVariantList PdfToolsService::inspectBookImages(const QStringList &images, const std::function<bool()> &cancelled, const QHash<QString, QString> &entryNames) {
    if (images.isEmpty() || images.size() > 10000) {
        fail(QStringLiteral("book.error.image_selection")); return {};
    }
    QStringList paths;
    QSet<QString> uniquePaths;
    qint64 totalBytes=0;
    for (const QString &entry : images) {
        if (cancelled && cancelled()) return {};
        const QString path = entry.trimmed().isEmpty() ? QString() : normalizePath(entry);
        const QFileInfo file(path);
        if (path.isEmpty() || !file.isFile() || file.isSymLink() || !file.isReadable() || file.size() <= 0 ||
            file.size() > 256LL * 1024 * 1024) {
            fail(QStringLiteral("tools.error.image_read")); return {};
        }
        const QString canonical=file.canonicalFilePath();
        if (canonical.isEmpty() || uniquePaths.contains(canonical) ||
            file.size()>4LL*1024*1024*1024-totalBytes) {
            fail(QStringLiteral("book.error.image_selection")); return {};
        }
        uniquePaths.insert(canonical);
        totalBytes+=file.size();
        paths.append(path);
    }
    const auto normalizedName=[](QString name) {
        for (qsizetype i=0;i<name.size();++i) {
            const int digit=name.at(i).digitValue();
            if (name.at(i).isDigit() && digit>=0 && digit<=9) name[i]=QChar(ushort('0'+digit));
        }
        return name.normalized(QString::NormalizationForm_C);
    };
    QHash<QString,QString> sortKeys;
    for (const QString &path:paths)
        sortKeys.insert(path,normalizedName(entryNames.value(path,QFileInfo(path).fileName())));
    QCollator collator{QLocale(QLocale::English)};
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(paths.begin(), paths.end(), [&collator,&sortKeys](const QString &a, const QString &b) {
        const int order = collator.compare(sortKeys.value(a),sortKeys.value(b));
        return order == 0 ? a < b : order < 0;
    });
    QHash<QString, qsizetype> seen;
    QVariantList result;
    struct PhotoSignature { quint64 bits; double aspect; qsizetype index; };
    QList<PhotoSignature> nearby;
    QHash<QString,qint64> lastNumbers;
    QHash<QString,qsizetype> numberOwners;
    for (qsizetype i = 0; i < paths.size(); ++i) {
        if (cancelled && cancelled()) return {};
        const QString path = paths.at(i);
        QImageReader reader(path);
        if (!reader.canRead()) {
            fail(QStringLiteral("tools.error.book_image_page"), {i + 1}); return {};
        }
        const QSize dimensions = reader.size();
        if (dimensions.isEmpty() || qint64(dimensions.width()) * dimensions.height() > 64000000) {
            fail(QStringLiteral("tools.error.book_image_page"), {i + 1}); return {};
        }
        const QString displayName = entryNames.value(path, QFileInfo(path).fileName());
        const QString digest = BookProject::sourceDigest(path);
        if (digest.isEmpty()) {
            fail(QStringLiteral("tools.error.book_image_page"), {i + 1}); return {};
        }
        const qsizetype previous = seen.value(digest, -1);
        QVariantMap item{
            {QStringLiteral("path"), path},
            {QStringLiteral("name"), displayName},
            {QStringLiteral("preview"), QUrl::fromLocalFile(path)},
            {QStringLiteral("duplicate"), previous >= 0},
            {QStringLiteral("duplicateGroup"),int(previous>=0?previous:i)+1},
            {QStringLiteral("width"),dimensions.width()},
            {QStringLiteral("height"),dimensions.height()},
            {QStringLiteral("bytes"),QFileInfo(path).size()}
        };
        // Full trailing decimal run, grouped by folder and filename prefix.
        const QString base=normalizedName(QFileInfo(displayName).completeBaseName());
        qsizetype digitStart=base.size();
        while (digitStart>0 && base.at(digitStart-1)>=QLatin1Char('0') && base.at(digitStart-1)<=QLatin1Char('9')) --digitStart;
        const qsizetype digits=base.size()-digitStart;
        if (digits>=1 && digits<=9) {
            const QString prefix=normalizedName(QFileInfo(displayName).path()).toCaseFolded()+
                QLatin1Char('/')+base.left(digitStart).toCaseFolded();
            const qint64 number=base.mid(digitStart).toLongLong();
            const qint64 previousNumber=lastNumbers.value(prefix,-1);
            item.insert(QStringLiteral("filenameNumber"),number);
            if (previousNumber>=0 && number>previousNumber+1) {
                item.insert(QStringLiteral("filenameGap"),number-previousNumber-1);
                item.insert(QStringLiteral("gapFirst"),previousNumber+1);
                item.insert(QStringLiteral("gapLast"),number-1);
            }
            const QString key=prefix+QChar(0)+QString::number(number);
            if (numberOwners.contains(key)) {
                item.insert(QStringLiteral("numberCollision"),true);
                const qsizetype first=numberOwners.value(key);
                QVariantMap earlier=result.at(first).toMap();
                earlier.insert(QStringLiteral("numberCollision"),true);
                result[first]=earlier;
            } else numberOwners.insert(key,i);
            lastNumbers.insert(prefix,qMax(previousNumber,number));
        }
        // Bound perceptual comparisons to the previous 32 selected photos.
        // A small difference hash is only a candidate signal, particularly for
        // similar-looking text pages; suppress uniform/low-information images.
        if (dimensions.isValid()) {
            reader.setAutoTransform(true);
            reader.setScaledSize(QSize(96, 96));
            const QImage sample=reader.read();
            if (sample.isNull()) {
                fail(QStringLiteral("tools.error.book_image_page"), {i+1}); return {};
            }
            const QJsonObject quality=BookProject::scanQuality(sample);
            for (const QString &key:{QStringLiteral("lowContrast"),QStringLiteral("mostlyDark"),QStringLiteral("mostlyWhite"),QStringLiteral("darkEdges"),QStringLiteral("unevenIllumination")})
                item.insert(key,quality.value(key).toBool());
            const QImage thumb=sample.scaled(9,8,Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
                .convertToFormat(QImage::Format_Grayscale8);
            if (!thumb.isNull()) {
                int lo = 255, hi = 0, transitions = 0;
                quint64 bits = 0;
                for (int y = 0; y < 8; ++y) {
                    const uchar *row = thumb.constScanLine(y);
                    for (int x = 0; x < 9; ++x) { lo = qMin(lo, int(row[x])); hi = qMax(hi, int(row[x])); }
                    for (int x = 0; x < 8; ++x) {
                        if (row[x] > row[x+1]) bits |= quint64(1) << (y * 8 + x);
                        if (qAbs(int(row[x]) - int(row[x+1])) >= 12) ++transitions;
                    }
                }
                if (hi - lo >= 40 && transitions >= 12) {
                    const double aspect = double(dimensions.width()) / dimensions.height();
                    for (const PhotoSignature &candidate : nearby) {
                        if (qAbs(candidate.aspect / aspect - 1.0) > 0.03) continue;
                        quint64 difference = bits ^ candidate.bits;
                        int distance = 0;
                        while (difference) { difference &= difference - 1; ++distance; }
                        if (distance <= 4) {
                            item.insert(QStringLiteral("similar"), true);
                            QVariantMap earlier = result.at(candidate.index).toMap();
                            earlier.insert(QStringLiteral("similar"), true);
                            result[candidate.index] = earlier;
                        }
                    }
                    nearby.append({bits, aspect, i});
                    if (nearby.size() > 32) nearby.removeFirst();
                }
            }
        }
        if (previous >= 0) {
            QVariantMap first = result.at(previous).toMap();
            first.insert(QStringLiteral("duplicate"), true);
            result[previous] = first;
        } else {
            seen.insert(digest, i);
        }
        result.append(item);
    }
    return result;
}
bool PdfToolsService::startInspectBookImages(const QStringList &images) {
    if (busy()) return false;
    discardBookZipReview();
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, images] {
        const auto cancelled=[this] {return m_cancelBook.load();};
        if (images.isEmpty() || images.size()>10000) {fail(QStringLiteral("book.error.image_selection"));return;}
        const bool needsStaging=std::any_of(images.begin(),images.end(),contentUri);
        if (!needsStaging) {
            const QVariantList result=inspectBookImages(images,cancelled);
            if (cancelled()) done(QStringLiteral("book.done.paused"));
            else if (!result.isEmpty()) emit bookImagesReady(result);
            return;
        }
        const auto stage=std::make_shared<QTemporaryDir>();
        if (!stage->isValid()) {fail(QStringLiteral("tools.error.temp"));return;}
        QStringList paths;
        QHash<QString,QString> names;
        QSet<QString> seenUris;
        const QSet<QByteArray> formats{"jpg","jpeg","png","bmp","tif","tiff","webp","heic","heif"};
        qint64 bytes=0;
        for (qsizetype i=0;i<images.size();++i) {
            if (cancelled()) {done(QStringLiteral("book.done.paused"));return;}
            const QString entry=images.at(i);
            if (!contentUri(entry)) {
                const QString path=entry.trimmed().isEmpty()?QString():normalizePath(entry);
                const QFileInfo file(path);
                if (path.isEmpty() || !file.isFile() || file.isSymLink() || !file.isReadable() ||
                    file.size()<=0 || file.size()>256LL*1024*1024 ||
                    file.size()>4LL*1024*1024*1024-bytes) {
                    fail(QStringLiteral("book.error.image_selection"));return;
                }
                bytes+=file.size();
                paths.append(path);
                continue;
            }
            const QString key=QUrl(entry).toString(QUrl::FullyEncoded);
            if (seenUris.contains(key)) {fail(QStringLiteral("book.error.image_selection"));return;}
            seenUris.insert(key);
            QFile source(entry);
            const QString temporary=stage->filePath(QStringLiteral("input-%1.tmp").arg(i+1,6,10,QLatin1Char('0')));
            if (!source.open(QIODevice::ReadOnly) ||
                !BookArchive::copyBounded(source,temporary,qMin(256LL*1024*1024,4LL*1024*1024*1024-bytes),cancelled)) {
                if (cancelled()) done(QStringLiteral("book.done.paused"));
                else fail(QStringLiteral("tools.error.image_read"));
                return;
            }
            source.close();
            bytes+=QFileInfo(temporary).size();
            QByteArray format;
            {
                QImageReader probe(temporary);
                probe.setDecideFormatFromContent(true);
                format=probe.format().toLower();
                const QSize size=probe.size();
                if (!formats.contains(format) || !probe.canRead() || !size.isValid() ||
                    qint64(size.width())*size.height()>64000000) {
                    fail(QStringLiteral("tools.error.book_image_page"),{i+1});return;
                }
            }
            const QString generated=QStringLiteral("photo-%1.%2").arg(i+1,6,10,QLatin1Char('0')).arg(QString::fromLatin1(format));
            const QString path=stage->filePath(generated);
            if (!QFile::rename(temporary,path)) {fail(QStringLiteral("book.error.save"));return;}
            // SAF document identifiers can contain private path information.
            // Use a generated selection-order name instead of persisting the URI.
            names.insert(path,generated);
            paths.append(path);
        }
        const QVariantList result=inspectBookImages(paths,cancelled,names);
        if (cancelled()) {done(QStringLiteral("book.done.paused"));return;}
        if (result.isEmpty()) return;
        QMetaObject::invokeMethod(this,[this,stage,paths,names,result] {
            if (m_cancelBook.load()) {done(QStringLiteral("book.done.paused"));return;}
            m_archiveReview=stage;
            m_archiveReviewImages=paths;
            m_archiveReviewNames=names;
            emit bookImagesReady(result);
        },Qt::QueuedConnection);
    });
}
bool PdfToolsService::startInspectBookFolder(const QString &folder) {
    if (busy()) return false;
    discardBookZipReview();
    return beginAsync(QStringLiteral("bookInspect"), [this, folder] {
        const QString path = folder.trimmed().isEmpty() ? QString() : normalizePath(folder);
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            fail(QStringLiteral("tools.error.path")); return;
        }
        const QSet<QString> formats{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
            QStringLiteral("bmp"), QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("webp"),
            QStringLiteral("heic"), QStringLiteral("heif")};
        QStringList filters;
        for (const QByteArray &format : QImageReader::supportedImageFormats()) {
            const QString ext = QString::fromLatin1(format).toLower();
            if (formats.contains(ext)) filters << QStringLiteral("*.") + ext;
        }
        if (filters.isEmpty()) { fail(QStringLiteral("tools.error.image_read")); return; }
        const QFileInfoList files = QDir(path).entryInfoList(filters, QDir::Files | QDir::Readable | QDir::NoSymLinks);
        QStringList images;
        for (const QFileInfo &file : files) images << file.absoluteFilePath();
        const QVariantList result = inspectBookImages(images);
        if (!result.isEmpty()) emit bookImagesReady(result);
    });
}
void PdfToolsService::discardBookZipReview() {
    m_archiveReviewImages.clear();
    m_archiveReviewNames.clear();
    m_archiveReview.reset();
}
bool PdfToolsService::startInspectBookZip(const QString &archive) {
    if (busy()) return false;
    discardBookZipReview();
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, archive] {
        QTemporaryDir sourceStage;
        const QString local=contentUri(archive)?stageContentArchive(archive,sourceStage,[this]{return m_cancelBook.load();}):
            (archive.trimmed().isEmpty()?QString():normalizePath(archive));
        const auto stage = std::make_shared<QTemporaryDir>();
        if (!stage->isValid()) { fail(QStringLiteral("tools.error.temp")); return; }
        QStringList images;
        const auto cancelled = [this] { return m_cancelBook.load(); };
        QHash<QString, QString> entryNames;
        if (!BookArchive::extractImages(local, stage->path(), images, cancelled, &entryNames)) {
            if (cancelled()) done(QStringLiteral("book.done.paused"));
            else fail(QStringLiteral("book.error.archive"));
            return;
        }
        const QVariantList result = inspectBookImages(images, cancelled, entryNames);
        if (cancelled()) { done(QStringLiteral("book.done.paused")); return; }
        if (result.isEmpty()) return;
        QMetaObject::invokeMethod(this, [this, stage, images, result, entryNames] {
            if (m_cancelBook.load()) { done(QStringLiteral("book.done.paused")); return; }
            m_archiveReview = stage;
            m_archiveReviewImages = images;
            m_archiveReviewNames = entryNames;
            emit bookImagesReady(result);
        }, Qt::QueuedConnection);
    });
}
bool PdfToolsService::startBookFromReviewedZip(const QStringList &images, const QString &folder, bool clean,
                                                int spreadOrder, const QString &languages, int dpi, bool autoCrop, bool autoOrientation, const QVariantMap &scanProfile) {
    if (busy()) return false;
    if (!m_archiveReview || !BookArchive::validSelection(m_archiveReviewImages, images)) {
        fail(QStringLiteral("book.error.archive")); return false;
    }
    const auto stage = m_archiveReview;
    const auto entryNames = m_archiveReviewNames;
    m_cancelBook.store(false);
    const bool started = beginAsync(QStringLiteral("bookOcr"), [this, stage, images, folder, clean, spreadOrder, languages, dpi, autoCrop, entryNames, autoOrientation, scanProfile] {
        // Keep the private staged images alive until retainPhotos has copied them.
        if (stage->isValid()) bookFromImages(images, folder, clean, spreadOrder, languages, dpi, autoCrop, entryNames,autoOrientation,scanProfile);
    });
    if (started) discardBookZipReview();
    return started;
}
bool PdfToolsService::bookFromImages(const QStringList &images, const QString &folderPath, bool clean, int spreadOrder, const QString &languages, int dpi, bool autoCrop,
                                     const QHash<QString, QString> &entryNames, bool autoOrientation, const QVariantMap &scanProfile) {
    const QString folder = folderPath.trimmed().isEmpty() ? QString() : normalizePath(folderPath);
    const QDir dir(folder);
    if (languages!=QStringLiteral("embedded") && m_tesseract.isEmpty()) { fail(QStringLiteral("tools.error.tesseract_missing")); return false; }
    if (languages==QStringLiteral("embedded")) autoOrientation=false;
    static const QRegularExpression languagePattern(QStringLiteral("^[A-Za-z0-9_+.-]+$"));
    if (!languagePattern.match(languages).hasMatch() || languages.size() > 100 || dpi < 100 || dpi > 300) {
        fail(QStringLiteral("tools.error.ocr_language")); return false;
    }
    if (folder.isEmpty() || !QFileInfo(folder).isDir() || QFileInfo(folder).isSymLink() ||
        !dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty()) {
        fail(QStringLiteral("book.error.folder")); return false;
    }
    const QJsonObject profile=QJsonObject::fromVariantMap(scanProfile);
    if (!BookProject::validScanProfile(profile)) { fail(QStringLiteral("book.error.folder")); return false; }
    QVariantMap retainedSettings{{QStringLiteral("languages"),languages},{QStringLiteral("dpi"),dpi},
        {QStringLiteral("clean"),clean},{QStringLiteral("autoCrop"),autoCrop},{QStringLiteral("autoOrientation"),autoOrientation}};
    for (const QString &key:{QStringLiteral("defaultEnhancement"),QStringLiteral("defaultSegmentation"),
        QStringLiteral("autoBow"),QStringLiteral("qualityReview")})
        if (scanProfile.contains(key)) retainedSettings.insert(key,scanProfile.value(key));
    const QString source = dir.filePath(QStringLiteral("source.pdf"));
    QStringList localInputs, retained;
    for (const QString &image : images)
        localInputs.append(image.trimmed().isEmpty() ? QString() : normalizePath(image));
    if (!BookProject::retainPhotos(localInputs, folder, spreadOrder, retained,
            retainedSettings,
            [this] { return m_cancelBook.load(); }, entryNames)) {
        if (m_cancelBook.load()) done(QStringLiteral("book.done.paused"));
        else fail(QStringLiteral("book.error.save"));
        return false;
    }
    if (m_cancelBook.load()) { done(QStringLiteral("book.done.paused")); return true; }
    if (!writeImagesPdf(retained, source, spreadOrder, true, true)) {
        // Retained copies and settings allow retry even after original files disappear.
        if (m_cancelBook.load()) { done(QStringLiteral("book.done.paused")); return true; }
        return false;
    }
    if (m_cancelBook.load()) { done(QStringLiteral("book.done.paused")); return true; }
    return recognizeBook(source, folder, languages, dpi, clean, -1, {}, 0, -1, false, -1, 999, autoCrop,{},autoOrientation,scanProfile);
}
bool PdfToolsService::startBookFromImages(const QStringList &images, const QString &folder, bool clean, int spreadOrder, const QString &languages, int dpi, bool autoCrop, bool autoOrientation, const QVariantMap &scanProfile) {
    if (busy()) return false;
    if (m_archiveReview) return startBookFromReviewedZip(images,folder,clean,spreadOrder,languages,dpi,autoCrop,autoOrientation,scanProfile);
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, images, folder, clean, spreadOrder, languages, dpi, autoCrop, autoOrientation, scanProfile] {
        bookFromImages(images, folder, clean, spreadOrder, languages, dpi, autoCrop,{},autoOrientation,scanProfile);
    });
}
bool PdfToolsService::startBookFromZip(const QString &archive, const QString &folder, bool clean, int spreadOrder, const QString &languages, int dpi, bool autoCrop, bool autoOrientation, const QVariantMap &scanProfile) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, archive, folder, clean, spreadOrder, languages, dpi, autoCrop,autoOrientation,scanProfile] {
        if (languages!=QStringLiteral("embedded") && m_tesseract.isEmpty()) { fail(QStringLiteral("tools.error.tesseract_missing")); return; }
        QTemporaryDir sourceStage;
        const QString local=contentUri(archive)?stageContentArchive(archive,sourceStage,[this]{return m_cancelBook.load();}):
            (archive.trimmed().isEmpty()?QString():normalizePath(archive));
        QTemporaryDir temporary;
        if (!temporary.isValid()) { fail(QStringLiteral("tools.error.temp")); return; }
        QStringList images;
        QHash<QString, QString> entryNames;
        if (!BookArchive::extractImages(local, temporary.path(), images,
                                        [this] { return m_cancelBook.load(); }, &entryNames)) {
            if (m_cancelBook.load()) done(QStringLiteral("book.done.paused"));
            else fail(QStringLiteral("book.error.archive"));
            return;
        }
        if (m_cancelBook.load()) { done(QStringLiteral("book.done.paused")); return; }
        bookFromImages(images, folder, clean, spreadOrder, languages, dpi, autoCrop, entryNames,autoOrientation,scanProfile);
    });
}
bool PdfToolsService::appendBookPdf(const QString &folderPath, const QString &inputPath) {
    if (!busy()) m_cancelBook.store(false);
    if (!contentUri(inputPath)) return appendBookPdfInternal(folderPath,inputPath,nullptr);
    QTemporaryDir stage;
    QFile input(inputPath);
    if (!stage.isValid() || !input.open(QIODevice::ReadOnly)) {fail(QStringLiteral("error.content_read"));return false;}
    const QString path=stage.filePath(QStringLiteral("addition.pdf"));
    if (!BookArchive::copyBounded(input,path,8LL*1024*1024*1024,[this]{return m_cancelBook.load();})) {
        if (m_cancelBook.load()) {
            const QString folder=normalizePath(folderPath);
            const QJsonObject project=BookProject::manifest(folder);
            if (!project.isEmpty()) emit bookReady(folder,project.value(QStringLiteral("pageCount")).toInt());
            done(QStringLiteral("book.done.paused"));return true;
        }
        fail(QStringLiteral("error.content_read"));return false;
    }
    input.close();
    return appendBookPdfInternal(folderPath,path,nullptr);
}
bool PdfToolsService::appendBookPdfInternal(const QString &folderPath, const QString &inputPath, QTemporaryDir *photoStage) {
    if (m_qpdf.isEmpty()) { fail(QStringLiteral("tools.error.qpdf_missing")); return false; }
    if (!busy()) m_cancelBook.store(false);
    const QString folder = normalizePath(folderPath);
    const QString input = normalizePath(inputPath);
    QJsonObject project = BookProject::manifest(folder);
    if (project.isEmpty() || !QFileInfo(folder).isDir() || QFileInfo(folder).isSymLink()) {
        fail(QStringLiteral("book.error.folder")); return false;
    }
    if (project.value(QStringLiteral("languages")).toString()!=QStringLiteral("embedded") && m_tesseract.isEmpty()) {
        fail(QStringLiteral("tools.error.tesseract_missing"));return false;
    }
    // Do not build a new source revision on top of a project whose retained
    // photo evidence is already incomplete or whose append batches are orphaned.
    const QFileInfo originalDir(QDir(folder).filePath(QStringLiteral("originals")));
    const bool originalsExpected = project.value(QStringLiteral("retainedPhotos")).toBool() ||
        project.contains(QStringLiteral("photoIndexSha256")) || originalDir.exists() || originalDir.isSymLink();
    QStringList verifiedOriginals;
    int mappedOriginalPages = 0;
    // A photo append owns one temporary photos-XXXXXX directory. Validate all
    // previously published batches before creating it (appendBookImages), then
    // let the candidate-manifest verification below validate this pending batch.
    // Treating our own staging directory as an orphan would reject every append.
    if ((!photoStage && !BookProject::verifyAppendedPhotoBatches(folder,project)) ||
        (originalsExpected &&
         (!BookProject::verifyOriginalPhotos(folder,verifiedOriginals,mappedOriginalPages) ||
          mappedOriginalPages > project.value(QStringLiteral("pageCount")).toInt()))) {
        fail(QStringLiteral("book.error.append_images")); return false;
    }
    const QString current = BookProject::projectSource(folder, project);
    const QFileInfo oldFile(current), addition(input);
    constexpr qint64 maxSourceBytes = 8LL * 1024 * 1024 * 1024;
    if (current.isEmpty() || !oldFile.isFile() || oldFile.isSymLink() ||
        !addition.isFile() || addition.isSymLink() ||
        oldFile.canonicalFilePath() == addition.canonicalFilePath() ||
        oldFile.size() <= 0 || addition.size() <= 0 ||
        oldFile.size() > maxSourceBytes || addition.size() > maxSourceBytes - oldFile.size() ||
        BookProject::sourceDigest(current) != project.value(QStringLiteral("sha256")).toString()) {
        fail(QStringLiteral("book.error.append")); return false;
    }
    QPdfDocument oldPdf, newPdf;
    QString errorKey;
    if (!loadPdf(oldPdf, current, QString(), &errorKey) || !loadPdf(newPdf, input, QString(), &errorKey)) {
        fail(errorKey); return false;
    }
    const int oldCount = project.value(QStringLiteral("pageCount")).toInt();
    QJsonArray outputOrder;
    if (project.contains(QStringLiteral("exportPageOrder"))) {
        outputOrder = BookProject::exportPageOrder(project);
        if (outputOrder.isEmpty()) { fail(QStringLiteral("book.error.export_order")); return false; }
    }
    if (oldPdf.pageCount() != oldCount || newPdf.pageCount() < 1 ||
        newPdf.pageCount() > 100000 - oldCount) {
        fail(QStringLiteral("book.error.append")); return false;
    }
    const int newCount = oldCount + newPdf.pageCount();
    if (photoStage) {
        const QString stagePath = photoStage->path();
        const QString indexDigest = BookProject::sourceDigest(QDir(stagePath).filePath(QStringLiteral("originals/index.json")));
        QJsonArray batches = project.value(QStringLiteral("appendedPhotoBatches")).toArray();
        if (indexDigest.isEmpty() || (project.contains(QStringLiteral("appendedPhotoBatches")) &&
            !project.value(QStringLiteral("appendedPhotoBatches")).isArray()) ||
            QDir(folder).canonicalPath() != QFileInfo(stagePath).dir().canonicalPath()) {
            fail(QStringLiteral("book.error.append_images")); return false;
        }
        batches.append(QJsonObject{{QStringLiteral("folder"),QFileInfo(stagePath).fileName()},
            {QStringLiteral("firstPage"),oldCount},{QStringLiteral("pageCount"),newCount-oldCount},
            {QStringLiteral("indexSha256"),indexDigest}});
        QJsonObject candidate = project;
        candidate.insert(QStringLiteral("pageCount"),newCount);
        candidate.insert(QStringLiteral("appendedPhotoBatches"),batches);
        if (!BookProject::verifyAppendedPhotoBatches(folder,candidate)) {
            fail(QStringLiteral("book.error.append_images")); return false;
        }
        project.insert(QStringLiteral("appendedPhotoBatches"),batches);
    }
    QTemporaryDir temporary(QDir(folder).filePath(QStringLiteral(".append-XXXXXX")));
    if (!temporary.isValid()) { fail(QStringLiteral("tools.error.temp")); return false; }
    const QString merged = temporary.filePath(QStringLiteral("combined.pdf"));
    // Merge directly into a single staged output. qpdf exit 3 means
    // warnings: allow a candidate only, then require a separate clean check.
    int mergeExit = -1;
    const bool mergedOk = runProcess(m_qpdf, {QStringLiteral("--empty"), QStringLiteral("--pages"),
        current, QStringLiteral("1-z"), input, QStringLiteral("1-z"), QStringLiteral("--"), merged},
        240000, nullptr, nullptr, &mergeExit, true);
    if (m_cancelBook.load()) {
        emit bookReady(folder, oldCount);
        done(QStringLiteral("book.done.paused"));
        return true;
    }
    if ((!mergedOk && mergeExit != 3) ||
        QFileInfo(merged).size() <= 0 || QFileInfo(merged).size() > maxSourceBytes) {
        fail(QStringLiteral("book.error.append_merge"), {mergeExit}); return false;
    }
    int checkExit = -1;
    if (!runProcess(m_qpdf, {QStringLiteral("--check"), merged}, 240000, nullptr, nullptr, &checkExit, true)) {
        if (m_cancelBook.load()) {
            emit bookReady(folder, oldCount);
            done(QStringLiteral("book.done.paused"));
            return true;
        }
        fail(QStringLiteral("book.error.append_check"), {checkExit}); return false;
    }
    QPdfDocument verified;
    if (!loadPdf(verified, merged, QString(), &errorKey) || verified.pageCount() != newCount) {
        fail(QStringLiteral("book.error.append_count")); return false;
    }
    qint64 verifiedCharacters = 0;
    if (!verifyPdfPageRange(oldPdf,0,verified,0,oldCount,verifiedCharacters) ||
        !verifyPdfPageRange(newPdf,0,verified,oldCount,newPdf.pageCount(),verifiedCharacters)) {
        fail(QStringLiteral("tools.error.page_verify")); return false;
    }
    verified.close();
    oldPdf.close();
    newPdf.close();
    const QString digest = BookProject::sourceDigest(merged);
    if (digest.isEmpty()) { fail(QStringLiteral("book.error.append")); return false; }
    if (m_cancelBook.load()) {
        emit bookReady(folder, oldCount);
        done(QStringLiteral("book.done.paused"));
        return true;
    }
    const QString name = QStringLiteral("source-%1.pdf").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString destination = QDir(folder).filePath(name);
    // Commit the immutable new source first. A crash before the atomic manifest
    // write leaves the old source and all existing page records authoritative.
    // Do not rename a PDF recently opened by QtPdf: Windows may still
    // hold a handle. Stream to a separate QSaveFile and verify its digest.
    if (!BookProject::publishSourceVersion(merged, folder, name, digest)) {
        fail(QStringLiteral("book.error.append_publish")); return false;
    }
    const QString previousVersion = project.value(QStringLiteral("sourceVersion")).toString();
    project.insert(QStringLiteral("sourceVersion"), name);
    project.insert(QStringLiteral("retainedSource"), true);
    project.insert(QStringLiteral("pageCount"), newCount);
    if (!outputOrder.isEmpty()) {
        for (int i = oldCount; i < newCount; ++i) outputOrder.append(i);
        project.insert(QStringLiteral("exportPageOrder"), outputOrder);
    }
    project.insert(QStringLiteral("sha256"), digest);
    if (!BookProject::writeObject(QDir(folder).filePath(QStringLiteral("book.json")), project)) {
        QFile::remove(destination);
        fail(QStringLiteral("book.error.save")); return false;
    }
    // The committed manifest now owns the immutable retained-photo batch.
    if (photoStage) photoStage->setAutoRemove(false);
    // Never delete the initial source.pdf or an external source.
    if (!previousVersion.isEmpty() && current == QDir(folder).filePath(previousVersion))
        QFile::remove(current);
    if (m_cancelBook.load()) {
        emit bookReady(folder, newCount);
        done(QStringLiteral("book.done.paused"));
        return true;
    }
    const bool recognized = recognizeBook(destination, folder, project.value(QStringLiteral("languages")).toString(),
        project.value(QStringLiteral("dpi")).toInt(), project.value(QStringLiteral("clean")).toBool(),
        -1, {}, 0, -1, false, -1, 999, project.value(QStringLiteral("autoCrop")).toBool());
    return recognized;
}
bool PdfToolsService::startAppendBookPdf(const QString &folder, const QString &input) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, folder, input] {
        if (!appendBookPdf(folder, input)) {
            const QString path = normalizePath(folder);
            const QJsonObject project = BookProject::manifest(path);
            if (!project.isEmpty()) emit bookReady(path, project.value(QStringLiteral("pageCount")).toInt());
        }
    });
}
bool PdfToolsService::appendBookImages(const QString &folderPath, const QStringList &images, int spreadOrder,
                                       const QHash<QString, QString> &entryNames) {
    if (m_qpdf.isEmpty()) { fail(QStringLiteral("tools.error.qpdf_missing")); return false; }
    if (!busy()) m_cancelBook.store(false);
    const QString folder = folderPath.trimmed().isEmpty() ? QString() : normalizePath(folderPath);
    const QJsonObject project = BookProject::manifest(folder);
    if (folder.isEmpty() || project.isEmpty() || QFileInfo(folder).isSymLink()) {
        fail(QStringLiteral("book.error.folder")); return false;
    }
    if (project.value(QStringLiteral("languages")).toString()!=QStringLiteral("embedded") && m_tesseract.isEmpty()) {
        fail(QStringLiteral("tools.error.tesseract_missing"));return false;
    }
    // Check published inventory before creating our own photos-XXXXXX staging
    // directory, otherwise the strict orphan detector correctly flags that
    // temporary directory as an unindexed batch.
    if (!BookProject::verifyAppendedPhotoBatches(folder,project)) {
        fail(QStringLiteral("book.error.append_images")); return false;
    }
    // A separate immutable photo batch is published by the same manifest
    // commit as the new source PDF. Failure before publication cleans it up.
    QTemporaryDir stage(QDir(folder).filePath(QStringLiteral("photos-XXXXXX")));
    QTemporaryDir conversion;
    if (!stage.isValid() || !conversion.isValid()) { fail(QStringLiteral("tools.error.temp")); return false; }
    QStringList inputs, retained;
    for (const QString &image : images)
        inputs.append(image.trimmed().isEmpty() ? QString() : normalizePath(image));
    if (!BookProject::retainPhotos(inputs, stage.path(), spreadOrder, retained, {},
                                   [this] { return m_cancelBook.load(); }, entryNames)) {
        if (m_cancelBook.load()) { emit bookReady(folder, project.value(QStringLiteral("pageCount")).toInt()); done(QStringLiteral("book.done.paused")); return true; }
        fail(QStringLiteral("book.error.append_images")); return false;
    }
    const QString addition = conversion.filePath(QStringLiteral("addition.pdf"));
    if (!writeImagesPdf(retained, addition, spreadOrder, true, true)) {
        if (m_cancelBook.load()) { emit bookReady(folder, project.value(QStringLiteral("pageCount")).toInt()); done(QStringLiteral("book.done.paused")); return true; }
        return false;
    }
    if (m_cancelBook.load()) {
        emit bookReady(folder, project.value(QStringLiteral("pageCount")).toInt());
        done(QStringLiteral("book.done.paused")); return true;
    }
    return appendBookPdfInternal(folder, addition, &stage);
}
bool PdfToolsService::appendBookZip(const QString &folderPath, const QString &archive, int spreadOrder) {
    if (!busy()) m_cancelBook.store(false);
    const QString folder=normalizePath(folderPath);
    const QJsonObject project=BookProject::manifest(folder);
    if (folderPath.trimmed().isEmpty() || project.isEmpty()) {
        fail(QStringLiteral("book.error.folder")); return false;
    }
    if (m_qpdf.isEmpty()) { fail(QStringLiteral("tools.error.qpdf_missing")); return false; }
    if (project.value(QStringLiteral("languages")).toString()!=QStringLiteral("embedded") && m_tesseract.isEmpty()) {
        fail(QStringLiteral("tools.error.tesseract_missing"));return false;
    }
    QTemporaryDir stage;
    if (!stage.isValid()) { fail(QStringLiteral("tools.error.temp")); return false; }
    QStringList images;
    QHash<QString,QString> names;
    QTemporaryDir sourceStage;
    const QString local=contentUri(archive)?stageContentArchive(archive,sourceStage,[this]{return m_cancelBook.load();}):normalizePath(archive);
    if (!BookArchive::extractImages(local,stage.path(),images,
            [this] { return m_cancelBook.load(); }, &names)) {
        if (m_cancelBook.load()) {
            emit bookReady(folder,project.value(QStringLiteral("pageCount")).toInt());
            done(QStringLiteral("book.done.paused")); return true;
        }
        fail(QStringLiteral("book.error.archive")); return false;
    }
    return appendBookImages(folder,images,spreadOrder,names);
}
bool PdfToolsService::startAppendBookReviewedZip(const QString &folder, const QStringList &images, int spreadOrder) {
    if (busy()) return false;
    if (!m_archiveReview || !m_archiveReview->isValid() ||
        !BookArchive::validSelection(m_archiveReviewImages,images)) {
        fail(QStringLiteral("book.error.archive")); return false;
    }
    if (folder.trimmed().isEmpty() || BookProject::manifest(normalizePath(folder)).isEmpty()) {
        fail(QStringLiteral("book.error.folder")); return false;
    }
    const auto stage=m_archiveReview;
    const auto names=m_archiveReviewNames;
    m_cancelBook.store(false);
    const bool started=beginAsync(QStringLiteral("bookOcr"),[this,stage,names,folder,images,spreadOrder] {
        if (!stage->isValid() || !appendBookImages(folder,images,spreadOrder,names)) {
            const QString path=normalizePath(folder);
            const QJsonObject project=BookProject::manifest(path);
            if (!project.isEmpty()) emit bookReady(path,project.value(QStringLiteral("pageCount")).toInt());
        }
    });
    if (started) discardBookZipReview();
    return started;
}
bool PdfToolsService::startAppendBookImages(const QString &folder, const QStringList &images, int spreadOrder) {
    if (busy()) return false;
    if (m_archiveReview) return startAppendBookReviewedZip(folder,images,spreadOrder);
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, folder, images, spreadOrder] {
        if (!appendBookImages(folder, images, spreadOrder)) {
            const QString path = normalizePath(folder);
            const QJsonObject project = BookProject::manifest(path);
            if (!project.isEmpty()) emit bookReady(path, project.value(QStringLiteral("pageCount")).toInt());
        }
    });
}
bool PdfToolsService::resumeBook(const QString &folder) {
    const QJsonObject project = BookProject::manifest(normalizePath(folder));
    if (project.isEmpty()) {
        const QString path = normalizePath(folder);
        if (busy() || BookProject::pendingPhotoImport(path).isEmpty()) {
            fail(QStringLiteral("book.error.folder")); return false;
        }
        m_cancelBook.store(false);
        return beginAsync(QStringLiteral("bookOcr"), [this, path] {
            QStringList photos;
            QVariantMap settings;
            if (!BookProject::recoverPhotos(path, photos, settings)) {
                fail(QStringLiteral("book.error.recover_photos")); return;
            }
            const QString source = QDir(path).filePath(QStringLiteral("source.pdf"));
            if (!writeImagesPdf(photos, source, settings.value(QStringLiteral("spreadOrder")).toInt(), true, true)) {
                if (m_cancelBook.load()) done(QStringLiteral("book.done.paused"));
                return;
            }
            if (m_cancelBook.load()) { done(QStringLiteral("book.done.paused")); return; }
            recognizeBook(source, path, settings.value(QStringLiteral("languages")).toString(),
                settings.value(QStringLiteral("dpi")).toInt(), settings.value(QStringLiteral("clean")).toBool(),
                -1, {}, 0, -1, false, -1, 999, settings.value(QStringLiteral("autoCrop")).toBool(),{},settings.value(QStringLiteral("autoOrientation")).toBool(),settings);
        });
    }
    const QString source = BookProject::projectSource(normalizePath(folder), project);
    if (source.isEmpty()) { fail(QStringLiteral("tools.error.input_missing")); return false; }
    return startBookOcr(source, folder, project.value(QStringLiteral("languages")).toString(),
        project.value(QStringLiteral("dpi")).toInt(), project.value(QStringLiteral("clean")).toBool(),
        project.value(QStringLiteral("autoCrop")).toBool());
}
QVariantMap PdfToolsService::previewBookScanFilter(const QString &folder,int page,int mode) const {
    if (busy() || folder.trimmed().isEmpty() || mode<0 || mode>9) return {};
    const QString path=normalizePath(folder);
    const QJsonObject project=BookProject::manifest(path);
    if (project.isEmpty() || page<0 || page>=project.value(QStringLiteral("pageCount")).toInt()) return {};
    const QJsonObject record=BookProject::readObject(BookProject::pagePath(path,page,QStringLiteral("json")));
    if (!BookProject::validPageRecord(record,page)) return {};
    const QString imagePath=BookProject::pagePath(path,page,QStringLiteral("png"));
    const QFileInfo file(imagePath);
    if (!file.isFile() || file.isSymLink() || file.size()<=0 || file.size()>128LL*1024*1024) return {};
    QImageReader reader(imagePath,"PNG");
    const QSize size=reader.size();
    if (!size.isValid() || qint64(size.width())*size.height()>16000000) return {};
    if (size.width()>640 || size.height()>640)
        reader.setScaledSize(size.scaled(640,640,Qt::KeepAspectRatio));
    return BookProject::scanFilterPreview(reader.read(),mode);
}
QVariantList PdfToolsService::bookSuggestedCorners(const QString &folder, int page) {
    if (busy()) return {};
    const QVariantMap record = BookProject::page(normalizePath(folder), page);
    if (record.isEmpty()) return {};
    const QString path = BookProject::pagePath(normalizePath(folder), page, QStringLiteral("png"));
    QImageReader reader(path);
    const QSize size = reader.size();
    if (!size.isValid()) return {};
    reader.setScaledSize(size.scaled(640, 640, Qt::KeepAspectRatio));
    return BookProject::suggestPageCorners(reader.read());
}
bool PdfToolsService::recognizeBookPageAgain(const QString &folder, int page, const QVariantList &corners, int segmentation, int rotation, bool resetCorners, int enhancement, int bow, const QString &pageLanguage) {
    if (busy()) return false;
    const QString path = normalizePath(folder);
    const QJsonObject project = BookProject::manifest(path);
    if (project.isEmpty() || page < 0 || page >= project.value(QStringLiteral("pageCount")).toInt()) {
        fail(QStringLiteral("book.error.folder")); return false;
    }
    const QString source = BookProject::projectSource(path, project);
    if (source.isEmpty()) { fail(QStringLiteral("tools.error.input_missing")); return false; }
    const QString languages = project.value(QStringLiteral("languages")).toString();
    const int dpi = project.value(QStringLiteral("dpi")).toInt();
    const bool clean = project.value(QStringLiteral("clean")).toBool();
    const bool autoCrop = project.value(QStringLiteral("autoCrop")).toBool();
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, source, path, languages, dpi, clean, page, corners, segmentation, rotation, resetCorners, enhancement, bow, autoCrop, pageLanguage] {
        recognizeBook(source, path, languages, dpi, clean, page, corners, segmentation, rotation, resetCorners, enhancement, bow, autoCrop, pageLanguage);
    });
}
bool PdfToolsService::restoreBookRevision(const QString &folder, int page) {
    if (busy() || !BookProject::restorePrevious(normalizePath(folder), page)) {
        fail(QStringLiteral("book.error.save")); return false;
    }
    return true;
}
bool PdfToolsService::redoBookRevision(const QString &folder, int page) {
    if (busy() || !BookProject::restoreNext(normalizePath(folder), page)) {
        fail(QStringLiteral("book.error.save")); return false;
    }
    return true;
}
QStringList PdfToolsService::bookSuggestions(const QString &folder, int page, const QString &word) {
    return BookProject::suggest(normalizePath(folder), page, word);
}
bool PdfToolsService::addBookDictionaryWord(const QString &folder, const QString &word) {
    if (busy() || !BookProject::addDictionaryWord(normalizePath(folder), word)) {
        fail(QStringLiteral("book.error.save")); return false;
    }
    return true;
}
bool PdfToolsService::startBookReplacementPreview(const QString &folder,const QString &needle,const QString &replacement,const QVariantMap &options) {
    return beginAsync(QStringLiteral("bookReplacePreview"), [this,folder,needle,replacement,options] {
        const QVariantMap result=BookProject::previewReplacement(normalizePath(folder),needle,replacement,options);
        if (result.isEmpty()) fail(QStringLiteral("book.error.search"));
        emit bookReplacementPreviewReady(result);
    });
}
bool PdfToolsService::startBookReplaceAll(const QString &folder, const QString &needle, const QString &replacement,const QVariantMap &options) {
    return beginAsync(QStringLiteral("bookReplace"), [this, folder, needle, replacement,options] {
        const QString path = normalizePath(folder);
        int count = 0, pages = 0;
        const bool ok = BookProject::replaceAll(path, needle, replacement, count, pages,options);
        const QJsonObject project = BookProject::manifest(path);
        if (!project.isEmpty()) emit bookReady(path, project.value(QStringLiteral("pageCount")).toInt());
        if (ok) done(QStringLiteral("book.done.replace"), {count, pages});
        else fail(QStringLiteral("book.error.replace_partial"), {count, pages});
    });
}
void PdfToolsService::cancelBookOcr() { m_cancelBook.store(true); }
QString PdfToolsService::createLocalBookFolder() {
    if (busy()) return {};
    const QString base=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (base.isEmpty()) {fail(QStringLiteral("book.error.folder"));return {};}
    const QString root=QDir(base).filePath(QStringLiteral("books"));
    if (!QDir().mkpath(root) || QFileInfo(root).isSymLink()) {fail(QStringLiteral("book.error.folder"));return {};}
    const QString name=QStringLiteral("book-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (!QDir(root).mkdir(name)) {fail(QStringLiteral("book.error.folder"));return {};}
    return QDir(root).filePath(name);
}
QVariantList PdfToolsService::localBookProjects() const {
    const QString base=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString root=QDir(base).filePath(QStringLiteral("books"));
    if (base.isEmpty() || QFileInfo(root).isSymLink()) return {};
    QVariantList result;
    const QFileInfoList dirs=QDir(root).entryInfoList({QStringLiteral("book-*")},QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::Time);
    for (const QFileInfo &dir:dirs) {
        if (result.size()>=500) break;
        const QVariantMap info=bookInfo(dir.absoluteFilePath());
        if (info.isEmpty()) continue;
        const QString title=info.value(QStringLiteral("bookMetadata")).toMap().value(QStringLiteral("title")).toString();
        result.append(QVariantMap{{QStringLiteral("folder"),dir.absoluteFilePath()},
            {QStringLiteral("title"),title.isEmpty()?dir.lastModified().toLocalTime().toString(Qt::ISODate):title},
            {QStringLiteral("pages"),info.value(QStringLiteral("pageCount"),info.value(QStringLiteral("photoCount")))},
            {QStringLiteral("pending"),info.value(QStringLiteral("pendingImport")).toBool()}});
    }
    return result;
}
QVariantMap PdfToolsService::bookInfo(const QString &folder) const {
    const QString path = normalizePath(folder);
    const QJsonObject project = BookProject::manifest(path);
    return project.isEmpty() ? BookProject::pendingPhotoImport(path) : project.toVariantMap();
}
QVariantMap PdfToolsService::bookPage(const QString &folder, int page) const {
    return BookProject::page(normalizePath(folder), page);
}
QVariantMap PdfToolsService::recognizeBookRegion(const QString &folderPath, int pageIndex, const QVariantList &rect) {
    if (m_tesseract.isEmpty()) { fail(QStringLiteral("tools.error.tesseract_missing")); return {}; }
    if (rect.size() != 4) { fail(QStringLiteral("book.error.region_ocr")); return {}; }
    double v[4];
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        v[i] = rect.at(i).toDouble(&ok);
        if (!ok || !std::isfinite(v[i]) || v[i] < 0 || v[i] > 1) { fail(QStringLiteral("book.error.region_ocr")); return {}; }
    }
    if (v[2] < .01 || v[3] < .01 || v[0]+v[2] > 1.000001 || v[1]+v[3] > 1.000001) {
        fail(QStringLiteral("book.error.region_ocr")); return {};
    }
    const QString folder = normalizePath(folderPath);
    const QJsonObject project = BookProject::manifest(folder);
    const QVariantMap record = BookProject::page(folder, pageIndex);
    if (project.isEmpty() || record.isEmpty() || QFileInfo(folder).isSymLink()) { fail(QStringLiteral("book.error.folder")); return {}; }
    const QString source = BookProject::pagePath(folder, pageIndex, QStringLiteral("png"));
    QImageReader reader(source);
    const QSize size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 64000000) { fail(QStringLiteral("book.error.region_ocr")); return {}; }
    const QRect crop = QRectF(v[0]*size.width(), v[1]*size.height(), v[2]*size.width(), v[3]*size.height())
        .toAlignedRect().intersected(QRect(QPoint(0,0),size));
    if (crop.width() < 16 || crop.height() < 16 || qint64(crop.width())*crop.height() > 16000000) {
        fail(QStringLiteral("book.error.region_ocr")); return {};
    }
    QImage image = reader.read();
    if (image.isNull()) { fail(QStringLiteral("book.error.region_ocr")); return {}; }
    image = image.copy(crop);
    QTemporaryDir temporary;
    if (!temporary.isValid()) { fail(QStringLiteral("tools.error.temp")); return {}; }
    const QString input = temporary.filePath(QStringLiteral("region.png"));
    const QString output = temporary.filePath(QStringLiteral("region"));
    if (!BookProject::writePreview(input,image)) { fail(QStringLiteral("book.error.save")); return {}; }
    image = QImage();
    QString language = record.value(QStringLiteral("ocrLanguage"), project.value(QStringLiteral("languages")).toString()).toString();
    if (language == QStringLiteral("auto")) language = QStringLiteral("eng+ara");
    static const QRegularExpression validLanguage(QStringLiteral("^[A-Za-z0-9_+.-]+$"));
    if (language.size() > 100 || !validLanguage.match(language).hasMatch()) { fail(QStringLiteral("tools.error.ocr_language")); return {}; }
    if (!runProcess(m_tesseract, {input, output, QStringLiteral("-l"), language,
            QStringLiteral("--dpi"), QString::number(qBound(100, project.value(QStringLiteral("dpi")).toInt(), 300)),
            QStringLiteral("--psm"), QStringLiteral("6")}, 120000, nullptr, nullptr, nullptr, busy())) {
        if (busy() && m_cancelBook.load()) done(QStringLiteral("book.done.paused"));
        else fail(QStringLiteral("book.error.region_ocr"));
        return {};
    }
    QFile text(output + QStringLiteral(".txt"));
    if (!text.open(QIODevice::ReadOnly) || text.size() > 8*1024*1024) { fail(QStringLiteral("book.error.region_ocr")); return {}; }
    return {{QStringLiteral("text"), QString::fromUtf8(text.readAll()).remove(QChar(0x0c)).trimmed()}};
}
bool PdfToolsService::startBookRegionOcr(const QString &folder, int pageIndex, const QVariantList &rect) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookOcr"), [this, folder, pageIndex, rect] {
        const QString path = normalizePath(folder);
        const QVariantMap result = recognizeBookRegion(path,pageIndex,rect);
        if (!result.isEmpty() && !m_cancelBook.load()) emit bookRegionReady(path,pageIndex,result.value(QStringLiteral("text")).toString());
    });
}
bool PdfToolsService::startBookSearch(const QString &folder, const QString &needle, bool caseSensitive,bool wholeWord) {
    return beginAsync(QStringLiteral("bookSearch"), [this, folder, needle, caseSensitive,wholeWord] {
        const QVariantMap result = BookProject::searchBook(normalizePath(folder), needle, caseSensitive,wholeWord);
        if (result.isEmpty()) { fail(QStringLiteral("book.error.search")); return; }
        emit bookSearchReady(result);
    });
}
bool PdfToolsService::startBookBackup(const QString &folder,const QString &destinationParent) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookBackup"),[this,folder,destinationParent] {
        const QVariantMap result=BookProject::backupProject(normalizePath(folder),normalizePath(destinationParent),
            [this]{return m_cancelBook.load();},[this](int n,int total){emit bookBackupProgress(n,total);});
        if (result.isEmpty()) {
            if (m_cancelBook.load()) done(QStringLiteral("book.backup_cancelled"));
            else fail(QStringLiteral("book.error.backup"));
            return;
        }
        emit bookBackupReady(result);
    });
}
bool PdfToolsService::startVerifyBookBackup(const QString &folder) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("bookBackup"),[this,folder] {
        const QVariantMap result=BookProject::verifyBackup(normalizePath(folder),
            [this]{return m_cancelBook.load();},[this](int n,int total){emit bookBackupProgress(n,total);});
        if (result.isEmpty()) {
            if (m_cancelBook.load()) done(QStringLiteral("book.backup_cancelled"));
            else fail(QStringLiteral("book.error.backup_verify"));
            return;
        }
        emit bookBackupReady(result);
    });
}
bool PdfToolsService::startBookAudit(const QString &folder) {
    return beginAsync(QStringLiteral("bookAudit"), [this, folder] {
        const QVariantMap result = BookProject::auditProject(normalizePath(folder));
        if (result.isEmpty()) { fail(QStringLiteral("book.error.folder")); return; }
        emit bookAuditReady(result);
    });
}
bool PdfToolsService::startBookReviewQueue(const QString &folder) {
    return beginAsync(QStringLiteral("bookReview"), [this, folder] {
        const QString path = normalizePath(folder);
        if (BookProject::manifest(path).isEmpty()) { fail(QStringLiteral("book.error.folder")); return; }
        emit bookReviewReady(BookProject::reviewQueue(path));
    });
}
bool PdfToolsService::startBookMarginCandidates(const QString &folder,int first,int last) {
    return beginAsync(QStringLiteral("bookMargins"),[this,folder,first,last] {
        const QVariantMap result=BookProject::marginCandidates(normalizePath(folder),first,last);
        if (result.isEmpty()) fail(QStringLiteral("book.error.folder"));
        emit bookMarginCandidatesReady(result);
    });
}
bool PdfToolsService::startBookPageOverview(const QString &folder,int first,int last,const QString &filter,bool priorityFirst) {
    return beginAsync(QStringLiteral("bookOverview"),[this,folder,first,last,filter,priorityFirst] {
        const QVariantMap result=BookProject::pageOverview(normalizePath(folder),first,last,filter,priorityFirst);
        if (result.isEmpty()) fail(QStringLiteral("book.error.folder"));
        emit bookPageOverviewReady(result);
    });
}
QVariantMap PdfToolsService::bookPageMemo(const QString &folder,int page) const {
    return BookProject::pageMemo(normalizePath(folder),page);
}
bool PdfToolsService::saveBookPageMemo(const QString &folder,int page,const QVariantMap &memo) {
    if (busy() || !BookProject::savePageMemo(normalizePath(folder),page,memo)) {
        fail(QStringLiteral("book.error.save")); return false;
    }
    return true;
}
bool PdfToolsService::addBookFigure(const QString &folder, int page, const QVariantList &rect) {
    if (busy() || !BookProject::addFigure(normalizePath(folder), page, rect)) {
        fail(QStringLiteral("book.error.figure")); return false;
    }
    return true;
}
QVariantList PdfToolsService::bookSuggestedFigures(const QString &folder, int page) {
    if (busy()) return {};
    const QString path=normalizePath(folder);
    const QVariantMap record=BookProject::page(path,page);
    // Do not apply processed-image coordinates to the original preview.
    if (record.isEmpty() || !record.value(QStringLiteral("processedFile")).toString().isEmpty() ||
        record.contains(QStringLiteral("cleanPreview"))) return {};
    QImageReader reader(BookProject::pagePath(path,page,QStringLiteral("png")));
    const QSize size=reader.size();
    if (!size.isValid() || qint64(size.width())*size.height()>64000000 ||
        size.width()!=record.value(QStringLiteral("ocrWidth")).toInt() ||
        size.height()!=record.value(QStringLiteral("ocrHeight")).toInt()) return {};
    // Scale both the image and the recognized word boxes before decoding.
    const QSize small=size.scaled(480,480,Qt::KeepAspectRatio);
    reader.setScaledSize(small);
    const QImage image=reader.read();
    if (image.isNull() || image.size()!=small) return {};
    QJsonArray words;
    for (const QVariant &value:record.value(QStringLiteral("words")).toList()) {
        QJsonObject word=QJsonObject::fromVariantMap(value.toMap());
        for (const QString &key:{QStringLiteral("x"),QStringLiteral("width")})
            word.insert(key,word.value(key).toDouble()*small.width()/size.width());
        for (const QString &key:{QStringLiteral("y"),QStringLiteral("height")})
            word.insert(key,word.value(key).toDouble()*small.height()/size.height());
        words.append(word);
    }
    return BookProject::suggestFigures(image,words,QJsonArray::fromVariantList(record.value(QStringLiteral("figures")).toList()));
}
bool PdfToolsService::saveBookFigures(const QString &folder, int page, const QVariantList &figures) {
    if (busy() || !BookProject::saveFigures(normalizePath(folder), page, figures)) {
        fail(QStringLiteral("book.error.figure")); return false;
    }
    return true;
}
bool PdfToolsService::removeLastBookFigure(const QString &folder, int page) {
    if (busy() || !BookProject::removeLastFigure(normalizePath(folder), page)) {
        fail(QStringLiteral("book.error.figure")); return false;
    }
    return true;
}
bool PdfToolsService::markBookReviewed(const QString &folder, int page, bool reviewed) {
    if (busy() || !BookProject::markReviewed(normalizePath(folder), page, reviewed)) {
        fail(QStringLiteral("book.error.save")); return false;
    }
    return true;
}
bool PdfToolsService::saveBookPage(const QString &folder, int page, const QString &text) {
    if (busy() || !BookProject::edit(normalizePath(folder), page, text)) {
        fail(QStringLiteral("book.error.save")); return false;
    }
    return true;
}
QVariantList PdfToolsService::remapBookInline(const QString &before,const QString &after,const QVariantList &runs) const {
    if (busy() || runs.size()>256) return {};
    return BookLayout::remapInline(before,after,QJsonArray::fromVariantList(runs)).toVariantList();
}
QVariantList PdfToolsService::proposeBookColumns(const QVariantList &regions, bool rightFirst) const {
    if (busy() || regions.size()>1000) return {};
    return BookLayout::proposeColumns(QJsonArray::fromVariantList(regions),rightFirst).toVariantList();
}
bool PdfToolsService::saveBookLayout(const QString &folder, int page, const QVariantList &regions) {
    if (busy() || !BookProject::editLayout(normalizePath(folder), page, regions)) {
        fail(QStringLiteral("book.error.save")); return false;
    }
    return true;
}
QVariantList PdfToolsService::bookExportOrder(const QString &folder) const {
    return BookProject::exportPageOrder(BookProject::manifest(normalizePath(folder))).toVariantList();
}
bool PdfToolsService::saveBookMetadata(const QString &folder, const QVariantMap &metadata) {
    if (busy() || !BookProject::saveBookMetadata(normalizePath(folder),metadata)) {
        fail(QStringLiteral("book.error.metadata")); return false;
    }
    return true;
}
bool PdfToolsService::saveBookExportOrder(const QString &folder, const QVariantList &order) {
    if (busy() || !BookProject::saveExportPageOrder(normalizePath(folder), order)) {
        fail(QStringLiteral("book.error.export_order")); return false;
    }
    return true;
}
bool PdfToolsService::exportBook(const QString &folder, const QString &outputPath, const QString &format, const QVariantMap &options) {
    if (outputPath.trimmed().isEmpty() || (format != QStringLiteral("pdf") &&
        format != QStringLiteral("docx") && format != QStringLiteral("txt") &&
        format != QStringLiteral("structured-docx") && format != QStringLiteral("structured-pdf") &&
        format != QStringLiteral("html") && format != QStringLiteral("epub") &&
        format != QStringLiteral("odt") && format != QStringLiteral("zip"))) {
        fail(QStringLiteral("tools.error.path")); return false;
    }
    const QString suffix = QStringLiteral(".") + (format.startsWith(QStringLiteral("structured-")) ? format.mid(11) : format);
    if (contentUri(outputPath)) {
        // Validate the complete export before opening the externally selected
        // destination. SAF providers do not guarantee atomic replacement.
        QTemporaryDir stage;
        const QString local=stage.filePath(QStringLiteral("document")+suffix);
        if (!stage.isValid() || !BookProject::exportDocument(normalizePath(folder),local,format,options)) {
            fail(QStringLiteral("book.error.export"));return false;
        }
        QFile source(local);
        const qint64 size=QFileInfo(local).size();
        if (size<=0 || size>8LL*1024*1024*1024 || !source.open(QIODevice::ReadOnly)) {
            fail(QStringLiteral("book.error.export"));return false;
        }
        QFile external(outputPath);
        if (!external.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
            !BookArchive::copyExact(source,external,size) || !external.flush()) {
            fail(QStringLiteral("book.error.external_export"));return false;
        }
        external.close();
        if (!source.seek(0) || !external.open(QIODevice::ReadOnly) ||
            !BookArchive::sameStream(source,external,size)) {
            fail(QStringLiteral("book.error.external_export"));return false;
        }
        done(QStringLiteral("book.done.export"));return true;
    }
    QString output = normalizePath(outputPath);
    if (output.isEmpty()) { fail(QStringLiteral("tools.error.path")); return false; }
    if (!output.endsWith(suffix, Qt::CaseInsensitive)) output += suffix;
    if (!ensureParent(output) || !BookProject::exportDocument(normalizePath(folder), output, format, options)) {
        fail(QStringLiteral("book.error.export")); return false;
    }
    done(QStringLiteral("book.done.export"));
    return true;
}
bool PdfToolsService::startBookExportReadiness(const QString &folder,int first,int last) {
    return beginAsync(QStringLiteral("bookExportReadiness"),[this,folder,first,last] {
        const QVariantMap report=BookProject::exportReadiness(normalizePath(folder),first,last);
        if (report.isEmpty()) fail(QStringLiteral("book.error.export"));
        emit bookExportReadinessReady(report);
    });
}
bool PdfToolsService::startBookExport(const QString &folder, const QString &output, const QString &format, const QVariantMap &options) {
    return beginAsync(QStringLiteral("bookExport"), [this, folder, output, format, options] {
        exportBook(folder, output, format, options);
    });
}

bool PdfToolsService::officeToPdf(const QString &inputPath, const QString &outputDirectory) {
    if (m_soffice.isEmpty()) { fail(QStringLiteral("tools.error.libreoffice_missing")); return false; }
    const QString input = normalizePath(inputPath);
    const QString dirPath = normalizePath(outputDirectory);
    QDir dir(dirPath);
    if (input.isEmpty() || dirPath.isEmpty() || (!dir.exists() && !dir.mkpath(QStringLiteral(".")))) {
        fail(QStringLiteral("tools.error.path")); return false;
    }
    const bool ok = runProcess(m_soffice, {QStringLiteral("--headless"), QStringLiteral("--convert-to"), QStringLiteral("pdf"),
                                           QStringLiteral("--outdir"), dirPath, input}, 240000);
    if (ok) done(QStringLiteral("tools.done.office")); else fail(QStringLiteral("tools.error.process"));
    return ok;
}

QStringList PdfToolsService::ocrLanguages() {
    QStringList languages;
    if (m_tesseract.isEmpty())
        return languages;
    QByteArray out;
    if (!runProcess(m_tesseract, {QStringLiteral("--list-langs")}, 15000, &out, nullptr))
        return languages;
    const QStringList lines = QString::fromUtf8(out).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.startsWith(QStringLiteral("List of available languages")) && !trimmed.isEmpty())
            languages << trimmed;
    }
    return languages;
}


bool PdfToolsService::beginAsync(const QString &operation, std::function<void()> task) {
    bool expected = false;
    if (!m_busy.compare_exchange_strong(expected, true))
        return false;
    m_currentOperation = operation;
    emit busyChanged();
    QPointer<PdfToolsService> guard(this);
    [[maybe_unused]] auto backgroundFuture = QtConcurrent::run([guard, task = std::move(task)]() mutable {
        if (!guard)
            return;
        task();
        if (guard)
            QMetaObject::invokeMethod(guard.data(), [guard] { if (guard) guard->finishAsync(); }, Qt::QueuedConnection);
    });
    return true;
}

void PdfToolsService::finishAsync() {
    m_currentOperation.clear();
    m_busy.store(false);
    emit busyChanged();
}

bool PdfToolsService::startOptimizePdf(const QString &input, const QString &output) {
    return beginAsync(QStringLiteral("optimize"), [this, input, output] { optimizePdf(input, output); });
}
bool PdfToolsService::startLinearizePdf(const QString &input, const QString &output) {
    return beginAsync(QStringLiteral("linearize"), [this, input, output] { linearizePdf(input, output); });
}
bool PdfToolsService::startRepairPdf(const QString &input, const QString &output) {
    return beginAsync(QStringLiteral("repair"), [this, input, output] { repairPdf(input, output); });
}
bool PdfToolsService::startDecryptPdf(const QString &input, const QString &output, const QString &password) {
    return beginAsync(QStringLiteral("decrypt"), [this, input, output, password] { decryptPdf(input, output, password); });
}
QVariantList PdfToolsService::previewPdfPagePlan(const QString &selection,int pageCount) const {
    QVariantList result;
    for (int page:PdfPagePlan::parse(selection,pageCount)) result.append(page);
    return result;
}
bool PdfToolsService::startSelectPdfPages(const QString &input,const QString &output,const QString &selection) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("pageSelection"),[this,input,output,selection] {
        selectPdfPages(input,output,selection);
    });
}
bool PdfToolsService::startSplitPdf(const QString &input, const QString &outputDirectory, int pagesPerFile) {
    return beginAsync(QStringLiteral("split"), [this, input, outputDirectory, pagesPerFile] { splitPdf(input, outputDirectory, pagesPerFile); });
}
bool PdfToolsService::startExportImages(const QString &input, const QString &outputDirectory, int dpi, const QString &password) {
    return beginAsync(QStringLiteral("exportImages"), [this, input, outputDirectory, dpi, password] { exportImages(input, outputDirectory, dpi, password); });
}
bool PdfToolsService::startImageToPdf(const QString &image, const QString &output) {
    return beginAsync(QStringLiteral("imageToPdf"), [this, image, output] { imageToPdf(image, output); });
}
bool PdfToolsService::startImagesToPdf(const QStringList &images, const QString &output) {
    return beginAsync(QStringLiteral("imageToPdf"), [this, images, output] { imagesToPdf(images, output); });
}
bool PdfToolsService::startSafeFlattenPdf(const QString &input, const QString &output, int dpi, const QString &password) {
    return beginAsync(QStringLiteral("safeFlatten"), [this, input, output, dpi, password] { safeFlattenPdf(input, output, dpi, password); });
}
bool PdfToolsService::startComparePdf(const QString &first, const QString &second, int maxPages) {
    return beginAsync(QStringLiteral("compare"), [this, first, second, maxPages] {
        const QVariantList result = comparePdf(first, second, maxPages);
        QPointer<PdfToolsService> guard(this);
        QMetaObject::invokeMethod(this, [guard, result] { if (guard) emit guard->compareReady(result); }, Qt::QueuedConnection);
    });
}
bool PdfToolsService::startOcrToSearchablePdf(const QString &input,const QString &output,const QString &languages,int dpi,const QString &password,bool preserveExistingText) {
    if (busy()) return false;
    m_cancelBook.store(false);
    return beginAsync(QStringLiteral("ocr"), [this,input,output,languages,dpi,password,preserveExistingText] {
        ocrToSearchablePdf(input,output,languages,dpi,password,preserveExistingText);
    });
}
bool PdfToolsService::startOfficeToPdf(const QString &input, const QString &outputDirectory) {
    return beginAsync(QStringLiteral("office"), [this, input, outputDirectory] { officeToPdf(input, outputDirectory); });
}
bool PdfToolsService::startCheckPdf(const QString &input) {
    return beginAsync(QStringLiteral("check"), [this, input] {
        const QString report = checkPdf(input);
        QPointer<PdfToolsService> guard(this);
        QMetaObject::invokeMethod(this, [guard, report] { if (guard) emit guard->reportReady(report); }, Qt::QueuedConnection);
    });
}


bool PdfToolsService::batchOptimize(const QStringList &inputs,const QString &outputDirectory) {
    if (m_qpdf.isEmpty()) {fail(QStringLiteral("tools.error.qpdf_missing"));return false;}
    const QString dirPath=outputDirectory.trimmed().isEmpty()?QString():normalizePath(outputDirectory);
    QDir dir(dirPath);
    if (inputs.isEmpty() || inputs.size()>1000 || dirPath.isEmpty() ||
        QFileInfo(dirPath).isSymLink() || (!dir.exists() && !dir.mkpath(QStringLiteral(".")))) {
        fail(QStringLiteral("tools.error.path"));return false;
    }
    QList<QPair<QString,QString>> jobs;
    QSet<QString> sources,targets;
    for (const QString &entry:inputs) {
        const QString input=entry.trimmed().isEmpty()?QString():normalizePath(entry);
        const QFileInfo info(input);
        const QString output=dir.filePath(info.completeBaseName()+QStringLiteral("-optimized.pdf"));
        const QString sourceKey=info.canonicalFilePath().toCaseFolded();
        const QString outputKey=QFileInfo(output).absoluteFilePath().toCaseFolded();
        if (!info.isFile() || info.isSymLink() || sourceKey.isEmpty() ||
            sources.contains(sourceKey) || targets.contains(outputKey) ||
            QFileInfo(output).exists() || QFileInfo(output).isSymLink() ||
            !safeLocalPdfTarget(input,output)) {
            fail(QStringLiteral("tools.error.path"));return false;
        }
        sources.insert(sourceKey);targets.insert(outputKey);jobs.append({input,output});
    }
    int completed=0;
    for (const auto &job:jobs) {
        if (QFileInfo(job.second).exists() || QFileInfo(job.second).isSymLink() ||
            !rewritePdfVerified(job.first,job.second,{QStringLiteral("--object-streams=generate"),
                QStringLiteral("--compress-streams=y"),QStringLiteral("--recompress-flate"),QStringLiteral("--linearize")})) {
            fail(QStringLiteral("tools.error.batch_partial"),{completed,int(jobs.size())});return false;
        }
        ++completed;
    }
    done(QStringLiteral("tools.done.batch_optimize"),{completed});return true;
}

bool PdfToolsService::startBatchOptimize(const QStringList &inputs, const QString &outputDirectory) {
    return beginAsync(QStringLiteral("batchOptimize"), [this, inputs, outputDirectory] { batchOptimize(inputs, outputDirectory); });
}
