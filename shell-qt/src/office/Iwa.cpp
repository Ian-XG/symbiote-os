#include "Iwa.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

static constexpr qint64 MOST = 1LL << 30;

static QString s(const char *t) { return QString::fromLatin1(t); }

// ── messages ───────────────────────────────────────────────────

static bool varint(const uchar *d, qsizetype n, qsizetype *i, quint64 *v)
{
    *v = 0;
    for (int shift = 0; shift < 70 && *i < n; shift += 7) {
        const uchar b = d[(*i)++];
        if (shift < 64) *v |= quint64(b & 0x7f) << shift;
        if (!(b & 0x80)) return true;
    }
    return false;
}

bool Msg::next(qsizetype *i, Field *f) const
{
    quint64 key, len;
    if (*i >= n || !varint(d, n, i, &key)) return false;
    f->id = int(key >> 3 & 0x1fffffff), f->wire = int(key & 7);
    f->v = 0, f->d = nullptr, f->n = 0;
    switch (f->wire) {
    case 0: return varint(d, n, i, &f->v);
    case 1: if (n - *i < 8) return false; f->v = qFromLittleEndian<quint64>(d + *i); *i += 8; return true;
    case 5: if (n - *i < 4) return false; f->v = qFromLittleEndian<quint32>(d + *i); *i += 4; return true;
    case 2:
        if (!varint(d, n, i, &len) || len > quint64(n - *i)) return false;
        f->d = d + *i, f->n = qsizetype(len), *i += f->n;
        return true;
    }
    return false;
}

static double realOf(const Msg::Field &f)
{
    double v = 0;
    if (f.wire == 1) std::memcpy(&v, &f.v, 8);
    else if (f.wire == 5) { const quint32 q = quint32(f.v); float k; std::memcpy(&k, &q, 4); v = double(k); }
    else v = double(qint64(f.v));
    return std::isfinite(v) ? v : 0;
}

bool Msg::has(int id) const { Field f; for (qsizetype i = 0; next(&i, &f);) if (f.id == id) return true; return false; }
quint64 Msg::num(int id, quint64 v) const { Field f; for (qsizetype i = 0; next(&i, &f);) if (f.id == id && f.wire != 2) v = f.v; return v; }
int Msg::whole(int id, int otherwise) const { return int(qBound(qint64(-2147483647), qint64(num(id, quint64(qint64(otherwise)))), qint64(2147483647))); }
double Msg::real(int id, double v) const { Field f; for (qsizetype i = 0; next(&i, &f);) if (f.id == id && f.wire != 2) v = realOf(f); return v; }
QByteArray Msg::bytes(int id) const { Field f; QByteArray v; for (qsizetype i = 0; next(&i, &f);) if (f.id == id && f.wire == 2) v = QByteArray(reinterpret_cast<const char *>(f.d), f.n); return v; }
QString Msg::str(int id) const { return QString::fromUtf8(bytes(id)); }
Msg Msg::at(int id) const { Field f; Msg v; for (qsizetype i = 0; next(&i, &f);) if (f.id == id && f.wire == 2) v = Msg{whose, f.d, f.n}; return v; }
QVector<Msg> Msg::all(int id) const { Field f; QVector<Msg> v; for (qsizetype i = 0; next(&i, &f);) if (f.id == id && f.wire == 2) v << Msg{whose, f.d, f.n}; return v; }
QStringList Msg::strs(int id) const { QStringList v; for (const Msg &m : all(id)) v << QString::fromUtf8(reinterpret_cast<const char *>(m.d), m.n); return v; }
QVector<quint64> Msg::refs(int id) const { QVector<quint64> v; for (const Msg &m : all(id)) v << m.num(1); return v; }
QVector<quint64> Msg::nums(int id) const
{
    Field f;
    QVector<quint64> v;
    for (qsizetype i = 0; next(&i, &f);) {
        if (f.id != id) continue;
        if (f.wire != 2) { v << f.v; continue; }
        quint64 q;
        for (qsizetype k = 0; k < f.n && varint(f.d, f.n, &k, &q);) v << q;
    }
    return v;
}
QVector<double> Msg::reals(int id) const
{
    Field f;
    QVector<double> v;
    for (qsizetype i = 0; next(&i, &f);) {
        if (f.id != id) continue;
        if (f.wire != 2) { v << realOf(f); continue; }
        for (qsizetype k = 0; k + 4 <= f.n; k += 4) { Field g; g.wire = 5, g.v = qFromLittleEndian<quint32>(f.d + k); v << realOf(g); }
    }
    return v;
}

