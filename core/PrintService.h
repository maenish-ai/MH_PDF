#pragma once

#include <QObject>
#include <QList>
#include <QVariantList>
#include <QVariantMap>

class PdfDocument;

class PrintService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    explicit PrintService(QObject *parent = nullptr);

    bool available() const;

    // Pure, zero-based logical pages per printed side; -1 is a blank slot.
    static QList<QList<int>> pagePlan(int pageCount,const QVariantMap &settings);
    Q_INVOKABLE QVariantMap printPlanInfo(int pageCount,const QVariantMap &settings) const;
    Q_INVOKABLE QVariantList duplexModes(const QString &printerName) const;

    Q_INVOKABLE QVariantList printers() const;
    Q_INVOKABLE QVariantList paperSizes(const QString &printerName) const;
    Q_INVOKABLE bool printDocument(QObject *documentObject, const QVariantMap &settings);
    Q_INVOKABLE bool printPreview(QObject *documentObject, const QVariantMap &settings);

signals:
    void operationFinished(QString key, QVariantList args);
    void operationFailed(QString key, QVariantList args);

private:
    bool runJob(QObject *documentObject, const QVariantMap &settings, bool preview);
#ifndef Q_OS_ANDROID
    bool paintDocument(PdfDocument *document, class QPrinter *printer,const QList<QList<int>> &plan,
                       int copies,int scalePercent,bool fit,bool monochrome,int gutterMm) const;
#endif
};
