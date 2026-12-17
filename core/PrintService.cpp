#include "PrintService.h"
#include "PdfDocument.h"
#include "PageModel.h"
#include "MemoryPolicy.h"
#include <QJsonObject>
#include <QJsonValue>
#include <algorithm>

#ifndef Q_OS_ANDROID
#include <QPainter>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPageLayout>
#endif

PrintService::PrintService(QObject *parent) : QObject(parent) {}

bool PrintService::available() const {
#ifdef Q_OS_ANDROID
    return false;
#else
    return true;
#endif
}

QList<QList<int>> PrintService::pagePlan(int pageCount,const QVariantMap &settings) {
    const QJsonObject opts=QJsonObject::fromVariantMap(settings);
    for (const QString &key:{QStringLiteral("from"),QStringLiteral("to"),QStringLiteral("signature")}) {
        if (!opts.contains(key)) continue;
        const QJsonValue v=opts.value(key);
        if (!v.isDouble() || v.toDouble()!=v.toInt()) return {};
    }
    for (const QString &key:{QStringLiteral("booklet"),QStringLiteral("rightBinding"),QStringLiteral("reverse")})
        if (opts.contains(key) && !opts.value(key).isBool()) return {};
    const int first=opts.value(QStringLiteral("from")).toInt(1);
    const int last=opts.value(QStringLiteral("to")).toInt(pageCount);
    const int signature=opts.value(QStringLiteral("signature")).toInt(0);
    const bool booklet=opts.value(QStringLiteral("booklet")).toBool();
    const bool rtl=opts.value(QStringLiteral("rightBinding")).toBool();
    const bool reverse=opts.value(QStringLiteral("reverse")).toBool();
    const QString subset=opts.value(QStringLiteral("subset")).toString(QStringLiteral("all"));
    const QString side=opts.value(QStringLiteral("side")).toString(QStringLiteral("all"));
    if (pageCount<1 || pageCount>100000 || first<1 || last<first || last>pageCount ||
        (subset!=QStringLiteral("all") && subset!=QStringLiteral("odd") && subset!=QStringLiteral("even")) ||
        (side!=QStringLiteral("all") && side!=QStringLiteral("front") && side!=QStringLiteral("back")) ||
        (signature!=0 && signature!=4 && signature!=8 && signature!=16 && signature!=32) ||
        (booklet && (subset!=QStringLiteral("all") || reverse)) ||
        (!booklet && side!=QStringLiteral("all"))) return {};
    QList<QList<int>> plan;
    if (!booklet) {
        for (int page=first;page<=last;++page) {
            if ((subset==QStringLiteral("odd") && page%2==0) ||
                (subset==QStringLiteral("even") && page%2==1)) continue;
            plan.append(QList<int>{page-1});
        }
        if (reverse) std::reverse(plan.begin(),plan.end());
        return plan;
    }
    const int limit=signature?signature:last-first+1;
    for (int base=first-1;base<last;base+=limit) {
        const int count=qMin(limit,last-base),padded=(count+3)/4*4;
        const auto slot=[&](int n){return n<count?base+n:-1;};
        for (int sheet=0;sheet<padded/4;++sheet) {
            QList<int> front{slot(padded-1-2*sheet),slot(2*sheet)};
            QList<int> back{slot(2*sheet+1),slot(padded-2-2*sheet)};
            if (rtl) {std::swap(front[0],front[1]);std::swap(back[0],back[1]);}
            if (side!=QStringLiteral("back")) plan.append(front);
            if (side!=QStringLiteral("front")) plan.append(back);
        }
    }
    return plan;
}
QVariantMap PrintService::printPlanInfo(int pageCount,const QVariantMap &settings) const {
    const auto plan=pagePlan(pageCount,settings);
    if (plan.isEmpty()) return {};
    int blanks=0;
    for (const auto &side:plan) for (int page:side) if (page<0) ++blanks;
    return {{QStringLiteral("sides"),plan.size()},{QStringLiteral("blankSlots"),blanks}};
}
QVariantList PrintService::duplexModes(const QString &printerName) const {
    QVariantList modes{QStringLiteral("none")};
#ifndef Q_OS_ANDROID
    const QPrinterInfo info=QPrinterInfo::printerInfo(printerName);
    if (!info.isNull()) {
        const auto supported=info.supportedDuplexModes();
        if (supported.contains(QPrinter::DuplexLongSide)) modes.append(QStringLiteral("long"));
        if (supported.contains(QPrinter::DuplexShortSide)) modes.append(QStringLiteral("short"));
    }
#else
    Q_UNUSED(printerName)
#endif
    return modes;
}

