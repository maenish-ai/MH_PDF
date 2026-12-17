#include "PdfPagePlan.h"
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace PdfPagePlan {
QList<int> parse(const QString &spec,int pageCount) {
    if (pageCount<1 || pageCount>100000 || spec.isEmpty() || spec.size()>16000) return {};
    QString normalized;
    normalized.reserve(spec.size());
    for (const QChar ch:spec) {
        if (ch.isDigit() && ch.digitValue()>=0 && ch.digitValue()<=9)
            normalized+=QChar(ushort('0'+ch.digitValue()));
        else if (ch==QChar(0x060c)) normalized+=QLatin1Char(',');
        else normalized+=ch;
    }
    static const QRegularExpression pattern(QStringLiteral("^([0-9]{1,6})(?:[ \\t]*-[ \\t]*([0-9]{1,6}))?$"));
    const QStringList terms=normalized.split(QLatin1Char(','));
    if (terms.size()>2000) return {};
    QList<int> result;
    QSet<int> seen;
    for (const QString &term:terms) {
        const auto match=pattern.match(term.trimmed());
        if (!match.hasMatch()) return {};
        const int first=match.captured(1).toInt();
        const int last=match.captured(2).isEmpty()?first:match.captured(2).toInt();
        if (first<1 || first>pageCount || last<1 || last>pageCount) return {};
        const int step=first<=last?1:-1;
        for (int page=first;;page+=step) {
            if (seen.contains(page) || result.size()>=2000) return {};
            seen.insert(page);
            result.append(page);
            if (page==last) break;
        }
    }
    return result;
}
QString providerRange(const QList<int> &pages) {
    QStringList parts;
    if (pages.isEmpty() || pages.size()>2000) return {};
    QSet<int> seen;
    for (int page:pages) {
        if (page<1 || page>100000 || seen.contains(page)) return {};
        seen.insert(page);
        parts.append(QString::number(page));
    }
    return parts.join(QLatin1Char(','));
}
}
