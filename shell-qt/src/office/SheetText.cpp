#include "SheetText.h"

#include <QDate>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QStringEncoder>

#include <algorithm>

static QString decoded(const QByteArray &b, TextKind *kind)
{
    const auto starts = [&b](const char *s, int n) { return b.size() >= n && !memcmp(b.constData(), s, size_t(n)); };
    kind->mark = true;
    if (starts("\xef\xbb\xbf", 3)) return QString::fromUtf8(b.constData() + 3, b.size() - 3);
    const auto wide = [&](QStringConverter::Encoding e, const char *name, int from) {
        kind->encoding = QLatin1String(name);
        QStringDecoder d(e);
        return QString(d.decode(QByteArrayView(b).sliced(from)));
    };
    if (starts("\xff\xfe", 2)) return wide(QStringConverter::Utf16LE, "UTF-16LE", 2);
    if (starts("\xfe\xff", 2)) return wide(QStringConverter::Utf16BE, "UTF-16BE", 2);
    kind->mark = false;
    // Every other byte nought, and there is no mark: two bytes to a letter.
    int even = 0, odd = 0;
    const int n = int(qMin<qsizetype>(b.size(), 4000));
    for (int i = 0; i < n; ++i) if (!b[i]) ++(i % 2 ? odd : even);
    if (n > 8 && odd > n / 3 && !even) return wide(QStringConverter::Utf16LE, "UTF-16LE", 0);
    if (n > 8 && even > n / 3 && !odd) return wide(QStringConverter::Utf16BE, "UTF-16BE", 0);
    QStringDecoder utf(QStringConverter::Utf8);
    QString s = utf.decode(b);
    if (!utf.hasError()) return s;
    // Then it is one byte to a letter, most likely as old Windows programs wrote.
    kind->encoding = QStringLiteral("Windows-1252");
    static const ushort high[32] = {0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
                                    0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178};
    s = QString::fromLatin1(b);
    for (QChar &c : s) if (c.unicode() >= 0x80 && c.unicode() < 0xa0) c = QChar(high[c.unicode() - 0x80]);
    return s;
}

QList<QStringList> splitText(const QString &t, QChar between, qint64 most)
{
    QList<QStringList> out;
    QStringList row;
    QString now;
    bool quoted = false, any = false;
    qint64 cells = 0;
    const qsizetype n = t.size();
    for (qsizetype i = 0; i < n; ++i) {
        const QChar c = t[i];
        if (quoted) {
            if (c != u'"') { now += c; continue; }
            if (i + 1 < n && t[i + 1] == u'"') { now += c; ++i; continue; }
            quoted = false;
        } else if (c == u'"' && now.isEmpty()) {
            quoted = any = true;
        } else if (c == between) {
            row << now;
            now.clear();
            any = true;
            if (++cells > most) break;
        } else if (c == u'\n' || c == u'\r') {
            if (c == u'\r' && i + 1 < n && t[i + 1] == u'\n') ++i;
            row << now;
            now.clear();
            out << row;
            row.clear();
            any = false;
            if (++cells > most) break;
        } else {
            now += c;
            any = true;
        }
    }
    if (any || !now.isEmpty()) { row << now; out << row; }
    return out;
}

/** The sign that cuts the first lines into the same number of parts. */
static QChar guess(const QString &t, const QString &name)
{
    if (t.startsWith(QLatin1String("sep=")) && t.size() > 4) return t[4];
    const QString start = t.left(20000);
    QChar best = name.endsWith(QLatin1String(".tsv"), Qt::CaseInsensitive) || name.endsWith(QLatin1String(".tab"), Qt::CaseInsensitive) ? u'\t' : u',';
    double most = 0;
    for (const QChar c : {QChar(u','), QChar(u';'), QChar(u'\t'), QChar(u'|')}) {
        QList<QStringList> rows = splitText(start, c, 4000);
        if (rows.size() > 1 && start.size() < t.size()) rows.removeLast();
        if (rows.isEmpty()) continue;
        QMap<int, int> widths;
        for (const QStringList &r : rows) ++widths[int(r.size())];
        int width = 1, times = 0;
        for (auto i = widths.begin(); i != widths.end(); ++i) if (i.key() > 1 && i.value() >= times) { width = i.key(); times = i.value(); }
        const double score = width < 2 ? 0 : double(times) / double(rows.size()) * (1 + qMin(width, 20) * 0.02);
        if (score > most + 1e-9) { most = score; best = c; }
    }
    return best;
}