QVariantList PrintService::printers() const {
    QVariantList result;
#ifndef Q_OS_ANDROID
    const QString defaultName = QPrinterInfo::defaultPrinterName();
    for (const QString &name : QPrinterInfo::availablePrinterNames()) {
        const QVariantMap entry{{QStringLiteral("name"), name}};
        if (name == defaultName)
            result.prepend(entry);
        else
            result.append(entry);
    }
#endif
    return result;
}

QVariantList PrintService::paperSizes(const QString &printerName) const {
    QVariantList result;
#ifndef Q_OS_ANDROID
    const QPrinterInfo info = QPrinterInfo::printerInfo(printerName);
    const QPageSize defaultSize = info.defaultPageSize();
    for (const QPageSize &size : info.supportedPageSizes()) {
        const QVariantMap entry{{QStringLiteral("name"), size.name()},
                                {QStringLiteral("key"), size.key()}};
        if (size.key() == defaultSize.key())
            result.prepend(entry);
        else
            result.append(entry);
    }
#else
    Q_UNUSED(printerName)
#endif
    return result;
}

bool PrintService::printDocument(QObject *documentObject, const QVariantMap &settings) {
    return runJob(documentObject, settings, false);
}

bool PrintService::printPreview(QObject *documentObject, const QVariantMap &settings) {
    return runJob(documentObject, settings, true);
}

bool PrintService::runJob(QObject *documentObject, const QVariantMap &settings, bool preview) {
#ifdef Q_OS_ANDROID
    Q_UNUSED(documentObject)
    Q_UNUSED(settings)
    Q_UNUSED(preview)
    emit operationFailed(QStringLiteral("print.error.unavailable"), {});
    return false;
#else
    auto *document = qobject_cast<PdfDocument *>(documentObject);
    if (!document || document->pageCount() <= 0) {
        emit operationFailed(QStringLiteral("print.error.no_document"), {});
        return false;
    }

    const QString name = settings.value(QStringLiteral("printer")).toString();
    const QPrinterInfo info = QPrinterInfo::printerInfo(name);
    if ((!preview || !name.isEmpty()) && info.isNull()) {
        emit operationFailed(QStringLiteral("print.error.no_printer"), {});
        return false;
    }

    QPrinter printer(info, QPrinter::HighResolution);
    printer.setDocName(document->title());
    printer.setFullPage(false);
    const QString paperKey = settings.value(QStringLiteral("paper")).toString();
    for (const QPageSize &size : info.supportedPageSizes()) {
        if (size.key() == paperKey) {
            printer.setPageSize(size);
            break;
        }
    }
    const auto plan=pagePlan(document->pageCount(),settings);
    const bool booklet=settings.value(QStringLiteral("booklet")).toBool();
    const bool fit=booklet || settings.value(QStringLiteral("fit")).toBool();
    const bool monochrome=settings.value(QStringLiteral("monochrome")).toBool();
    const QString duplex=settings.value(QStringLiteral("duplex"),QStringLiteral("none")).toString();
    const QString side=settings.value(QStringLiteral("side"),QStringLiteral("all")).toString();
    bool copiesOk=false,scaleOk=false,gutterOk=false;
    const int copies=settings.value(QStringLiteral("copies"),1).toInt(&copiesOk);
    const int scale=settings.value(QStringLiteral("scale"),100).toInt(&scaleOk);
    const int gutter=settings.value(QStringLiteral("gutterMm"),0).toInt(&gutterOk);
    if (plan.isEmpty() || !copiesOk || copies<1 || copies>99 || !scaleOk || scale<10 || scale>400 ||
        !gutterOk || gutter<0 || gutter>20 ||
        !duplexModes(name).contains(duplex) || (booklet && side!=QStringLiteral("all") && duplex!=QStringLiteral("none")) ||
        (booklet && side==QStringLiteral("all") && duplex==QStringLiteral("long"))) {
        emit operationFailed(QStringLiteral("print.error.invalid_plan"),{}); return false;
    }
    printer.setPageOrientation(booklet || settings.value(QStringLiteral("landscape")).toBool()
                               ? QPageLayout::Landscape : QPageLayout::Portrait);
    printer.setDuplex(duplex==QStringLiteral("short")?QPrinter::DuplexShortSide:
                      duplex==QStringLiteral("long")?QPrinter::DuplexLongSide:QPrinter::DuplexNone);
    if (monochrome) printer.setColorMode(QPrinter::GrayScale);
    const bool driverCopies = printer.supportsMultipleCopies();
    if (driverCopies) {
        printer.setCopyCount(copies);
        printer.setCollateCopies(true);
    }

    if (preview) {
        QPrintPreviewDialog dialog(&printer);
        dialog.setWindowTitle(QStringLiteral("MaenPDF"));
        connect(&dialog, &QPrintPreviewDialog::paintRequested, this,
                [this, document,plan,scale,fit,monochrome,gutter](QPrinter *requestedPrinter) {
                    if (!paintDocument(document,requestedPrinter,plan,1,scale,fit,monochrome,gutter))
                        emit operationFailed(QStringLiteral("print.error.failed"),{});
                });
        dialog.exec();
        return true;
    }

    const bool ok = paintDocument(document,&printer,plan,driverCopies?1:copies,scale,fit,monochrome,gutter);
    if (ok)
        emit operationFinished(QStringLiteral("print.done"), {});
    else
        emit operationFailed(QStringLiteral("print.error.failed"), {});
    return ok;
#endif
}

