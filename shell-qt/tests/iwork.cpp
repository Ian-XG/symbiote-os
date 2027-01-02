// Documents of Pages, Numbers and Keynote, made here piece by piece: they open
// with what is in them, and a broken one is refused or read in part.
#include "../src/office/DeckPaint.h"
#include "../src/office/Iwa.h"
#include "../src/office/Paper.h"
#include "../src/office/SheetXlsx.h"
#include "../src/office/Zip.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTextTable>
#include <QtEndian>

#include <cstring>

static int bad = 0, tried = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++tried;
    if (got == want) return;
    ++bad;
    qWarning("WRONG %s: \"%s\" and not \"%s\"", what, qPrintable(got), qPrintable(want));
}
static void yes(bool b, const char *what) { ++tried; if (!b) { ++bad; qWarning("WRONG %s", what); } }
static void put(const QString &path, const QByteArray &b) { QFile f(path); if (!f.open(QFile::WriteOnly) || f.write(b) != b.size()) qFatal("cannot write %s", qPrintable(path)); }

static QByteArray varint(quint64 v) { QByteArray b; do { b += char((v & 0x7f) | (v > 0x7f ? 0x80 : 0)); v >>= 7; } while (v); return b; }
/** A message: fields with a number each. */
struct M
{
    QByteArray b;
    M &n(int id, quint64 v) { b += varint(quint64(id) << 3) + varint(v); return *this; }
    M &f(int id, float v) { char c[4]; std::memcpy(c, &v, 4); b += varint(quint64(id) << 3 | 5) + QByteArray(c, 4); return *this; }
    M &d(int id, double v) { char c[8]; std::memcpy(c, &v, 8); b += varint(quint64(id) << 3 | 1) + QByteArray(c, 8); return *this; }
    M &w(int id, quint32 v) { char c[4]; std::memcpy(c, &v, 4); b += varint(quint64(id) << 3 | 5) + QByteArray(c, 4); return *this; }
    M &s(int id, const QByteArray &v) { b += varint(quint64(id) << 3 | 2) + varint(quint64(v.size())) + v; return *this; }
    M &m(int id, const M &v) { return s(id, v.b); }
    M &r(int id, quint64 v) { return m(id, M().n(1, v)); }
};
static M point(float x, float y) { return M().f(1, x).f(2, y); }
static M colour(float r, float g, float b) { return M().n(1, 1).f(3, r).f(4, g).f(5, b).f(6, 1); }
static M named(const char *name, quint64 parent = 0) { M m; m.s(1, name); if (parent) m.r(3, parent); return m; }

struct Doc
{
    struct One { int type; QByteArray b; };
    QMap<quint64, One> all;
    QList<Zip::Part> data;
    void add(quint64 id, int type, const M &m) { all[id] = {type, m.b}; }
    QByteArray part() const
    {
        QByteArray plain;
        for (auto i = all.cbegin(); i != all.cend(); ++i) {
            const M head = M().n(1, i.key()).m(2, M().n(1, quint64(i->type)).n(3, quint64(i->b.size())));
            plain += varint(quint64(head.b.size())) + head.b + i->b;
        }
        QByteArray out;
        for (qsizetype k = 0; k < plain.size(); k += 60000) {
            const QByteArray piece = plain.mid(k, 60000);
            // As it is, and then the same again by pointing back to it.
            QByteArray in = varint(quint64(piece.size())) + char(61 << 2) + char((piece.size() - 1) & 0xff) + char((piece.size() - 1) >> 8) + piece;
            out += char(0) + QByteArray(1, char(in.size() & 0xff)) + char(in.size() >> 8 & 0xff) + char(in.size() >> 16 & 0xff) + in;
        }
        return out;
    }
    QByteArray file() const { return Zip::pack(QList<Zip::Part>{{"Index/Document.iwa", part()}} + data); }
};

// ── Numbers ────────────────────────────────────────────────────

