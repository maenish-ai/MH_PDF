#include "BookLayout.h"
#include <QJsonObject>
#include <QRect>
#include <QVector>
#include <QStringList>
#include <QRegularExpression>
#include <QSet>
#include <QtMath>
#include <algorithm>

namespace {
struct Word {
    QString text;
    QRect bounds;
    int block = 0, paragraph = 0, line = 0, order = 0;
};
QRect boundsOf(const QList<Word> &words) {
    QRect result;
    for (const Word &word : words) result = result.united(word.bounds);
    return result;
}
QString wordText(const QList<Word> &words, bool wrapLines = true) {
    QString text;
    int previousLine = -1, previousBlock = -1, previousParagraph = -1;
    for (const Word &word : words) {
        if (!text.isEmpty()) {
            const bool newLine = previousLine != word.line || previousBlock != word.block ||
                                 previousParagraph != word.paragraph;
            text += newLine && wrapLines ? QLatin1Char('\n') : QLatin1Char(' ');
        }
        text += word.text;
        previousLine = word.line;
        previousBlock = word.block;
        previousParagraph = word.paragraph;
    }
    return text;
}
QJsonObject region(const QString &kind, const QString &text, const QRect &box) {
    return {{QStringLiteral("type"), kind}, {QStringLiteral("text"), text},
            {QStringLiteral("x"), box.x()}, {QStringLiteral("y"), box.y()},
            {QStringLiteral("width"), box.width()}, {QStringLiteral("height"), box.height()}};
}
struct Line { int axis = 0, start = 0, end = 0; };
QList<Line> horizontalLines(const QImage &gray) {
    QList<Line> lines;
    const int minimum = qMax(50, gray.width() / 8);
    // Retain disjoint long runs on the same scan row instead of only the
    // longest run. Merge thickness per matching endpoint pair.
    for (int y = 0; y < gray.height(); ++y) {
        const uchar *row = gray.constScanLine(y);
        int start = -1, last = -1;
        auto finish = [&] {
            if (start < 0 || last - start < minimum) return;
            for (qsizetype i = lines.size(); i > 0; --i) {
                Line &previous = lines[i-1];
                if (y - previous.axis <= 3 && y > previous.axis &&
                    qAbs(previous.start-start)<=6 && qAbs(previous.end-last)<=6) {
                    previous.axis=y;
                    return;
                }
            }
            lines.append({y,start,last});
        };
        for (int x = 0; x < gray.width(); ++x) {
            if (row[x] >= 100) continue;
            if (start < 0 || x - last > 3) {
                finish();
                start = x;
            }
            last = x;
        }
        finish();
        // Return an oversized list as a sentinel; the caller rejects it.
        if (lines.size()>180) return lines;
    }
    std::stable_sort(lines.begin(),lines.end(),[](const Line &a,const Line &b) {
        if (a.axis!=b.axis) return a.axis<b.axis;
        return a.start<b.start;
    });
    return lines;
}
struct Table {
    QRect bounds;
    QJsonArray rows;
    QList<int> wordOrders;
    int firstOrder = -1;
    bool inferred = false;
};
Table findTable(const QImage &image, const QImage &gray, const QList<Line> &best, const QList<Word> &words) {
    if (words.size() < 4) return {};
    if (best.size() < 3 || best.size() > 40 || best.last().axis - best.first().axis < 30) return {};
    for (qsizetype i = 1; i < best.size(); ++i)
        if (best.at(i).axis - best.at(i - 1).axis < 8) return {};
    const int top = best.first().axis, bottom = best.last().axis;
    const int left = qMax(0, best.first().start - 6);
    const int right = qMin(gray.width() - 1, best.first().end + 6);
    QList<int> columns;
    for (int x = left; x <= right; ++x) {
        int dark = 0;
        for (int y = top; y <= bottom; ++y)
            if (gray.constScanLine(y)[x] < 100) ++dark;
        if (dark * 100 < (bottom - top + 1) * 87) continue;
        if (!columns.isEmpty() && x - columns.last() <= 3) columns.last() = x;
        else columns.append(x);
    }
    if (columns.size() < 3 || columns.size() > 24) return {};
    if (qAbs(columns.first() - best.first().start) > 12 ||
        qAbs(columns.last() - best.first().end) > 12) return {};
    for (qsizetype i = 1; i < columns.size(); ++i)
        if (columns.at(i) - columns.at(i - 1) < 8) return {};
    // Reject partial or irregular grids rather than invent merged cells.
    for (const Line &line : best) {
        for (int column : columns) {
            bool intersection = false;
            for (int yy = qMax(0, line.axis - 2); yy <= qMin(gray.height() - 1, line.axis + 2); ++yy)
                if (gray.constScanLine(yy)[column] < 100) intersection = true;
            if (!intersection) return {};
        }
    }
    const double sx = double(image.width()) / gray.width();
    const double sy = double(image.height()) / gray.height();
    const int rowCount = int(best.size()) - 1, colCount = int(columns.size()) - 1;
    QList<QList<Word>> cells(rowCount * colCount);
    Table table;
    table.bounds = QRect(QPoint(qRound(columns.first() * sx), qRound(top * sy)),
                         QPoint(qRound(columns.last() * sx), qRound(bottom * sy)));
    for (const Word &word : words) {
        const QPoint center = word.bounds.center();
        if (!table.bounds.contains(center)) {
            if (table.bounds.intersects(word.bounds)) return {};
            continue;
        }
        const double x = center.x() / sx, y = center.y() / sy;
        int row = -1, col = -1;
        for (int r = 0; r < rowCount; ++r)
            if (y > best.at(r).axis && y < best.at(r + 1).axis) row = r;
        for (int c = 0; c < colCount; ++c)
            if (x > columns.at(c) && x < columns.at(c + 1)) col = c;
        if (row < 0 || col < 0) return {};
        const QRect cell(QPoint(qRound(columns.at(col) * sx), qRound(best.at(row).axis * sy)),
                         QPoint(qRound(columns.at(col + 1) * sx), qRound(best.at(row + 1).axis * sy)));
        if (!cell.adjusted(-3, -3, 3, 3).contains(word.bounds)) return {};
        cells[row * colCount + col].append(word);
        table.wordOrders.append(word.order);
        if (table.firstOrder < 0) table.firstOrder = word.order;
    }
    if (table.wordOrders.size() < 4) return {};
    int populated = 0;
    for (int r = 0; r < rowCount; ++r) {
        QJsonArray row;
        for (int c = 0; c < colCount; ++c) {
            const QString text = wordText(cells.at(r * colCount + c));
            if (!text.isEmpty()) ++populated;
            row.append(text);
        }
        table.rows.append(row);
    }
    if (populated < 3) return {};
    return table;
}
// Group compatible horizontal rules, then split whenever both outer
// vertical edges do not connect adjacent rules. This prevents two
// vertically separated tables with identical widths becoming one grid.
QList<Table> findRuledTables(const QImage &image, const QList<Word> &words) {
    if (image.isNull() || words.size()<4 || words.size()>20000) return {};
    const QImage gray=image.scaled(1200,1200,Qt::KeepAspectRatio,Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_Grayscale8);
    if (gray.width()<100 || gray.height()<100) return {};
    const QList<Line> all=horizontalLines(gray);
    if (all.size()>180) return {};
    QList<Table> tables;
    QSet<int> grouped, assigned;
    auto connected=[&](const Line &a,const Line &b,int endpoint) {
        if (b.axis-a.axis<8) return false;
        const int edge=endpoint==0 ? a.start : a.end;
        int best=0;
        for (int x=qMax(0,edge-8);x<=qMin(gray.width()-1,edge+8);++x) {
            int dark=0;
            for (int y=a.axis;y<=b.axis;++y)
                if (gray.constScanLine(y)[x]<100) ++dark;
            best=qMax(best,dark);
        }
        return best*100 >= (b.axis-a.axis+1)*87;
    };
    auto accept=[&](const QList<Line> &run) {
        if (run.size()<3 || run.size()>40 || tables.size()>=8) return;
        Table table=findTable(image,gray,run,words);
        if (table.firstOrder<0) return;
        for (const Table &other:tables)
            if (table.bounds.intersects(other.bounds)) return;
        for (int order:table.wordOrders) if (assigned.contains(order)) return;
        for (int order:table.wordOrders) assigned.insert(order);
        tables.append(table);
    };
    for (int i=0;i<all.size() && tables.size()<8;++i) {
        if (grouped.contains(i)) continue;
        const Line seed=all.at(i);
        QList<Line> run;
        for (int j=i;j<all.size();++j) {
            if (grouped.contains(j)) continue;
            const Line line=all.at(j);
            if (qAbs(line.start-seed.start)>8 || qAbs(line.end-seed.end)>8) continue;
            grouped.insert(j);
            if (!run.isEmpty() && (!connected(run.last(),line,0) || !connected(run.last(),line,1))) {
                accept(run);
                run.clear();
            }
            run.append(line);
        }
        accept(run);
    }
    std::stable_sort(tables.begin(),tables.end(),[](const Table &a,const Table &b){
        return a.firstOrder<b.firstOrder;
    });
    return tables;
}
// Conservative candidate for a borderless numeric table: complete aligned
// rows, at least two columns, at least three rows, one numeric column,
// no intersecting unassigned words. Never infer empty cells or merged spans.
Table findBorderlessTable(const QList<Word> &words, const QImage &image, double median) {
    if (image.isNull() || words.size() < 6 || words.size() > 4000 || median < 5) return {};
    QList<Word> sorted = words;
    std::stable_sort(sorted.begin(),sorted.end(),[](const Word &a,const Word &b) {
        return a.bounds.center().y() < b.bounds.center().y();
    });
    QList<QList<Word>> lines;
    for (const Word &word : sorted) {
        if (lines.isEmpty() || qAbs(word.bounds.center().y()-lines.last().first().bounds.center().y()) > median*.45)
            lines.append(QList<Word>{});
        lines.last().append(word);
    }
    for (auto &line : lines) std::sort(line.begin(),line.end(),[](const Word &a,const Word &b) {
        return a.bounds.left() < b.bounds.left();
    });
    static const QRegularExpression number(QStringLiteral("^[+-]?[\\p{Nd}]+(?:[.,٫٬][\\p{Nd}]+)*%?$"));
    for (qsizetype start = 0; start+2 < lines.size(); ++start) {
        const auto &first = lines.at(start);
        const qsizetype columns = first.size();
        if (columns < 2 || columns > 8) continue;
        bool spaced = true;
        for (qsizetype c=1;c<columns;++c)
            if (first.at(c).bounds.left()-first.at(c-1).bounds.right() < median*2.5) spaced=false;
        if (!spaced) continue;
        QList<QList<Word>> candidate{first};
        double step = 0;
        for (qsizetype r=start+1;r<lines.size() && candidate.size()<40;++r) {
            const auto &line=lines.at(r);
            if (line.size()!=columns) break;
            const double gap = line.first().bounds.center().y()-candidate.last().first().bounds.center().y();
            if (gap < median*1.4 || gap > median*5 || (step>0 && qAbs(gap-step)>median*.8)) break;
            bool aligned=true;
            for (qsizetype c=0;c<columns;++c) {
                if (qAbs(line.at(c).bounds.left()-first.at(c).bounds.left())>median*.65 &&
                    qAbs(line.at(c).bounds.right()-first.at(c).bounds.right())>median*.65) aligned=false;
                if (c>0 && line.at(c).bounds.left()-line.at(c-1).bounds.right()<median*2.5) aligned=false;
            }
            if (!aligned) break;
            if (step==0) step=gap;
            candidate.append(line);
        }
        if (candidate.size()<3) continue;
        bool numeric=false;
        for (qsizetype c=0;c<columns;++c) {
            bool all=true;
            for (qsizetype r=1;r<candidate.size();++r)
                if (!number.match(candidate.at(r).at(c).text).hasMatch()) all=false;
            if (all) numeric=true;
        }
        if (!numeric) continue;
        Table table;
        table.inferred=true;
        QSet<int> included;
        for (const auto &line:candidate) {
            QJsonArray cells;
            for (const Word &word:line) {
                cells.append(word.text);
                table.bounds=table.bounds.united(word.bounds);
                included.insert(word.order);
                table.wordOrders.append(word.order);
                if (table.firstOrder<0 || word.order<table.firstOrder) table.firstOrder=word.order;
            }
            table.rows.append(cells);
        }
        bool overlaps=false;
        for (const Word &word:words)
            if (!included.contains(word.order) && table.bounds.intersects(word.bounds)) overlaps=true;
        if (!overlaps) return table;
    }
    return {};
}
}