QString readText(const QByteArray &bytes, const QString &name, SheetCore &book, TextKind *kind, QStringList *losses)
{
    if (bytes.size() > 300 * 1024 * 1024)
        return QStringLiteral("The file is too large to open here");
    QString t = decoded(bytes, kind);
    if (t.left(4000).count(QChar(0)) > 2)
        return QStringLiteral("This is not text");
    kind->between = guess(t, name);
    if (t.startsWith(QLatin1String("sep="))) t = t.mid(t.indexOf(u'\n') + 1);
    const QList<QStringList> rows = splitText(t, kind->between);
    t.clear();
    /* With semicolons between, a comma is mostly the point of a number: in the
       countries where numbers are written so, lists are cut like this. */
    int comma = 0, point = 0;
    // The day comes first wherever dates are written with points.
    static const QRegularExpression dotted(QStringLiteral("^\\s*(\\d{1,2})\\.(\\d{1,2})\\.(\\d{4})\\s*$"));
    if (kind->between == u';')
        for (int i = 0; i < qMin<qsizetype>(rows.size(), 400); ++i)
            for (const QString &f : rows[i]) {
                const int a = int(f.lastIndexOf(u',')), b = int(f.lastIndexOf(u'.'));
                if ((a < 0) == (b < 0)) { if (a > b && b >= 0) ++comma; continue; }
                bool digits = f.size() > 1;
                for (const QChar c : f) digits = digits && (c.isDigit() || c == u',' || c == u'.' || c == u'-');
                if (digits && !dotted.match(f).hasMatch()) ++(a >= 0 ? comma : point);
            }
    book.clear();
    const SheetP s = book.addRaw(book.freeSheetName(name.section(u'.', 0, -2).left(31).remove(u'/').isEmpty() ? QStringLiteral("Sheet 1") : name.section(u'.', 0, -2).left(31)));
    QHash<QString, int> styles;
    int wide = 0;
    if (rows.size() > MAX_ROWS) *losses << QStringLiteral("Rows after the %1th: a sheet has no more").arg(MAX_ROWS);
    for (int r = 0; r < qMin<qsizetype>(rows.size(), MAX_ROWS); ++r)
        for (int c = 0; c < qMin<qsizetype>(rows[r].size(), MAX_COLS); ++c) {
            QString f = rows[r][c];
            if (f.isEmpty()) continue;
            wide = qMax(wide, c + 1);
            if (comma > point && f.contains(u',')) {
                bool digits = true;
                for (const QChar x : f) digits = digits && (x.isDigit() || x == u',' || x == u'.' || x == u'-' || x == u'%' || x == u' ');
                if (digits) f = f.remove(u'.').replace(u',', u'.');
            }
            // What somebody else wrote is never taken for a formula, and 007 stays 007.
            const QString plain = f.trimmed();
            const bool code = plain.size() > 1 && ((plain[0] == u'0' && plain[1].isDigit()) || plain[0] == u'+' || plain.size() > 15);
            QString format;
            Value v = code || plain.startsWith(u'=') ? Value::text(f) : understand(f, &format);
            if (const auto m = dotted.match(f); m.hasMatch() && QDate::isValid(m.captured(3).toInt(), m.captured(2).toInt(), m.captured(1).toInt()) && m.captured(3).toInt() >= 1900) {
                v = Value::num(dateNumber(m.captured(3).toInt(), m.captured(2).toInt(), m.captured(1).toInt()));
                format = QStringLiteral("dd\\.mm\\.yyyy");
            }
            int style = -1;
            if (v.kind == Value::Number && !format.isEmpty()) {
                const auto i = styles.constFind(format);
                if (i != styles.constEnd()) style = *i;
                else { Style st; st.format = format; style = *styles.insert(format, book.styleId(st)); }
            }
            book.putRaw(*s, r, c, Content::of(v, style));
        }
    book.changedAll();
    book.recalc();
    return {};
}

QString joinText(const QStringList &fields, QChar between)
{
    QString out;
    for (int i = 0; i < fields.size(); ++i) {
        const QString &f = fields[i];
        if (i) out += between;
        if (f.contains(between) || f.contains(u'"') || f.contains(u'\n') || f.contains(u'\r')) out += u'"' + QString(f).replace(u'"', QLatin1String("\"\"")) + u'"';
        else out += f;
    }
    return out;
}