// ── the file ───────────────────────────────────────────────────

/** Snappy, in blocks of their own. Empty if it is broken, or unpacks to more than `most`. */
static QByteArray unpack(const QByteArray &part, qint64 most)
{
    const auto *d = reinterpret_cast<const uchar *>(part.constData());
    const qsizetype n = part.size();
    QByteArray out;
    for (qsizetype i = 0; i + 4 <= n;) {
        if (d[i] != 0) return {};
        const qsizetype len = d[i + 1] | d[i + 2] << 8 | d[i + 3] << 16;
        i += 4;
        if (len > n - i) return {};
        const uchar *b = d + i;
        i += len;
        qsizetype k = 0;
        quint64 want;
        if (!varint(b, len, &k, &want) || want > quint64(most - out.size())) return {};
        const qsizetype from = out.size(), end = from + qsizetype(want);
        // No block unpacks to more than some twenty times what it is.
        if (want > quint64(len) * 64 + 64) return {};
        out.resize(end);
        char *o = out.data();
        qsizetype at = from;
        while (k < len) {
            const int tag = b[k++];
            qsizetype size, back = 0;
            if ((tag & 3) == 0) {
                size = tag >> 2;
                if (size >= 60) { const int more = int(size) - 59; if (k + more > len) return {}; size = 0; for (int q = 0; q < more; ++q) size |= qsizetype(b[k++]) << (8 * q); }
                ++size;
                if (size > len - k || size > end - at) return {};
                std::memcpy(o + at, b + k, size_t(size));
                k += size, at += size;
                continue;
            }
            const int more = (tag & 3) == 1 ? 1 : (tag & 3) == 2 ? 2 : 4;
            if (k + more > len) return {};
            for (int q = 0; q < more; ++q) back |= qsizetype(b[k++]) << (8 * q);
            if (more == 1) size = (tag >> 2 & 7) + 4, back |= qsizetype(tag >> 5) << 8;
            else size = (tag >> 2) + 1;
            if (back == 0 || back > at - from || size > end - at) return {};
            for (; size > 0; --size, ++at) o[at] = o[at - back];
        }
        if (at != end) return {};
    }
    return out;
}

void Iwa::put(const QByteArray &part)
{
    const QByteArray b = unpack(part, MOST - m_size);
    m_size += b.size();
    const Msg all{b, reinterpret_cast<const uchar *>(b.constData()), b.size()};
    for (qsizetype i = 0; i < all.n;) {
        quint64 len;
        if (!varint(all.d, all.n, &i, &len) || len > quint64(all.n - i)) return;
        const Msg head{b, all.d + i, qsizetype(len)};
        i += qsizetype(len);
        bool first = true;
        for (const Msg &m : head.all(2)) {
            const quint64 size = m.num(3);
            if (size > quint64(all.n - i)) return;
            // What follows the first are changes to it that an older program could not read.
            if (first) m_all.insert(head.num(1), {m.whole(1), Msg{b, all.d + i, qsizetype(size)}});
            first = false;
            i += qsizetype(size);
        }
    }
}

bool Iwa::is(const QString &path)
{
    if (QFileInfo(path).isDir()) return QFileInfo::exists(path + s("/Index.zip")) || QFileInfo::exists(path + s("/index.xml")) || QFileInfo::exists(path + s("/index.apxl"));
    Zip z;
    if (!z.open(path).isEmpty()) return false;
    for (const char *n : {"Index/Document.iwa", "Index.zip", "index.xml", "index.apxl", ".iwph"}) if (z.has(s(n))) return true;
    return false;
}