struct Cells
{
    QMap<int, QMap<int, QByteArray>> rows;
    void at(int r, int c, int type, quint32 flags, const QByteArray &data) { QByteArray b(12, '\0'); b[0] = 5, b[1] = char(type); qToLittleEndian(flags, b.data() + 8); rows[r][c] = b + data; }
    static QByteArray u32(quint32 v) { QByteArray b(4, '\0'); qToLittleEndian(v, b.data()); return b; }
    static QByteArray dbl(double v) { QByteArray b(8, '\0'); std::memcpy(b.data(), &v, 8); return b; }
    /** digits × 10^exp */
    static QByteArray dec(qint64 digits, int exp)
    {
        QByteArray b(16, '\0');
        qToLittleEndian(quint64(qAbs(digits)), b.data());
        const int e = exp + 0x1820;
        b[14] = char(e << 1), b[15] = char((e >> 7 & 0x7f) | (digits < 0 ? 0x80 : 0));
        return b;
    }
    void number(int r, int c, qint64 digits, int exp, quint32 formula = 0, quint32 format = 0)
    { at(r, c, 2, 1 | (formula ? 0x200 : 0) | (format ? 0x2000 : 0), dec(digits, exp) + (formula ? u32(formula) : QByteArray()) + (format ? u32(format) : QByteArray())); }
    void text(int r, int c, quint32 id, quint32 formula = 0) { at(r, c, 3, 8 | (formula ? 0x200 : 0), u32(id) + (formula ? u32(formula) : QByteArray())); }
    M tile() const
    {
        M t;
        for (auto r = rows.cbegin(); r != rows.cend(); ++r) {
            QByteArray all, where;
            for (int c = 0; c <= r->lastKey(); ++c) {
                QByteArray o(2, '\0');
                qToLittleEndian(qint16(r->contains(c) ? all.size() : -1), o.data());
                where += o, all += r->value(c);
            }
            t.m(5, M().n(1, quint64(r.key())).n(2, quint64(r->size())).s(6, all).s(7, where));
        }
        return t;
    }
};
static M node(int type) { return M().n(1, quint64(type)); }
static M formula(const QList<M> &nodes) { M a; for (const M &n : nodes) a.m(1, n); return M().m(1, a); }
static quint64 zig(qint64 v) { return quint64(v) << 1 ^ quint64(v >> 63); }
static M cellAt(int r, int c) { return node(36).m(26, M().n(1, zig(c))).m(27, M().n(1, zig(r))); }
static M call(int f, int n) { return node(16).n(2, quint64(f)).n(3, quint64(n)); }
static M whole(qint64 v) { return node(17).d(4, double(v)).n(42, quint64(v)).n(43, 0x3040000000000000ull); }

