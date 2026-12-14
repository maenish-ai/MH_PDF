#pragma once
#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <QImage>

namespace BookProject {
QJsonObject readObject(const QString &path);
bool writeObject(const QString &path, const QJsonObject &object);
QString pagePath(const QString &folder, int page, const QString &extension);
QJsonObject manifest(const QString &folder);
QString sourceDigest(const QString &path);
QImage cleanScan(const QImage &source);
bool writePreview(const QString &path, const QImage &image);
QVariantMap page(const QString &folder, int index);
bool edit(const QString &folder, int index, const QString &text);
bool editLayout(const QString &folder, int index, const QVariantList &regions);
bool exportDocument(const QString &folder, const QString &output, const QString &format);
}