QString Iwa::open(const QString &path)
{
    if (QFileInfo(path).isDir()) m_folder = path;
    else if (const QString why = m_zip.open(path); !why.isEmpty()) return why;
    const auto here = [&](const char *n) { return m_folder.isEmpty() ? m_zip.has(s(n)) : QFileInfo::exists(m_folder + u'/' + s(n)); };
    if (here(".iwph")) return s("It is locked with a password. On the Mac, take the password away (File, Set Password) and save it");
    if (here("index.xml") || here("index.apxl") || here("index.xml.gz")) return s("It was made with a version from before 2013, and that cannot be read here. On a Mac, open it and save it again, or export it");
    Zip inner;
    const Zip *from = &m_zip;
    if (here("Index.zip")) {
        QByteArray b;
        if (m_folder.isEmpty()) b = m_zip.file(s("Index.zip"));
        else if (QFile f(m_folder + s("/Index.zip")); f.size() < MOST && f.open(QIODevice::ReadOnly)) b = f.readAll();
        if (const QString why = inner.take(b); !why.isEmpty()) return why;
        from = &inner;
    }
    for (const QString &n : from->names())
        if (n.endsWith(QLatin1String(".iwa"))) {
            put(from->file(n));
            if (m_size > MOST - 1024 || m_all.size() > 10000000) return s("There is more in it than can be opened here");
        }
    if (m_all.isEmpty()) return s("The file is damaged");
    // 11006 lists what is in the folder Data: 4 is the name it has there.
    for (const quint64 id : of(11006))
        for (const Msg &m : get(id).all(4)) m_files.insert(m.num(1), m.str(4).isEmpty() ? m.str(3) : m.str(4));
    return {};
}

QVector<quint64> Iwa::of(int type) const
{
    QVector<quint64> out;
    for (auto i = m_all.cbegin(); i != m_all.cend(); ++i) if (i->type == type) out << i.key();
    std::sort(out.begin(), out.end());
    return out;
}