static Doc sums()
{
    Doc d;
    d.add(1, 1, M().r(1, 10).r(1, 11));
    d.add(10, 2, M().s(1, "Home").r(2, 20).r(2, 30).r(2, 99));
    d.add(11, 2, M().s(1, "It's [2]").r(2, 40));
    d.add(99, Iwa::Chart, M());
    d.add(50, 2022, M().m(1, named("Body")).m(11, M().f(3, 10).s(5, "HelveticaNeue")).m(12, M().n(1, 4)));
    d.add(51, 2022, M().m(1, named("Loud", 50)).m(11, M().n(1, 1).f(3, 14).m(7, colour(1, 0, 0))).m(12, M().n(1, 2)));
    d.add(60, 6004, M().m(1, named("Filled")).m(11, M().m(1, M().m(1, colour(1, 1, 0))).n(8, 1)));
    d.add(61, 6005, M().m(3, M().n(1, 1).r(4, 60)).m(3, M().n(1, 2).r(4, 51)));
    d.add(62, 6005, M().m(3, M().n(1, 1).s(3, "Café")).m(3, M().n(1, 2).s(3, "yes")).m(3, M().n(1, 3).s(3, "kept")));
    d.add(63, 6005, M().m(3, M().n(1, 1).m(6, M().n(1, 257).n(2, 2).s(3, "EUR").n(5, 1))).m(3, M().n(1, 2).m(6, M().n(1, 261).s(14, "EEEE, d 'de' MMMM"))));
    const auto table = [&](quint64 id, const char *name, int rows, int cols, int foot, const Cells &cells, const M &formulas, M more = {}) {
        d.add(id, Iwa::Table, M().m(1, M().m(1, M().m(1, point(0, 0)).m(2, point(100, 100)))).r(2, id + 1));
        M store;
        store.m(1, M().r(2, id + 5)).r(2, id + 6).m(3, M().m(1, M().n(1, 0).r(2, id + 2)).n(2, 256)).r(4, 62).r(5, 61).r(6, id + 3).r(22, 63);
        more.m(4, store).n(6, quint64(rows)).n(7, quint64(cols)).s(8, name).n(9, 1).n(10, 0).n(11, quint64(foot)).n(12, 1).d(16, 20).d(17, 75).r(18, 64).r(24, 50).r(25, 50).r(27, 50).m(84, M().m(1, M().n(1, id).n(2, 7)));
        d.add(id + 1, 6001, more);
        d.add(id + 2, 6002, cells.tile());
        d.add(id + 3, 6005, formulas);
        d.add(id + 4, 4008, M().m(1, M().n(1, id).n(2, 7)).n(3, 35).m(12, M().n(1, id << 32 | 5).n(2, 3)));
        d.add(id + 5, 6006, M().m(2, M().n(1, 1).f(2, 30)));
        d.add(id + 6, 6006, M().m(2, M().n(1, 0).f(2, 150)).m(2, M().n(1, 2).f(2, 0).n(3, 1)));
    };
    Cells a;
    a.at(1, 0, 3, 8 | 0x20 | 0x40, Cells::u32(1) + Cells::u32(1) + Cells::u32(2));
    a.number(1, 1, 1000, -2), a.number(2, 1, 25, -1), a.number(3, 1, -5, 0), a.at(1, 2, 10, 1 | 0x4000, Cells::dec(123456, -2) + Cells::u32(1));
    a.at(2, 2, 5, 4 | 0x8000, Cells::dbl(730944000) + Cells::u32(2)), a.at(3, 2, 6, 2, Cells::dbl(1));
    a.number(4, 1, 75, -1, 1), a.text(4, 0, 2, 2), a.number(4, 2, 99, 0, 3), a.number(4, 3, 5, 0, 4), a.at(1, 3, 7, 2 | 0x200, Cells::dbl(93784) + Cells::u32(5)), a.number(2, 3, 1, 0, 6);
    M f;
    // =SUM(B), which has no heads or feet in it; =IF(B2>5,"yes","no"); one that gave something else there; one that is not known here; a time; one that is another each day.
    f.m(3, M().n(1, 1).m(5, formula({node(67).m(40, M().m(1, M().n(1, 0)).m(4, M().n(1, 0x7fffffff))), call(168, 1)})));
    f.m(3, M().n(1, 2).m(5, formula({cellAt(-3, 1), whole(5), node(7), node(34), node(19).s(6, "yes"), node(35), node(19).s(6, "no"), call(62, 3)})));
    f.m(3, M().n(1, 3).m(5, formula({whole(1), whole(2), node(1)})));
    f.m(3, M().n(1, 4).m(5, formula({node(55), whole(2)})));
    f.m(3, M().n(1, 5).m(5, formula({whole(0), whole(1), whole(2), whole(3), whole(4), call(212, 5)})));
    f.m(3, M().n(1, 6).m(5, formula({call(154, 0)})));
    // Joined cells, as a formula of their own says them.
    const M joined = M().m(2, M().m(3, M().n(1, 1).m(2, formula({node(67).m(40, M().m(3, M().n(1, 2).n(2, 3)).m(4, M().n(1, 0)))}))));
    table(20, "Costs", 5, 4, 1, a, f, M().m(47, joined));
    Cells b;
    b.number(1, 0, 15, 0, 1), b.number(1, 1, 10, 0, 2), b.text(2, 0, 3);
    M g;
    // =Costs::B5×2, and =SUM(Costs::$B$2:B3)-2.5
    const M there = M().m(1, M().n(2, 5).n(3, 20).n(4, 3).n(5, 0));
    g.m(3, M().n(1, 1).m(5, formula({cellAt(3, 1).m(28, there), whole(2), node(3)})));
    g.m(3, M().n(1, 2).m(5, formula({node(67).m(28, there).m(33, M().n(1, 1).n(2, 1)).m(40, M().m(1, M().n(1, 0)).m(2, M().n(1, 1)).m(3, M().n(1, 1)).m(4, M().n(1, 1))), call(168, 1), whole(5), whole(2), node(4), node(2)})));
    table(30, "Other", 3, 2, 0, b, g);
    Cells c;
    c.text(0, 0, 1);
    table(40, "Only", 2, 2, 0, c, M());
    return d;
}