#ifndef Q_OS_ANDROID
bool PrintService::paintDocument(PdfDocument *document,QPrinter *printer,const QList<QList<int>> &plan,
                                 int copies,int scalePercent,bool fit,bool monochrome,int gutterMm) const {
    QPainter painter;
    if (!painter.begin(printer))
        return false;

    // PDF dimensions are in points (72 per inch). The printer painter
    // already starts at the printable origin when fullPage is false.
    const int dpi = printer->resolution();
    const QSize printable = printer->pageLayout().paintRectPixels(dpi).size();
    const PageModel *model = document->pageModel();
    const qreal pixelsPerPoint = dpi / 72.0 * (qBound(10, scalePercent, 400) / 100.0);
    const int maxDimension = MemoryPolicy::maxRenderDimension();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setClipRect(QRectF(QPointF(), QSizeF(printable)));

    bool ok = true;
    if (plan.isEmpty() || printable.width()<=0 || printable.height()<=0) {painter.end();return false;}
    const bool twoUp=plan.first().size()==2;
    const double gutter=twoUp?gutterMm*dpi/25.4:0.0;
    const double slotWidth=(printable.width()-gutter)/(twoUp?2.0:1.0);
    if (slotWidth<=0) {painter.end();return false;}
    const bool padCopies=printer->duplex()!=QPrinter::DuplexNone && plan.size()%2;
    bool started=false;
    for (int copy=0;copy<copies && ok;++copy) {
        if (copy>0 && padCopies) {
            // Do not start the next collated copy on the previous copy's back.
            if (!printer->newPage()) {ok=false;break;}
        }
        for (const auto &side:plan) {
            if (started && !printer->newPage()) {ok=false;break;}
            started=true;
            for (int slot=0;slot<side.size();++slot) {
                const int pageIndex=side.at(slot);
                if (pageIndex<0) continue;
                const QSizeF points(model->pageWidth(pageIndex),model->pageHeight(pageIndex));
                if (!points.isValid() || points.width()<=0 || points.height()<=0) {ok=false;break;}
                QSizeF target=points*pixelsPerPoint;
                if (fit) target=points*qMin(slotWidth/points.width(),printable.height()/points.height());
                QSizeF raster=target;
                if (raster.width()>maxDimension || raster.height()>maxDimension)
                    raster.scale(maxDimension,maxDimension,Qt::KeepAspectRatio);
                QImage page=model->renderPage(pageIndex,QSize(qMax(1,qRound(raster.width())),qMax(1,qRound(raster.height()))));
                if (page.isNull()) {ok=false;break;}
                if (monochrome) page=page.convertToFormat(QImage::Format_Grayscale8);
                if (page.isNull()) {ok=false;break;}
                const double left=slot*(slotWidth+gutter);
                const QRectF destination(left+(slotWidth-target.width())/2,
                    (printable.height()-target.height())/2,target.width(),target.height());
                painter.save();
                painter.setClipRect(QRectF(left,0,slotWidth,printable.height()),Qt::IntersectClip);
                painter.drawImage(destination,page);
                painter.restore();
            }
            if (!ok) break;
        }
    }
    return painter.end() && ok;
}
#endif