QByteArray Iwa::data(quint64 id) const
{
    const QString name = m_files.value(id);
    if (name.isEmpty() || name.contains(u'/') || name.startsWith(QLatin1String(".."))) return {};
    if (m_folder.isEmpty()) return m_zip.file(s("Data/") + name);
    QFile f(m_folder + s("/Data/") + name);
    return f.size() < (256 << 20) && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// ── looks ──────────────────────────────────────────────────────

QColor Iwa::color(const Msg &c)
{
    if (!c.there()) return {};
    const auto one = [&](int id, double v = 0) { return float(qBound(0., c.real(id, v), 1.)); };
    switch (c.num(1)) {
    case 1: return QColor::fromRgbF(one(3), one(4), one(5), one(6, 1)).toRgb();
    case 2: { QColor k = QColor::fromCmykF(one(7), one(8), one(9), one(10)).toRgb(); k.setAlphaF(one(6, 1)); return k; }
    case 3: return QColor::fromRgbF(one(11), one(11), one(11), one(6, 1)).toRgb();
    }
    return {};
}

IwaStroke Iwa::stroke(const Msg &k)
{
    IwaStroke out;
    if (!k.there()) return out;
    const Msg pattern = k.at(6);
    // A pattern of kind 2 is none at all, and then there is no line.
    if (pattern.there() && pattern.num(1) == 2) return out;
    out.width = qBound(0., k.real(2, 1), 200.), out.ink = color(k.at(1));
    out.dashed = pattern.there() && pattern.num(1) == 0 && pattern.num(3) > 0;
    return out;
}

/** "HelveticaNeue-BoldItalic" is how a Mac calls one face of "Helvetica Neue". */
QString Iwa::family(const QString &face, bool *bold, bool *italic)
{
    const qsizetype cut = face.indexOf(u'-');
    QString name = (cut > 0 ? face.left(cut) : face).left(80);
    const QString how = cut > 0 ? face.mid(cut + 1).toLower() : QString();
    for (const char *k : {"bold", "heavy", "black"}) if (how.contains(QLatin1String(k)) && !how.contains(QLatin1String("semi"))) *bold = true;
    if (how.contains(QLatin1String("semibold")) || how.contains(QLatin1String("demi"))) *bold = true;
    if (how.contains(QLatin1String("italic")) || how.contains(QLatin1String("oblique")) || how == QLatin1String("it")) *italic = true;
    for (const char *k : {"PSMT", "MT", "PS"}) if (name.endsWith(QLatin1String(k)) && name.size() > 4) { name.chop(qsizetype(std::strlen(k))); break; }
    static const QRegularExpression joined(s("(?<=[a-z])(?=[A-Z])|(?<=[A-Z])(?=[A-Z][a-z])"));
    return name.contains(u' ') ? name : name.replace(joined, s(" "));
}

QVector<Msg> Iwa::chain(quint64 id, int super) const
{
    QVector<Msg> out;
    while (id && out.size() < 30) {
        const Msg m = get(id);
        if (!m.there()) break;
        out << m;
        Msg base = m;
        for (int k = 0; k < super; ++k) base = base.at(1);
        id = base.ref(3);
    }
    return out;
}

/** 11 of a style of letters, or of a paragraph: written over what there was. */
static void apply(const Msg &p, IwaLook *l)
{
    Msg::Field f;
    bool faced = false;
    QString face;
    for (qsizetype i = 0; p.next(&i, &f);) {
        const Msg in{p.whose, f.d, f.n};
        switch (f.id) {
        case 1: l->bold = f.v; break;
        case 2: l->italic = f.v; break;
        case 3: l->size = qBound(1., realOf(f), 2000.); break;
        case 5: faced = true, face = QString::fromUtf8(reinterpret_cast<const char *>(f.d), f.n); break;
        case 7: l->ink = Iwa::color(in); break;
        case 10: l->raise = f.v == 1 ? 1 : f.v == 2 ? -1 : 0; break;
        case 11: l->under = int(qMin<quint64>(f.v, 2)); break;
        case 12: l->strike = f.v; break;
        case 13: l->caps = f.v == 1 ? 1 : f.v == 2 ? 2 : 0; break;
        case 26: l->back = Iwa::color(in); break;
        case 46: if (const Msg c = in.at(1); c.there() && !p.has(7)) l->ink = Iwa::color(c); break;
        }
    }
    if (faced && !face.isEmpty()) l->font = Iwa::family(face, &l->bold, &l->italic);
}

IwaLook Iwa::look(quint64 style, const IwaLook &over) const
{
    IwaLook l = over;
    const QVector<Msg> up = chain(style);
    for (auto i = up.crbegin(); i != up.crend(); ++i) apply(i->at(11), &l);
    return l;
}

IwaPara Iwa::para(quint64 style) const
{
    IwaPara out;
    const QVector<Msg> up = chain(style);
    for (const Msg &m : up) {
        if (out.name.isEmpty()) out.name = m.at(1).str(1);
        if (out.key.isEmpty()) out.key = m.at(1).str(2);
    }
    for (auto i = up.crbegin(); i != up.crend(); ++i) {
        apply(i->at(11), &out.look);
        const Msg p = i->at(12);
        if (p.has(1)) out.align = int(qMin<quint64>(p.num(1), 4));
        out.first = p.real(7, out.first), out.left = p.real(11, out.left), out.right = p.real(19, out.right);
        out.after = p.real(20, out.after), out.before = p.real(21, out.before);
        out.outline = int(qMin<quint64>(p.num(27, quint64(out.outline)), 9));
        if (p.has(14)) out.breaks = p.flag(14);
        if (const Msg k = p.at(13); k.there()) out.spaced = int(k.num(1)), out.spacing = qBound(0., k.real(2, 1), 1000.);
    }
    return out;
}

// ── words ──────────────────────────────────────────────────────

QVector<IwaBlock> Iwa::text(quint64 storage) const
{
    const Msg t = get(storage);
    const QString all = t.strs(3).join(QString());
    // What holds from a letter on, until the next that is said.
    using Table = QVector<std::pair<qsizetype, quint64>>;
    // Of a paragraph or a list, one that names nothing means that it goes on.
    const auto table = [&](int id, bool goes = false) {
        Table out;
        for (const Msg &e : t.at(id).all(1)) if (!goes || e.ref(2)) out << std::pair(qsizetype(e.num(1)), e.ref(2));
        std::stable_sort(out.begin(), out.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        return out;
    };
    const Table paras = table(5, true), lists = table(7, true), chars = table(8), things = table(9), fields = table(11);
    Table levels;
    for (const Msg &e : t.at(6).all(1)) levels << std::pair(qsizetype(e.num(1)), e.num(2));
    const auto at = [](const Table &q, qsizetype i) {
        const auto k = std::upper_bound(q.cbegin(), q.cend(), i, [](qsizetype v, const auto &e) { return v < e.first; });
        return k == q.cbegin() ? quint64(0) : std::prev(k)->second;
    };
    QHash<quint64, IwaPara> seen;
    QHash<quint64, IwaLook> looks;
    QHash<quint64, QVector<IwaMark>> marks;
    QVector<qsizetype> cuts;
    for (const Table *q : {&chars, &things, &fields}) for (const auto &e : *q) cuts << e.first;
    std::sort(cuts.begin(), cuts.end());

    QVector<IwaBlock> out;
    bool breaks = false;
    for (qsizetype from = 0; from <= all.size() && out.size() < 2000000;) {
        qsizetype to = from;
        const auto ends = [](QChar c) { return c == u'\n' || c == u'\r' || c == QChar(0x2029) || c == QChar(4) || c == QChar(5) || c == QChar(6); };
        while (to < all.size() && !ends(all[to])) ++to;
        // The last end is that of the text, and begins no paragraph.
        if (from == all.size() && !out.isEmpty()) break;
        IwaBlock b;
        const quint64 style = at(paras, from);
        auto p = seen.find(style);
        if (p == seen.end()) p = seen.insert(style, para(style)), looks.clear();
        b.p = *p;
        b.p.breaks |= breaks;
        breaks = to < all.size() && (all[to] == QChar(4) || all[to] == QChar(5));
        b.level = int(qMin<quint64>(at(levels, from), 8));
        b.list = at(lists, from);
        if (b.list && !marks.contains(b.list)) {
            QVector<IwaMark> m(9);
            const QVector<Msg> up = chain(b.list);
            const auto first = [&](int id) { for (const Msg &k : up) if (k.has(id)) return k; return Msg(); };
            const QVector<quint64> kinds = first(11).nums(11), numbers = first(15).nums(15);
            const QVector<double> text = first(12).reals(12), marks_ = first(13).reals(13);
            const QStringList signs = first(16).strs(16);
            for (int i = 0; i < 9; ++i) {
                m[i].kind = int(qMin<quint64>(kinds.value(i), 3)), m[i].number = int(qMin<quint64>(numbers.value(i), 64)), m[i].sign = signs.value(i).left(8);
                m[i].hang = qBound(0., text.value(i, 18), 200.), m[i].left = qBound(0., marks_.value(i) + m[i].hang, 800.);
            }
            marks.insert(b.list, m);
        }
        b.marks = marks.value(b.list);
        for (qsizetype i = from; i < to;) {
            const auto next = std::upper_bound(cuts.cbegin(), cuts.cend(), i);
            const qsizetype e = next == cuts.cend() ? to : qMin(to, *next);
            IwaRun r;
            const quint64 letters = at(chars, i);
            auto l = looks.find(letters ^ style << 32);
            if (l == looks.end()) l = looks.insert(letters ^ style << 32, letters ? look(letters, b.p.look) : b.p.look);
            r.look = *l;
            if (const quint64 f = at(fields, i); f && type(f) == 2032) r.link = get(f).str(2).left(4000);
            for (qsizetype k = i; k < e; ++k) {
                const QChar c = all[k];
                if (c == QChar(0xfffc)) {
                    const auto j = std::lower_bound(things.cbegin(), things.cend(), k, [](const auto &q, qsizetype v) { return q.first < v; });
                    if (!r.text.isEmpty()) b.runs << r, r.text.clear();
                    if (j != things.cend() && j->first == k && j->second) { IwaRun o = r; o.thing = j->second; b.runs << o; }
                } else if (c == QChar(0x0e)) { IwaRun o = r; o.text.clear(); const auto j = std::lower_bound(things.cbegin(), things.cend(), k, [](const auto &q, qsizetype v) { return q.first < v; }); o.thing = j != things.cend() && j->first == k ? j->second : 0; if (!r.text.isEmpty()) b.runs << r, r.text.clear(); if (o.thing) b.runs << o; }
                else if (c == QChar(0x0b)) r.text += QChar(0x2028);
                else if (c.unicode() >= 0x20 || c == u'\t') r.text += c;
            }
            if (!r.text.isEmpty()) b.runs << r;
            i = e;
        }
        out << b;
        from = to + 1;
    }
    return out;
}

// ── tables ─────────────────────────────────────────────────────

QString IwaCell::said() const
{
    const QLocale here;
    const Msg f = format ? *format : Msg();
    const int kind_ = f.whole(1), places = f.whole(2, 253);
    const auto number = [&](double v) {
        QLocale l = here;
        if (!f.flag(5)) l.setNumberOptions(QLocale::OmitGroupSeparator);
        return places >= 30 ? l.toString(v, 'g', 12) : l.toString(v, 'f', places);
    };
    switch (kind) {
    case Empty: return {};
    case Number: return kind_ == 258 ? number(n * 100) + u'%' : kind_ == 257 ? number(n) + u' ' + f.str(3).left(8) : number(n);
    case Text: { if (rich.isEmpty()) return plain; QStringList t; for (const IwaBlock &b : rich) t << b.text(); return t.join(u'\n'); }
    case Date: { const QDateTime d = QDateTime(QDate(2001, 1, 1), QTime(0, 0), QTimeZone::utc()).addMSecs(qint64(qBound(-1e11, n, 1e11) * 1000)); return d.time() == QTime(0, 0) ? here.toString(d.date(), QLocale::ShortFormat) : here.toString(d, QLocale::ShortFormat); }
    case Bool: return n ? s("✓") : s("—");
    case Time: { const qint64 k = qint64(qBound(-1e11, std::abs(n), 1e11)); return (n < 0 ? s("-") : QString()) + s("%1:%2:%3").arg(k / 3600).arg(k / 60 % 60, 2, 10, QLatin1Char('0')).arg(k % 60, 2, 10, QLatin1Char('0')); }
    case Error: return s("#ERROR!");
    }
    return {};
}

QVector<IwaBlock> IwaCell::words() const
{
    if (kind == Empty || !rich.isEmpty()) return rich;
    QVector<IwaBlock> out;
    for (const QString &line : said().split(u'\n')) {
        IwaBlock b;
        IwaRun r;
        if (p) b.p = *p, r.look = p->look;
        if (b.p.align == 4 && kind != Text && kind != Bool) b.p.align = 1;
        r.text = line;
        if (!line.isEmpty()) b.runs << r;
        out << b;
    }
    return out;
}

/** A number of 128 bits with ten as its base: 34 digits, and where the point is. */
double iwaDecimal(const uchar *b)
{
    const int exp = ((b[15] & 0x7f) << 7 | b[14] >> 1) - 0x1820;
    // No letter of text is that exact: as a text it gives the number that was typed.
    unsigned __int128 m = b[14] & 1;
    for (int i = 13; i >= 0; --i) m = m << 8 | b[i];
    if (!m) return 0;
    QByteArray digits;
    for (; m; m /= 10) digits.prepend(char('0' + int(m % 10)));
    const double v = (digits + 'e' + QByteArray::number(exp)).toDouble();
    return std::isfinite(v) ? b[15] & 0x80 ? -v : v : 0;
}

IwaTable Iwa::table(quint64 id, QString *why, bool inside) const
{
    IwaTable out;
    // 6007 is one in a text, and is the other with a word more.
    Msg info = get(id);
    const int kind = type(id);
    Msg model = info;
    if (kind == 6007) info = info.at(1);
    if (kind != 6001) model = get(info.ref(2));
    const Msg store = model.at(4);
    out.rows = int(qMin<quint64>(model.num(6), 1000000)), out.cols = int(qMin<quint64>(model.num(7), 1000));
    if (!store.there() || !out.rows || !out.cols) { *why = s("A table that cannot be read"); return out; }
    out.name = model.str(8).simplified(), out.named = model.flag(22);
    out.headRows = int(qMin<quint64>(model.num(9), quint64(out.rows))), out.headCols = int(qMin<quint64>(model.num(10), quint64(out.cols))), out.footRows = int(qMin<quint64>(model.num(11), quint64(out.rows)));

    // Its name in formulas is kept with what they depend on: 35 is the kind that says it.
    if (const Msg own = model.at(84).at(1); own.there()) {
        const auto name = [](const Msg &u) { return QByteArray::number(u.num(2), 16) + '-' + QByteArray::number(u.num(1), 16); };
        const QByteArray mine = name(own);
        for (const quint64 k : of(4008)) if (const Msg d = get(k); d.num(3) == 35 && name(d.at(1)) == mine) { out.key = name(d.at(12)); break; }
    }
    if (!inside) return out;

    // Lists that the cells name their text, format and looks in.
    const auto entries = [&](int field) {
        QHash<quint64, Msg> q;
        const Msg l = get(store.ref(field));
        for (const Msg &e : l.all(3)) q.insert(e.num(1), e);
        for (const quint64 part : l.refs(4)) for (const Msg &e : get(part).all(3)) q.insert(e.num(1), e);
        return q;
    };
    const QHash<quint64, Msg> words = entries(4), styles = entries(5), rich = entries(17), worked = entries(6);
    for (auto i = worked.cbegin(); i != worked.cend(); ++i) out.formulas.insert(i.key(), i->at(5));
    QHash<quint64, std::shared_ptr<const Msg>> formats;
    const QHash<quint64, Msg> written = entries(22);
    for (auto i = written.cbegin(); i != written.cend(); ++i) formats.insert(i.key(), std::make_shared<const Msg>(i->at(6)));

    const auto sizes = [&](const QVector<quint64> &buckets, double usual, int n, QVector<int> *hidden) {
        QVector<double> v(n, usual);
        for (const quint64 b : buckets) for (const Msg &h : get(b).all(2)) {
            const quint64 i = h.num(1);
            if (i >= quint64(n)) continue;
            if (const double k = h.real(2); k > 0) v[qsizetype(i)] = qMin(k, 5000.);
            if (h.num(3)) *hidden << int(i);
        }
        return v;
    };
    out.heights = sizes(store.at(1).refs(2), model.real(16, 20), out.rows, &out.hiddenRows);
    out.widths = sizes({store.ref(2)}, model.real(17, 98), out.cols, &out.hiddenCols);

    struct Dress { QColor fill; int anchor = 0; bool wrap = true, grounded = false; };
    QHash<quint64, Dress> dresses;
    QHash<quint64, std::shared_ptr<const IwaPara>> paras;
    const auto dress = [&](quint64 style) {
        auto i = dresses.find(style);
        if (i != dresses.end()) return *i;
        Dress d;
        const QVector<Msg> up = chain(style);
        for (auto m = up.crbegin(); m != up.crend(); ++m) {
            const Msg p = m->at(11);
            if (const Msg f = p.at(1); f.there()) { d.fill = color(f.at(1)), d.grounded = true; if (f.at(2).there() && !f.at(2).all(2).isEmpty()) d.fill = color(f.at(2).all(2).first().at(1)); }
            if (p.has(3)) d.wrap = p.flag(3);
            if (p.has(8)) d.anchor = qBound(0, p.whole(8), 2);
        }
        return *dresses.insert(style, d);
    };
    const auto para_ = [&](quint64 style) { auto i = paras.find(style); return i != paras.end() ? *i : *paras.insert(style, std::make_shared<const IwaPara>(para(style))); };
    // What a cell that says nothing looks like, by the part of the table it is in.
    const auto usual = [&](int r, int c, bool text) {
        const int part = r < out.headRows ? 1 : r >= out.rows - out.footRows ? 3 : c < out.headCols ? 2 : 0;
        static const int cell[] = {18, 19, 20, 21}, words_[] = {24, 25, 26, 27};
        return model.ref(text ? words_[part] : cell[part]);
    };

    const Msg tiles = store.at(3);
    const int tall = int(qBound<quint64>(1, tiles.num(2, 256), 65536));
    bool read = false, any = false;
    for (const Msg &t : tiles.all(1)) {
        const Msg tile = get(t.ref(2));
        for (const Msg &row : tile.all(5)) {
            const quint64 r64 = t.num(1) * quint64(tall) + row.num(1);
            if (r64 >= quint64(out.rows)) continue;
            const int r = int(r64);
            any |= row.num(2) > 0;
            const QByteArray buffer = row.bytes(6), offsets = row.bytes(7);
            const auto *b = reinterpret_cast<const uchar *>(buffer.constData());
            const int wide = row.flag(8) ? 4 : 1;
            for (int c = 0; c < out.cols && 2 * c + 2 <= offsets.size(); ++c) {
                const qint16 o = qFromLittleEndian<qint16>(offsets.constData() + 2 * c);
                if (o < 0) continue;
                qsizetype i = qsizetype(o) * wide;
                if (i + 12 > buffer.size() || b[i] != 5) continue;
                read = true;
                const int type_ = b[i + 1];
                const quint32 flags = qFromLittleEndian<quint32>(b + i + 8);
                i += 12;
                IwaCell cell;
                double exact = 0, real = 0, when = 0;
                bool ok = true;
                const auto need = [&](int k) { ok = ok && i + k <= buffer.size(); const qsizetype p = i; i += k; return ok ? b + p : nullptr; };
                const auto dbl = [&] { double v = 0; if (const uchar *p = need(8)) { const quint64 q = qFromLittleEndian<quint64>(p); std::memcpy(&v, &q, 8); } return std::isfinite(v) ? v : 0; };
                if (flags & 1) if (const uchar *p = need(16)) exact = iwaDecimal(p);
                if (flags & 2) real = dbl();
                if (flags & 4) when = dbl();
                quint32 k[17] = {};                 // from bit 3 on, each is a number of four bytes
                for (int q = 3; q < 20; ++q) if (flags & (1u << q)) if (const uchar *p = need(4)) k[q - 3] = qFromLittleEndian<quint32>(p);
                if (!ok) continue;
                const quint32 string = k[0], richly = k[1], looks = k[2], letters = k[3], formula = k[6];
                cell.formula = formula;
                static const int formatAt[] = {10, 11, 12, 13, 14, 15};     // number, money, date, time, text, yes or no
                int f = -1;
                switch (type_) {
                case 2: cell.kind = IwaCell::Number, cell.n = exact, f = 0; break;
                case 10: cell.kind = IwaCell::Number, cell.n = exact, f = 1; break;
                case 3: cell.kind = IwaCell::Text, cell.plain = words.value(string).str(3), f = 4; break;
                case 5: cell.kind = IwaCell::Date, cell.n = when, f = 2; break;
                case 6: cell.kind = IwaCell::Bool, cell.n = real > 0, f = 5; break;
                case 7: cell.kind = IwaCell::Time, cell.n = real, f = 3; break;
                case 8: cell.kind = IwaCell::Error; break;
                case 9: cell.kind = IwaCell::Text, cell.rich = text(get(rich.value(richly).ref(9)).ref(1)); break;
                }
                if (f >= 0) cell.format = formats.value(k[formatAt[f]]);
                const quint64 style = looks ? styles.value(looks).ref(4) : usual(r, c, false), para_id = letters ? styles.value(letters).ref(4) : usual(r, c, true);
                const Dress d = dress(style);
                cell.fill = d.fill, cell.anchor = quint8(d.anchor), cell.wrap = d.wrap;
                cell.p = para_(para_id);
                out.cells.insert(quint64(r) << 32 | quint32(c), cell);
                if (out.cells.size() > 5000000) { *why = s("There is more in it than can be opened here"); return out; }
            }
        }
    }
    if (any && !read) out.old = true;

    // The parts that stand out do so also where nothing is written.
    for (int r = 0; r < out.rows && out.cells.size() < 5000000; ++r) {
        const bool whole = r < out.headRows || r >= out.rows - out.footRows;
        for (int c = 0; c < (whole ? out.cols : out.headCols); ++c) {
            const quint64 key = quint64(r) << 32 | quint32(c);
            if (out.cells.contains(key)) continue;
            const Dress d = dress(usual(r, c, false));
            if (!d.grounded || !d.fill.isValid()) continue;
            IwaCell e;
            e.fill = d.fill, e.p = para_(usual(r, c, true));
            out.cells.insert(key, e);
        }
    }
    out.keepsHead = model.flag(12), out.usual = *para_(model.ref(24));

    const Msg lines = get(model.ref(49));
    static const int layers[4] = {4, 6, 5, 7};
    for (int side = 0; side < 4; ++side)
        for (const quint64 l : lines.refs(layers[side])) {
            const Msg layer = get(l);
            const quint64 on = layer.num(1);
            for (const Msg &run : layer.all(2)) {
                const IwaStroke k = stroke(run.at(3));
                const qint64 from = run.whole(1), to = from + qint64(qMin<quint64>(run.num(2), 1000000));
                for (qint64 i = qMax<qint64>(0, from); i < to && out.sides.size() < 1000000; ++i) {
                    const quint64 r = side & 1 ? on : quint64(i), c = side & 1 ? quint64(i) : on;
                    if (r >= quint64(out.rows) || c >= quint64(out.cols)) break;
                    out.sides[r << 32 | c].at[side] = k;
                }
            }
        }

    // Joined cells were a list, and later what a formula of their own says.
    const auto join = [&](qint64 r, qint64 c, qint64 down, qint64 across) {
        if (r >= 0 && c >= 0 && down > 0 && across > 0 && (down > 1 || across > 1) && r + down <= out.rows && c + across <= out.cols && out.joins.size() < 100000) out.joins << IwaTable::Join{int(r), int(c), int(down), int(across)};
    };
    for (const Msg &m : get(store.ref(13)).all(1)) {
        const quint32 o = quint32(m.at(1).num(1)), z = quint32(m.at(2).num(1));
        join(o & 0xffff, o >> 16, z & 0xffff, z >> 16);
    }
    if (out.joins.isEmpty())
        for (const Msg &m : model.at(47).at(2).all(3)) {
            const QVector<Msg> nodes = m.at(2).at(1).all(1);
            if (nodes.isEmpty()) continue;
            const Msg tract = nodes.first().at(40), c = tract.at(3), r = tract.at(4);
            if (!c.there() || !r.there()) continue;
            const qint64 r1 = qint64(r.num(1)), c1 = qint64(c.num(1));
            join(r1, c1, qint64(r.num(2, quint64(r1))) - r1 + 1, qint64(c.num(2, quint64(c1))) - c1 + 1);
        }
    return out;
}