static void trySums(const QString &path)
{
    SheetCore b;
    QStringList lost;
    is(readNumbers(path, b, &lost), "", "a workbook opens");
    if (b.sheets.size() != 3) { is(QString::number(b.sheets.size()), "3", "each table is a sheet"); return; }
    is(b.sheets[0]->meta.name + '|' + b.sheets[1]->meta.name + '|' + b.sheets[2]->meta.name, "Home - Costs|Home - Other|It's 2", "what the sheets are called");
    const auto at = [&](int s, int r, int c) { const Cell *x = b.sheets[size_t(s)]->at(r, c); return x ? b.typed(*b.sheets[size_t(s)], r, c) : QString(); };
    const auto seen = [&](int s, int r, int c) { const Cell *x = b.sheets[size_t(s)]->at(r, c); return x ? show(x->value(), b.style(b.styleAt(*b.sheets[size_t(s)], r, c)).format) : QString(); };
    is(at(0, 1, 0) + '|' + at(0, 1, 1) + '|' + at(0, 2, 1) + '|' + at(0, 3, 1), "Café|10|2.5|-5", "words and numbers");
    is(seen(0, 1, 2) + '|' + seen(0, 2, 2) + '|' + seen(0, 3, 2) + '|' + seen(0, 1, 3), "1,234.56 €|Friday, 1 de March|TRUE|26:03:04", "money, a date, yes or no, and a time");
    const Style &y = b.style(b.styleAt(*b.sheets[0], 1, 0));
    is(QString("%1 %2 %3 %4 %5").arg(y.fill, 0, 16).arg(y.ink, 0, 16).arg(y.bold).arg(y.size).arg(y.h), "ffffff00 ffff0000 1 14 2", "how a cell looks");
    is(b.font + ' ' + QString::number(b.size), "Helvetica Neue 10", "and the others");
    is(at(0, 4, 1), "=SUM(B$2:B$4)", "a whole column, without heads and feet");
    is(at(0, 4, 0), "=IF(B2>5,\"yes\",\"no\")", "a formula with words in it");
    is(at(0, 4, 2), "99", "one that gives something else here stays as it was");
    is(at(0, 4, 3), "5", "and so does one that is not known");
    is(at(0, 1, 3).left(20), "=((0)*7+(1)+(2)/24+(", "a length of time");
    is(at(0, 2, 3), "=TODAY()", "one that is another each day");
    is(at(1, 1, 0) + ' ' + seen(1, 1, 0), "='Home - Costs'!B5*2 15", "one that looks into another table");
    is(at(1, 1, 1) + ' ' + seen(1, 1, 1), "=SUM('Home - Costs'!$B$2:B3)-5/2 10", "and a block of it");
    const Meta &m = b.sheets[0]->meta;
    is(QString("%1 %2 %3 %4 %5").arg(m.widths.value(0)).arg(m.heights.value(1)).arg(m.freezeRows).arg(m.hiddenCols.size()).arg(m.merges.size()), "200 40 1 1 1", "how wide and high, what stays, what is hidden, what is joined");
    yes(lost.contains("Charts") && lost.size() == 2, qPrintable("what is said to be lost: " + lost.join(u'|')));
}

// ── Keynote ────────────────────────────────────────────────────

static QByteArray picture(int w, int h) { QImage i(w, h, QImage::Format_RGB32); i.fill(Qt::red); QByteArray b; QBuffer f(&b); f.open(QBuffer::WriteOnly); i.save(&f, "PNG"); return b; }
static M place(float x, float y, float w, float h, float angle = 0) { return M().m(1, M().m(1, point(x, y)).m(2, point(w, h)).n(3, 3).f(4, angle)); }
static M box(float w, float h)
{
    M p;
    const float at[4][2] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
    for (int i = 0; i < 4; ++i) p.m(1, M().n(1, i ? 2 : 1).m(2, point(at[i][0], at[i][1])));
    p.m(1, M().n(1, 5));
    return M().m(5, M().m(2, point(w, h)).m(3, p));
}
static M says(const QByteArray &t, quint64 style, quint64 list = 0, int kind = 3)
{
    M m;
    m.n(1, quint64(kind)).s(3, t).m(5, M().m(1, M().n(1, 0).r(2, style)));
    if (list) m.m(7, M().m(1, M().n(1, 0).r(2, list)));
    return m;
}