QByteArray writeText(const SheetCore &book, const SheetData &s, const TextKind &kind, QString *why)
{
    int rows = 0, cols = 0;
    s.used(&rows, &cols);
    if (qint64(rows) * cols > 200000000) { *why = QStringLiteral("There is too much on this sheet for such a file"); return {}; }
    QString out;
    for (int r = 0; r < rows; ++r) {
        QStringList f;
        for (int c = 0; c < cols; ++c) {
            const Cell *x = s.at(r, c);
            if (!x || x->kind == Value::Empty) { f << QString(); continue; }
            const QString format = book.style(book.styleAt(s, r, c)).format;
            // Numbers with all their digits; days as they are seen, or nobody knew them.
            f << (x->kind == Value::Number ? (isDateFormat(format) ? show(x->value(), format) : format.endsWith(u'%') ? joinedNumber(x->n * 100) + u'%' : plainNumber(x->n)) : show(x->value(), {}));
        }
        out += joinText(f, kind.between) + u'\n';
    }
    if (kind.encoding.startsWith(QLatin1String("UTF-16"))) {
        QStringEncoder e(kind.encoding.endsWith(QLatin1String("BE")) ? QStringConverter::Utf16BE : QStringConverter::Utf16LE);
        QByteArray b = kind.mark ? (kind.encoding.endsWith(QLatin1String("BE")) ? QByteArray("\xfe\xff") : QByteArray("\xff\xfe")) : QByteArray();
        return b + QByteArray(e.encode(out));
    }
    if (kind.encoding == QLatin1String("Windows-1252")) {
        // Only if every letter has a place there; otherwise nothing is lost in UTF-8.
        const bool fits = std::all_of(out.begin(), out.end(), [](QChar c) { return c.unicode() < 0x80 || (c.unicode() >= 0xa0 && c.unicode() < 0x100); });
        if (fits) return out.toLatin1();
    }
    return (kind.mark ? QByteArray("\xef\xbb\xbf") : QByteArray()) + out.toUtf8();
}

QList<QStringList> tableOf(const QString &html)
{
    QList<QStringList> out;
    const qsizetype from = html.indexOf(QLatin1String("<table"), 0, Qt::CaseInsensitive);
    if (from < 0) return out;
    QStringList row;
    QString now;
    bool in = false;
    int wide = 1;
    QMap<int, int> down;                    // columns a cell above still covers
    const auto place = [&] { while (down.value(int(row.size())) > 0) { --down[int(row.size())]; row << QString(); } };
    const auto cell = [&] { if (!in) return; row << now.trimmed(); for (int i = 1; i < wide; ++i) row << QString(); now.clear(); in = false; };
    const auto line = [&] { cell(); place(); if (!row.isEmpty()) out << row; row.clear(); };
    static const QHash<QString, QString> names{{"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"nbsp", " "}, {"apos", "'"}, {"euro", "€"}, {"pound", "£"}, {"ndash", "–"}, {"mdash", "—"}, {"deg", "°"}};
    for (qsizetype i = from; i < html.size() && out.size() < 200000;) {
        const QChar c = html[i];
        if (c == u'<') {
            const qsizetype e = html.indexOf(u'>', i);
            if (e < 0) break;
            const QString tag = html.mid(i + 1, qMin<qsizetype>(e - i - 1, 2000)).toLower(), name = tag.section(u' ', 0, 0).section(u'\n', 0, 0);
            const auto span = [&tag](const char *what) { const qsizetype k = tag.indexOf(QLatin1String(what)); return k < 0 ? 1 : qBound(1, tag.mid(k + 8).remove(u'"').remove(u'\'').section(u' ', 0, 0).section(u'/', 0, 0).toInt(), 200); };
            if (name == QLatin1String("tr") || name == QLatin1String("/tr")) line();
            else if (name == QLatin1String("td") || name == QLatin1String("th")) {
                cell(); place();
                wide = span("colspan=");
                if (const int d = span("rowspan="); d > 1) for (int k = 0; k < wide; ++k) down[int(row.size()) + k] = d - 1;
                in = true;
            } else if (name == QLatin1String("/td") || name == QLatin1String("/th")) cell();
            else if (name == QLatin1String("br") || name == QLatin1String("br/")) now += u'\n';
            else if (name == QLatin1String("/table")) break;
            i = e + 1;
        } else if (c == u'&') {
            const qsizetype e = html.indexOf(u';', i);
            const QString n = e > i && e - i < 10 ? html.mid(i + 1, e - i - 1) : QString();
            if (n.startsWith(u'#')) { bool ok = false; const uint u = n.startsWith(QLatin1String("#x")) ? n.mid(2).toUInt(&ok, 16) : n.mid(1).toUInt(&ok); if (ok && u && u < 0x110000) now += QString::fromUcs4(reinterpret_cast<const char32_t *>(&u), 1); i = e + 1; }
            else if (names.contains(n)) { now += names[n]; i = e + 1; }
            else { now += c; ++i; }
        } else {
            if (c.isSpace()) { if (!now.isEmpty() && !now.back().isSpace()) now += u' '; }
            else now += c;
            ++i;
        }
    }
    line();
    return out;
}