namespace BookLayout {
QJsonArray analyze(const QJsonArray &raw, const QImage &image) {
    QList<Word> words;
    QList<int> heights;
    for (const QJsonValue &value : raw) {
        const QJsonObject object = value.toObject();
        const QString text = object.value(QStringLiteral("word")).toString();
        const QJsonValue xv=object.value(QStringLiteral("x")),yv=object.value(QStringLiteral("y")),
            wv=object.value(QStringLiteral("width")),hv=object.value(QStringLiteral("height"));
        const int x=xv.toInt(),y=yv.toInt(),w=wv.toInt(),h=hv.toInt();
        if (!xv.isDouble() || !yv.isDouble() || !wv.isDouble() || !hv.isDouble() ||
            xv.toDouble()!=x || yv.toDouble()!=y || wv.toDouble()!=w || hv.toDouble()!=h ||
            x<0 || y<0 || w<=0 || h<=0 || qint64(x)+w>1000000 || qint64(y)+h>1000000 ||
            (!image.isNull() && (qint64(x)+w>image.width() || qint64(y)+h>image.height())) ||
            text.isEmpty() || text.size()>4096) continue;
        if (words.size()>=50000) return {};
        const QRect rect(x,y,w,h);
        words.append({text, rect, object.value(QStringLiteral("block")).toInt(),
                      object.value(QStringLiteral("paragraph")).toInt(),
                      object.value(QStringLiteral("line")).toInt(), int(words.size())});
        heights.append(rect.height());
    }
    if (words.isEmpty()) return {};
    std::sort(heights.begin(), heights.end());
    const double median = heights.at(heights.size() / 2);
    // Scan rules once; reserve each accepted word identity before considering
    // borderless candidates. Keep a common upper bound for all tables.
    QList<Table> tables=findRuledTables(image,words);
    QSet<int> assigned;
    for (const Table &table:tables)
        for (int order:table.wordOrders) assigned.insert(order);
    QList<Word> remaining;
    for (const Word &word:words)
        if (!assigned.contains(word.order)) remaining.append(word);
    while (tables.size()<8) {
        const Table candidate=findBorderlessTable(remaining,image,median);
        if (candidate.firstOrder<0) break;
        bool overlaps = false;
        for (const Table &previous : tables)
            if (previous.bounds.intersects(candidate.bounds)) overlaps = true;
        if (overlaps) break;
        tables.append(candidate);
        for (int order : candidate.wordOrders) assigned.insert(order);
        QList<Word> rest;
        for (const Word &word : remaining)
            if (!assigned.contains(word.order)) rest.append(word);
        if (rest.size() == remaining.size()) break;
        remaining = rest;
    }
    QJsonArray result;
    QList<Word> group;
    auto flush = [&] {
        if (group.isEmpty()) return;
        const QString text = wordText(group);
        double average = 0;
        for (const Word &word : group) average += word.bounds.height();
        average /= group.size();
        QString type = QStringLiteral("paragraph");
        if (!text.contains(QLatin1Char('\n')) && text.size() <= 120 && average > median * 1.32)
            type = QStringLiteral("heading");
        else if (QRegularExpression(QStringLiteral("^\\s*(?:[-•–▪◦]|\\p{Nd}{1,4}[.\\x29]|\\(\\p{Nd}{1,4}\\))\\s+")).match(text).hasMatch())
            type = QStringLiteral("list");
        result.append(region(type, text, boundsOf(group)));
        group.clear();
    };
    for (const Word &word : words) {
        if (assigned.contains(word.order)) {
            flush();
            for (const Table &table : tables) {
                if (word.order != table.firstOrder) continue;
                QJsonObject item = region(QStringLiteral("table"), QString(), table.bounds);
                item.insert(QStringLiteral("rows"), table.rows);
                if (table.inferred) item.insert(QStringLiteral("inferred"), true);
                result.append(item);
                break;
            }
            continue;
        }
        if (!group.isEmpty() && (group.last().block != word.block || group.last().paragraph != word.paragraph))
            flush();
        group.append(word);
    }
    flush();
    return result;
}
QJsonArray proposeColumns(const QJsonArray &regions, bool rightFirst) {
    if (regions.size()<4 || regions.size()>1000 || !valid(regions)) return {};
    struct Box { QJsonObject region; QRect rect; };
    QList<Box> boxes;
    for (const QJsonValue &value:regions) {
        const QJsonObject obj=value.toObject();
        int coords[4];
        int k=0;
        for (const QString &key:{QStringLiteral("x"),QStringLiteral("y"),QStringLiteral("width"),QStringLiteral("height")}) {
            const QJsonValue v=obj.value(key);
            if (!v.isDouble() || v.toDouble()<0 || v.toDouble()>100000 || v.toDouble()!=v.toInt()) return {};
            coords[k++]=v.toInt();
        }
        if (coords[2]<1 || coords[3]<1) return {};
        boxes.append({obj,QRect(coords[0],coords[1],coords[2],coords[3])});
    }
    QRect pageExtent;
    for (const Box &box : boxes) pageExtent = pageExtent.united(box.rect);
    QList<Box> spanning, body;
    for (const Box &box : boxes) {
        if (box.region.value(QStringLiteral("type")).toString() == QStringLiteral("heading") &&
            qint64(box.rect.width()) * 4 >= qint64(pageExtent.width()) * 3)
            spanning.append(box);
        else body.append(box);
    }
    if (body.size() < 4) return {};
    boxes = body;
    std::stable_sort(boxes.begin(),boxes.end(),[](const Box &a,const Box &b){return a.rect.left()<b.rect.left();});
    QRect extent;
    for (const Box &box:boxes) extent=extent.united(box.rect);
    const int minimumGap=qMax(12,extent.width()/25);
    QList<int> cuts;
    int farRight=boxes.first().rect.right();
    for (int i=1;i<boxes.size();++i) {
        const int gap=boxes.at(i).rect.left()-farRight-1;
        if (gap>=minimumGap) cuts.append(i);
        farRight=qMax(farRight,boxes.at(i).rect.right());
    }
    if (cuts.isEmpty() || cuts.size()>3) return {};
    cuts.append(int(boxes.size()));
    QList<QList<Box>> columns;
    QList<QRect> extents;
    int begin=0;
    for (int cut:cuts) {
        if (cut-begin<2) return {}; // Single isolated blocks are ambiguous.
        const auto column=boxes.mid(begin,cut-begin);
        QRect bounds;
        for (const Box &box:column) bounds=bounds.united(box.rect);
        columns.append(column);
        extents.append(bounds);
        begin=cut;
    }
    for (int i=0;i<extents.size();++i) {
        for (int j=i+1;j<extents.size();++j) {
            const QRect a=extents.at(i), b=extents.at(j);
            const int overlap=qMin(a.bottom(),b.bottom())-qMax(a.top(),b.top())+1;
            if (overlap<=0 || overlap<qMin(a.height(),b.height())/2) return {};
        }
    }
    const QRect l=extents.first(), r=extents.last();
    QList<Box> before, after;
    for (const Box &box : spanning) {
        // A heading must reach both column extents and be vertically separate.
        if (box.rect.left() > l.right() || box.rect.right() < r.left()) return {};
        if (box.rect.bottom() < extent.top()) before.append(box);
        else if (box.rect.top() > extent.bottom()) after.append(box);
        else return {}; // Do not guess at interleaved full-width regions.
    }
    auto byRow=[](const Box &a,const Box &b){
        if (a.rect.top()!=b.rect.top()) return a.rect.top()<b.rect.top();
        return a.rect.left()<b.rect.left();
    };
    for (auto &column:columns) std::stable_sort(column.begin(),column.end(),byRow);
    std::stable_sort(before.begin(),before.end(),byRow);
    std::stable_sort(after.begin(),after.end(),byRow);
    QJsonArray result;
    const auto append=[&](const QList<Box> &column){for (const Box &box:column) result.append(box.region);};
    append(before);
    if (rightFirst) {
        for (qsizetype i=columns.size();i>0;--i) append(columns.at(i-1));
    } else {
        for (const auto &column:columns) append(column);
    }
    append(after);
    return result;
}
QJsonArray plain(const QString &text) {
    QJsonArray regions;
    for (const QString &line : text.split(QLatin1Char('\n')))
        regions.append(region(QStringLiteral("paragraph"), line, QRect()));
    return regions;
}
QString toText(const QJsonArray &regions) {
    QStringList parts;
    for (const QJsonValue &value : regions) {
        const QJsonObject object = value.toObject();
        if (object.value(QStringLiteral("type")).toString() == QStringLiteral("table")) {
            for (const QJsonValue &row : object.value(QStringLiteral("rows")).toArray()) {
                QStringList cells;
                for (const QJsonValue &cell : row.toArray()) cells.append(cell.toString());
                parts.append(cells.join(QLatin1Char('\t')));
            }
        } else parts.append(object.value(QStringLiteral("text")).toString());
    }
    return parts.join(QLatin1Char('\n'));
}
QJsonArray remapInline(const QString &before,const QString &after,const QJsonArray &runs) {
    if (before.size()>1000000 || after.size()>1000000) return {};
    auto validFor=[](const QString &text,const QJsonArray &values) {
        return valid(QJsonArray{QJsonObject{{QStringLiteral("type"),QStringLiteral("paragraph")},
            {QStringLiteral("text"),text},{QStringLiteral("inlineRuns"),values}}});
    };
    if (!validFor(before,runs)) return {};
    if (before==after) return runs;
    qsizetype prefix=0,suffix=0;
    const qsizetype shared=qMin(before.size(),after.size());
    while (prefix<shared && before.at(prefix)==after.at(prefix)) ++prefix;
    // Do not split a surrogate pair at the boundary.
    if (prefix>0 && prefix<before.size() && before.at(prefix).isLowSurrogate()) --prefix;
    while (suffix<shared-prefix && before.at(before.size()-1-suffix)==after.at(after.size()-1-suffix)) ++suffix;
    if (suffix>0 && before.at(before.size()-suffix).isLowSurrogate()) --suffix;
    const qsizetype oldEnd=before.size()-suffix;
    const qsizetype delta=after.size()-before.size();
    QJsonArray result;
    for (const QJsonValue &v:runs) {
        QJsonObject run=v.toObject();
        const int start=run.value(QStringLiteral("start")).toInt();
        const int end=start+run.value(QStringLiteral("length")).toInt();
        if (end<=prefix) result.append(run);
        else if (start>=oldEnd) {
            run.insert(QStringLiteral("start"),int(start+delta));
            result.append(run);
        }
        // Edited or ambiguous ranges are discarded, never applied to different words.
    }
    return validFor(after,result)?result:QJsonArray{};
}
bool sameTextInventory(const QString &left,const QString &right) {
    const QString a=left.simplified(),b=right.simplified();
    if (a==b) return true;
    if (a.size()!=b.size() || a.size()>1000000) return false;
    QStringList first=a.split(QLatin1Char(' '),Qt::SkipEmptyParts);
    QStringList second=b.split(QLatin1Char(' '),Qt::SkipEmptyParts);
    if (first.size()!=second.size() || first.size()>50000) return false;
    std::sort(first.begin(),first.end());
    std::sort(second.begin(),second.end());
    return first==second;
}
bool valid(const QJsonArray &regions) {
    if (regions.size() > 20000) return false;
    for (const QJsonValue &value : regions) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        const QString kind = item.value(QStringLiteral("type")).toString();
        if (item.contains(QStringLiteral("inlineRuns"))) {
            const QJsonValue runs=item.value(QStringLiteral("inlineRuns"));
            const QString text=item.value(QStringLiteral("text")).toString();
            if (kind==QStringLiteral("table") || !runs.isArray() || runs.toArray().size()>256) return false;
            int previousEnd=0;
            for (const QJsonValue &v:runs.toArray()) {
                if (!v.isObject()) return false;
                const QJsonObject run=v.toObject();
                const QJsonValue start=run.value(QStringLiteral("start")), length=run.value(QStringLiteral("length"));
                if (!start.isDouble() || !length.isDouble() || start.toDouble()!=start.toInt() ||
                    length.toDouble()!=length.toInt() || start.toInt()<previousEnd || length.toInt()<1 ||
                    qint64(start.toInt())+length.toInt()>text.size()) return false;
                const int end=start.toInt()+length.toInt();
                // UTF-16 positions must not split a surrogate pair.
                if ((start.toInt()>0 && text.at(start.toInt()).isLowSurrogate()) ||
                    (end<text.size() && text.at(end).isLowSurrogate()) ||
                    text.mid(start.toInt(),length.toInt()).contains(QLatin1Char('\n'))) return false;
                bool enabled=false;
                for (auto it=run.begin();it!=run.end();++it) {
                    if (it.key()==QStringLiteral("start") || it.key()==QStringLiteral("length")) continue;
                    if (it.key()!=QStringLiteral("bold") && it.key()!=QStringLiteral("italic") &&
                        it.key()!=QStringLiteral("underline") && it.key()!=QStringLiteral("strike")) return false;
                    if (!it.value().isBool() || !it.value().toBool()) return false;
                    enabled=true;
                }
                if (!enabled) return false;
                previousEnd=end;
            }
        }
        if (item.contains(QStringLiteral("marginRole"))) {
            const QString role=item.value(QStringLiteral("marginRole")).toString();
            if (kind==QStringLiteral("table") || !item.value(QStringLiteral("marginRole")).isString() ||
                (role!=QStringLiteral("header") && role!=QStringLiteral("footer") && role!=QStringLiteral("number") &&
                 role!=QStringLiteral("footnote"))) return false;
        }
        if (item.contains(QStringLiteral("headingLevel"))) {
            const QJsonValue level = item.value(QStringLiteral("headingLevel"));
            if (kind != QStringLiteral("heading") || !level.isDouble() || level.toInt() < 1 ||
                level.toInt() > 6 || level.toDouble() != level.toInt()) return false;
        }
        if (item.contains(QStringLiteral("style"))) {
            const QJsonValue value = item.value(QStringLiteral("style"));
            if (!value.isObject() || kind == QStringLiteral("table")) return false;
            const QJsonObject style = value.toObject();
            const QString family = style.value(QStringLiteral("family")).toString();
            const QString color = style.value(QStringLiteral("color")).toString();
            const QString alignment = style.value(QStringLiteral("alignment")).toString();
            static const QRegularExpression familyPattern(QStringLiteral("^[\\p{L}\\p{N} _-]{1,80}$"));
            static const QRegularExpression colorPattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
            if (style.contains(QStringLiteral("family")) &&
                (!style.value(QStringLiteral("family")).isString() ||
                 (!family.isEmpty() && !familyPattern.match(family).hasMatch()))) return false;
            if (style.contains(QStringLiteral("color")) && !colorPattern.match(color).hasMatch()) return false;
            if (style.contains(QStringLiteral("alignment")) && alignment != QStringLiteral("auto") &&
                alignment != QStringLiteral("left") && alignment != QStringLiteral("center") &&
                alignment != QStringLiteral("right") && alignment != QStringLiteral("justify")) return false;
            if (style.contains(QStringLiteral("size"))) {
                const QJsonValue size = style.value(QStringLiteral("size"));
                if (!size.isDouble() || size.toDouble() < 8 || size.toDouble() > 48) return false;
            }
            for (const QString &key : {QStringLiteral("linePercent"), QStringLiteral("afterPt")}) {
                if (!style.contains(key)) continue;
                const QJsonValue v = style.value(key);
                const int low = key == QStringLiteral("linePercent") ? 100 : 0;
                const int high = key == QStringLiteral("linePercent") ? 200 : 36;
                if (!v.isDouble() || v.toDouble() < low || v.toDouble() > high || v.toDouble() != v.toInt()) return false;
            }
            if (style.contains(QStringLiteral("direction"))) {
                const QString direction = style.value(QStringLiteral("direction")).toString();
                if (direction != QStringLiteral("auto") && direction != QStringLiteral("rtl") && direction != QStringLiteral("ltr")) return false;
            }
            if (style.contains(QStringLiteral("highlight"))) {
                const QString highlight = style.value(QStringLiteral("highlight")).toString();
                if (highlight != QStringLiteral("none") && !colorPattern.match(highlight).hasMatch()) return false;
            }
            for (const QString &key : {QStringLiteral("beforePt"), QStringLiteral("leftPt"),
                    QStringLiteral("rightPt"), QStringLiteral("firstPt"), QStringLiteral("letterSpacingPt")}) {
                if (!style.contains(key)) continue;
                const QJsonValue v = style.value(key);
                const int low = key == QStringLiteral("firstPt") ? -36 : 0;
                const int high = key == QStringLiteral("letterSpacingPt") ? 5 :
                    key == QStringLiteral("beforePt") ? 36 : 72;
                if (!v.isDouble() || v.toDouble() < low || v.toDouble() > high || v.toDouble() != v.toInt()) return false;
            }
            for (const QString &key : {QStringLiteral("bold"), QStringLiteral("italic"), QStringLiteral("underline"),
                    QStringLiteral("strike"), QStringLiteral("keepLines"), QStringLiteral("pageBreakBefore")})
                if (style.contains(key) && !style.value(key).isBool()) return false;
        }
        if (item.contains(QStringLiteral("inferred")) &&
            (kind != QStringLiteral("table") || !item.value(QStringLiteral("inferred")).isBool())) return false;
        if (item.contains(QStringLiteral("tableStyle"))) {
            if (kind != QStringLiteral("table") || !item.value(QStringLiteral("tableStyle")).isObject()) return false;
            const QJsonObject style = item.value(QStringLiteral("tableStyle")).toObject();
            for (auto it=style.begin(); it!=style.end(); ++it) {
                const QString key=it.key();
                const QJsonValue v=it.value();
                if (key==QStringLiteral("header") || key==QStringLiteral("borders")) {
                    if (!v.isBool()) return false;
                } else if (key==QStringLiteral("direction")) {
                    if (v.toString()!=QStringLiteral("rtl") && v.toString()!=QStringLiteral("ltr")) return false;
                } else if (key==QStringLiteral("alignment")) {
                    if (v.toString()!=QStringLiteral("left") && v.toString()!=QStringLiteral("center") &&
                        v.toString()!=QStringLiteral("right")) return false;
                } else if (key==QStringLiteral("padding") || key==QStringLiteral("widthPercent") ||
                           key==QStringLiteral("fontSize") || key==QStringLiteral("borderEighthPt")) {
                    const int lo=key==QStringLiteral("widthPercent")?25:key==QStringLiteral("fontSize")?8:
                        key==QStringLiteral("borderEighthPt")?2:0;
                    const int hi=key==QStringLiteral("widthPercent")?100:key==QStringLiteral("fontSize")?24:
                        key==QStringLiteral("borderEighthPt")?16:12;
                    if (!v.isDouble() || v.toDouble()!=v.toInt() || v.toInt()<lo || v.toInt()>hi) return false;
                } else if (key==QStringLiteral("cellAlignment")) {
                    const QString align=v.toString();
                    if (!v.isString() || (align!=QStringLiteral("auto") && align!=QStringLiteral("left") &&
                        align!=QStringLiteral("right") && align!=QStringLiteral("center"))) return false;
                } else if (key==QStringLiteral("verticalAlignment")) {
                    const QString align=v.toString();
                    if (!v.isString() || (align!=QStringLiteral("top") && align!=QStringLiteral("center") &&
                        align!=QStringLiteral("bottom"))) return false;
                } else if (key==QStringLiteral("headerFill") || key==QStringLiteral("bodyFill") ||
                           key==QStringLiteral("alternateFill") || key==QStringLiteral("textColor") ||
                           key==QStringLiteral("borderColor")) {
                    static const QRegularExpression tableColor(QStringLiteral("^#[0-9a-fA-F]{6}$"));
                    if (!v.isString() || !tableColor.match(v.toString()).hasMatch()) return false;
                } else return false;
            }
        }
        if (kind == QStringLiteral("table")) {
            const QJsonArray rows = item.value(QStringLiteral("rows")).toArray();
            if (rows.isEmpty() || rows.size() > 40) return false;
            const qsizetype columns = rows.first().toArray().size();
            if (columns < 1 || columns > 24) return false;
            for (const QJsonValue &row : rows) {
                if (!row.isArray() || row.toArray().size() != columns) return false;
                for (const QJsonValue &cell : row.toArray()) if (!cell.isString()) return false;
            }
        } else if ((kind != QStringLiteral("paragraph") && kind != QStringLiteral("heading") &&
                    kind != QStringLiteral("list")) || !item.value(QStringLiteral("text")).isString())
            return false;
    }
    return true;
}
}