static Doc talk()
{
    Doc d;
    d.add(1, 1, M().r(2, 2));
    d.add(2, 2, M().m(3, M().r(2, 3).r(2, 4)).m(4, point(1920, 1080)));
    d.add(3, 4, M().r(2, 5)), d.add(4, 4, M().r(2, 6).n(4, 1));
    d.add(9, 9, M().m(1, named("dark")).m(11, M().m(1, M().m(1, colour(0, 0, 0))).n(4, 1).n(5, 1).n(6, 1)));
    d.add(7, 5, M().s(10, "Title & Bullets").r(1, 9).r(5, 70).r(6, 71).r(7, 70).r(7, 71).r(7, 72));
    d.add(5, 5, M().r(1, 9).r(5, 20).r(6, 21).r(20, 22).r(17, 7).r(42, 30).r(42, 20).r(42, 21).r(42, 22).r(42, 31).r(42, 32).r(42, 33).r(42, 36).r(42, 34).r(42, 80).r(27, 40).r(2, 1).m(4, M().m(2, M().m(8, M().s(2, "apple:dissolve")))));
    d.add(6, 5, M().r(17, 7).r(7, 35));
    d.add(50, 2022, M().m(1, named("Title")).m(11, M().n(1, 1).f(3, 80).s(5, "Georgia-Bold").m(7, colour(1, 1, 1))).m(12, M().n(1, 2)));
    d.add(51, 2022, M().m(1, named("Body")).m(11, M().f(3, 40).m(7, colour(1, 1, 1))).m(12, M().n(1, 0).f(21, 12)));
    d.add(52, 2023, M().m(1, named("Bullet")).n(11, 2).n(11, 2).f(12, 30).f(12, 30).f(13, 0).f(13, 40).s(16, "•").s(16, "–"));
    d.add(53, 2021, M().m(1, named("Mark")).m(11, M().n(2, 1).n(11, 1).n(10, 1)));
    d.add(54, 2025, M().m(1, M().m(1, named("box")).m(11, M().m(1, M().m(1, colour(0, 0, 1))).m(2, M().m(1, colour(1, 0, 0)).f(2, 3)).f(3, 0.5f).m(4, M().f(2, 315).f(3, 6).n(4, 8).n(6, 1)))).m(11, M().n(1, 1).n(2, 1).m(6, M().f(1, 9).f(2, 8).f(3, 7).f(4, 6))));
    d.add(55, 2032, M().s(2, "https://example.com/x"));
    const auto holder = [&](quint64 id, const M &geometry, quint64 text, int kind) { d.add(id, 7, M().m(1, M().m(1, M().m(1, geometry).r(2, 54).m(3, box(100, 50))).r(4, text)).n(2, quint64(kind))); };
    holder(70, place(100, 50, 1700, 200), 77, 2), holder(71, place(100, 300, 1700, 700), 78, 3);
    d.add(77, 2001, says("", 50)), d.add(78, 2001, says("", 51, 52));
    d.add(72, Iwa::Shape, M().m(1, M().m(1, place(0, 1000, 1920, 80)).r(2, 54).m(3, box(10, 10))));
    holder(20, place(100, 50, 1700, 200), 23, 2), holder(21, place(100, 300, 1700, 700), 24, 3), holder(22, place(1800, 1000, 60, 40), 25, 1);
    d.add(23, 2001, says("Hello ñ", 50));
    M list = says("One\nTwo is here\nlink", 51, 52);
    list.m(6, M().m(1, M().n(1, 0).n(2, 0)).m(1, M().n(1, 4).n(2, 1)).m(1, M().n(1, 16).n(2, 0)));
    list.m(8, M().m(1, M().n(1, 4).r(2, 53)).m(1, M().n(1, 7))).m(11, M().m(1, M().n(1, 16).r(2, 55)));
    d.add(24, 2001, list);
    d.add(25, 2001, says("\xEF\xBF\xBC", 51).m(9, M().m(1, M().n(1, 0).r(2, 26)))), d.add(26, 22, M());
    // A turned picture of which a part shows, a line with an arrow, a group and a table.
    d.add(30, Iwa::Image, M().m(1, place(200, 200, 400, 200)).r(11, 900).r(5, 37)), d.add(37, Iwa::Shape + 995, M().m(1, place(100, 50, 200, 100)));
    d.data << Zip::Part{"Data/red-1.png", picture(40, 20)};
    d.add(999, 11006, M().m(4, M().n(1, 900).s(3, "red.png").s(4, "red-1.png")).m(4, M().n(1, 901).s(4, "../../etc/passwd")));
    d.add(31, Iwa::Shape, M().m(1, M().m(1, place(300, 400, 200, 100)).r(2, 54).m(3, M().m(5, M().m(2, point(200, 100)).m(3, M().m(1, M().n(1, 1).m(2, point(0, 100))).m(1, M().n(1, 2).m(2, point(200, 0)))))).m(4, M().s(5, "filled arrow"))));
    d.add(32, Iwa::Group, M().m(1, place(1000, 500, 300, 300)).r(2, 38).r(2, 39).r(2, 32));
    d.add(38, Iwa::Shape, M().m(1, M().m(1, place(10, 20, 100, 100, 30)).r(2, 54).m(3, M().m(4, M().n(1, 0).f(2, 25).m(3, point(100, 100)))))), d.add(39, Iwa::Shape, M().m(1, M().m(1, place(150, 150, 100, 100)).r(2, 54).m(3, M().m(3, M().n(1, 100).m(2, point(5, 0.4f)).m(3, point(100, 100))))));
    Doc n = sums();
    for (const quint64 id : {34, 21 + 1000}) Q_UNUSED(id)
    for (auto i = n.all.cbegin(); i != n.all.cend(); ++i) if (i.key() >= 60 && i.key() < 64) d.all[i.key() + 1000] = *i;
    d.add(34, Iwa::Table, M().m(1, place(50, 800, 150, 60)).r(2, 1001));
    Cells c;
    c.text(0, 0, 1), c.number(1, 1, 42, 0);
    d.add(1001, 6001, M().m(4, M().m(1, M()).m(3, M().m(1, M().n(1, 0).r(2, 1002)).n(2, 256)).r(4, 1062).r(13, 1003)).n(6, 2).n(7, 2).n(9, 1).d(16, 30).d(17, 75).r(24, 51));
    d.add(1002, 6002, c.tile()), d.add(1003, 6144, M().m(1, M().m(1, M().w(1, 0)).m(2, M().w(1, 2u << 16 | 1))));
    d.add(33, Iwa::Movie, M().m(1, place(900, 100, 100, 100)).r(15, 900)), d.add(36, Iwa::Chart, M());
    d.add(35, Iwa::Shape, M().m(1, M().m(1, place(1, 2, 300, 0)).r(2, 54).m(3, box(300, 40))).r(4, 41).n(6, 1)), d.add(41, 2001, says("on the second", 51));
    d.add(40, 15, M().r(1, 42)), d.add(42, 2001, says("Say this\nand that", 51, 0, 4));
    return d;
}

static void tryTalk(const QString &path)
{
    deck::State s;
    QStringList lost;
    is(deck::readKey(path, &s, &lost), "", "a talk opens");
    if (s.slides.size() != 2 || s.masters.size() != 1) { is(QString::number(s.slides.size()), "2", "slides"); return; }
    const deck::Slide &a = *s.slides[0], &b = *s.slides[1];
    is(QString("%1x%2 %3%4").arg(s.size.width()).arg(s.size.height()).arg(a.hidden).arg(b.hidden), "1920x1080 01", "its size, and a slide that is skipped");
    is(a.notes, "Say this\nand that", "the notes");
    yes(a.transition.kind == deck::Transition::Fade, "how it comes in");
    const deck::Layout &l = s.masters[0]->layouts.value(a.layout);
    is(QString("%1 %2 %3 %4").arg(l.name, l.type).arg(l.elements.size()).arg(l.ground.ink.rgb, 0, 16), "Title & Bullets obj 3 ff000000", "its layout");
    QHash<QString, const deck::Element *> by;
    for (const deck::Element &e : a.elements) by.insert(!e.role.isEmpty() ? e.role : e.kind == deck::Element::Picture ? (by.contains("picture") ? "film" : "picture") : e.kind == deck::Element::Group ? "group" : e.kind == deck::Element::Grid ? "grid" : e.geom, &e);
    for (const char *k : {"title", "body", "sldNum", "picture", "film", "group", "grid", "line"}) { yes(by.contains(k), k); if (!by.contains(k)) return; }
    const deck::Element &t = *by["title"];
    const deck::Look &k = t.words.paras[0].runs[0].look;
    is(QString("%1|%2|%3|%4|%5").arg(t.words.plain(), k.font).arg(k.size).arg(k.bold).arg(t.words.paras[0].stance.align), QString::fromUtf8("Hello ñ|Georgia|80|1|1"), "the title");
    is(QString("%1 %2 %3 %4 %5").arg(t.fill.ink.rgb, 0, 16).arg(t.line.width).arg(t.opacity).arg(t.words.l).arg(t.words.anchor), "ff0000ff 3 0.5 9 1", "its box");
    yes(t.shadow.on && t.geom == "rect" && t.words.fit == deck::Words::Shrink, "and how it is drawn");
    const deck::Words &w = by["body"]->words;
    is(QString::number(w.paras.size()), "3", "lines of a list");
    if (w.paras.size() == 3) {
        is(QString("%1 %2 %3 %4").arg(w.paras[1].level).arg(w.paras[1].stance.sign).arg(w.paras[1].stance.left).arg(w.paras[1].stance.indent), QString::fromUtf8("1 – 70 -30"), "one that is deeper");
        is(QString("%1%2%3 %4").arg(w.paras[1].runs[0].text).arg(w.paras[1].runs[0].look.italic).arg(w.paras[1].runs[0].look.under).arg(w.paras[1].runs.value(1).look.italic), "Two11 0", "letters that look other");
        is(w.paras[2].runs[0].look.link, "https://example.com/x", "a link");
    }
    is(by["sldNum"]->words.paras[0].runs[0].field, "slidenum", "the number of the slide");
    const deck::Element &p = *by["picture"];
    is(QString("%1 %2 %3 %4 | %5 %6 %7 %8").arg(p.box.x()).arg(p.box.y()).arg(p.box.width()).arg(p.box.height()).arg(p.crop.x()).arg(p.crop.y()).arg(p.crop.width()).arg(p.crop.height()), "300 250 200 100 | 0.25 0.25 0.5 0.5", "the part of a picture that shows");
    const deck::Element &q = *by["line"];
    yes(q.flipV && !q.flipH && q.box == QRectF(300, 400, 200, 100) && q.line.tail == deck::Line::Triangle && q.line.head == deck::Line::Plain, "a line with an arrow at its end");
    const deck::Element &g = *by["group"];
    is(QString::number(g.parts.size()), "2", "what is in a group");
    if (g.parts.size() == 2) {
        yes(g.parts[0].box.topLeft() == QPointF(1010, 520) && g.parts[0].geom == "roundRect" && qRound(g.parts[0].knob("adj", 0)) == 25000 && qRound(g.parts[0].angle) == 330, "a round box, turned, where it is on the slide");
        is(g.parts[1].geom, "star5", "a star");
    }
    const deck::Table &m = *by["grid"]->table;
    is(QString("%1 %2 %3 %4 %5").arg(m.rows.size()).arg(m.cols.size()).arg(m.at(0, 0).words.plain()).arg(m.at(1, 1).words.plain()).arg(m.at(0, 0).across), QString::fromUtf8("2 2 Café 42 2"), "a table");
    yes(!b.elements.isEmpty() && b.elements[0].box.height() > 30, "a box that does not say how high it is");
    yes(lost.contains("Charts") && lost.size() == 4, qPrintable("what is said to be lost: " + lost.join(u'|')));
    QString why;
    yes(!deck::writePptx(s, "pptx", &why).isEmpty(), "and can be kept as .pptx");
}

// ── Pages ──────────────────────────────────────────────────────

static Doc letter()
{
    Doc d = talk();
    for (const quint64 id : {1, 2, 3, 4, 5, 6, 7}) d.all.remove(id);
    d.add(100, 10000, M().r(4, 101).f(30, 595).f(31, 842).f(32, 60).f(33, 50).f(34, 70).f(35, 40));
    d.add(110, 2022, M().m(1, M().s(1, "Título").s(2, "paragraph-style-title")).m(11, M().n(1, 1).f(3, 28)));
    d.add(111, 2022, M().m(1, named("Heading 2")).m(11, M().f(3, 18)).m(12, M().n(14, 1)));
    d.add(112, 2023, M().m(1, named("Numbered")).n(11, 3).f(12, 20).f(13, 5).n(15, 11));
    M t;
    t.n(1, 0).s(3, "The name\nSome words, more\nfirst\nsecond\n\xEF\xBF\xBC\nsee \xEF\xBF\xBC this\nNext page");
    t.m(5, M().m(1, M().n(1, 0).r(2, 110)).m(1, M().n(1, 9).r(2, 51)).m(1, M().n(1, 26)).m(1, M().n(1, 52).r(2, 111)));
    t.m(7, M().m(1, M().n(1, 26).r(2, 112)).m(1, M().n(1, 32)).m(1, M().n(1, 39).r(2, 113))).m(8, M().m(1, M().n(1, 14).r(2, 53)).m(1, M().n(1, 19)));
    t.m(9, M().m(1, M().n(1, 39).r(2, 120)).m(1, M().n(1, 45).r(2, 121)));
    d.add(113, 2023, M().m(1, named("None")).n(11, 0));
    d.add(101, 2001, t);
    d.add(120, 2003, M().r(1, 122)), d.add(122, 6007, M().m(1, M().m(1, place(0, 0, 100, 50)).r(2, 1001)));
    d.add(121, 2003, M().r(1, 30));
    d.add(130, 10010, M().m(2, M().r(1, 35)));
    return d;
}

static void tryLetter(const QString &path)
{
    Paper p;
    is(p.load(path), "", "a document opens");
    QStringList lines;
    int pictures = 0, tables = 0;
    QString marks;
    for (QTextBlock b = p.doc()->begin(); b.isValid(); b = b.next()) {
        const bool inside = QTextCursor(b).currentTable();
        if (!inside) lines << b.text().remove(QChar(0xfffc));
        marks += inside ? 't' : b.blockFormat().intProperty(Prop::List) > 0 ? 'l' : b.blockFormat().pageBreakPolicy() != QTextFormat::PageBreak_Auto ? 'n' : '-';
        for (auto i = b.begin(); !i.atEnd(); ++i) pictures += i.fragment().charFormat().isImageFormat();
    }
    for (QTextFrame *f : p.doc()->rootFrame()->childFrames())
        if (auto *k = qobject_cast<QTextTable *>(f)) { ++tables; is(QString("%1 %2 %3 ").arg(k->rows()).arg(k->columns()).arg(k->cellAt(0, 0).columnSpan()) + k->cellAt(1, 1).firstCursorPosition().block().text(), "2 2 2 42", "its table"); }
    is(lines.join(u'|'), "The name|Some words, more|first|second|see  this|Next page|on the second", "its words, and after them what stands on a page");
    is(marks, "--llttt-n-", "lists, the table and where a page begins");
    is(QString("%1 %2").arg(pictures).arg(tables), "1 1", "a picture in a line, and a table");
    const auto style = [&](int n) { return p.doc()->findBlockByNumber(n).blockFormat().stringProperty(Prop::Style); };
    is(style(0), "Title", "a title, in whatever language");
    const Section &s = p.model()->s.sections[0];
    is(QString("%1 %2 %3 %4 %5 %6").arg(s.paper.width()).arg(s.paper.height()).arg(s.margins.left()).arg(s.margins.right()).arg(s.margins.top()).arg(s.margins.bottom()), "595 842 60 50 70 40", "its paper");
}

static void open(const QString &path, const QString &kind)
{
    if (kind == "numbers") { SheetCore b; QStringList l; readNumbers(path, b, &l); }
    else if (kind == "pages") { Paper p; p.load(path); }
    else {
        deck::State s;
        QStringList lost;
        if (!deck::readKey(path, &s, &lost).isEmpty()) return;
        QImage im(64, 36, QImage::Format_RGB32);
        QPainter q(&im);
        q.scale(64 / s.size.width(), 36 / s.size.height());
        for (int i = 0; i < qMin(3, int(s.slides.size())); ++i) deck::paintSlide(q, {s, i});
    }
}

int main(int c, char **v)
{
    QGuiApplication app(c, v);
    QTemporaryDir dir;
    const int seed = qEnvironmentVariableIntValue("SEED"), times = seed ? 4000 : 250;
    const struct { const char *kind; Doc doc; void (*look)(const QString &); } all[] = {{"numbers", sums(), trySums}, {"key", talk(), tryTalk}, {"pages", letter(), tryLetter}};
    for (const auto &k : all) {
        const QString kind = k.kind, path = dir.filePath("whole." + kind);
        if (const QString only = qEnvironmentVariable("ONLY"); !only.isEmpty() && only != kind) continue;
        put(path, k.doc.file());
        yes(Iwa::is(path), "it is known for what it is");
        k.look(path);
        // On a Mac it may be a folder with the same in it, packed once more.
        const QString folder = dir.filePath("folder." + kind);
        QDir().mkpath(folder + "/Data");
        put(folder + "/Index.zip", Zip::pack({{"Index/Document.iwa", k.doc.part()}}));
        for (const Zip::Part &p : k.doc.data) put(folder + '/' + p.name, p.bytes);
        k.look(folder);
        QRandomGenerator any(seed + 9);
        QElapsedTimer t;
        t.start();
        const QString hurt = dir.filePath("hurt." + kind);
        for (int i = 0; i < times; ++i) {
            Doc d = k.doc;
            QByteArray b;
            if (i % 8 == 7) {
                b = d.file();
                for (int j = 0; j < 6; ++j) b[any.bounded(int(b.size()))] = char(any.bounded(256));
            } else {
                const QList<quint64> ids = d.all.keys();
                for (int j = 0; j <= i % 8; ++j) {
                    QByteArray &x = d.all[ids[any.bounded(int(ids.size()))]].b;
                    if (x.isEmpty()) continue;
                    const int at = any.bounded(int(x.size()));
                    switch (any.bounded(5)) {
                    case 0: x[at] = char(any.bounded(256)); break;
                    case 1: x[at] = char(x[at] ^ (1 << any.bounded(8))); break;
                    case 2: x[at] = char(ids[any.bounded(int(ids.size()))]); break;     // names another thing
                    case 3: x.truncate(at); break;
                    case 4: for (int q = 0; q < 8 && at + q < x.size(); ++q) x[at + q] = char(0xff); break;
                    }
                }
                b = d.file();
            }
            if (seed) put(QStringLiteral("/dev/shm/iwork-last%1.").arg(seed) + kind, b);
            put(hurt, b);
            open(hurt, kind);
        }
        yes(t.elapsed() < (seed ? 3000000 : 60000), "and in time");
        qInfo("%s: %d broken ones in %lld ms", qPrintable(kind), times, t.elapsed());
    }
    const auto says_ = [&](const QList<Zip::Part> &parts) { const QString p = dir.filePath("no.numbers"); put(p, Zip::pack(parts)); SheetCore b; QStringList l; return readNumbers(p, b, &l); };
    yes(says_({{".iwph", "x"}, {"Index/Document.iwa", sums().part()}}).contains("password"), "one with a password says so");
    yes(says_({{"index.xml", "<x/>"}}).contains("2013"), "and one of long ago");
    yes(!says_({{"Index/Document.iwa", "nonsense"}}).isEmpty(), "and one that is nothing");
    // What is large only once unpacked.
    QByteArray bomb = varint(1ull << 40) + QByteArray(100, '\xfe');
    bomb.prepend(QByteArray::fromHex("00") + char(bomb.size()) + QByteArray(2, '\0'));
    yes(!says_({{"Index/Document.iwa", bomb}}).isEmpty(), "and one that is made to fill the memory");
    qInfo("Documents of a Mac: %d of %d right", tried - bad, tried);
    return bad ? 1 : 0;
}
