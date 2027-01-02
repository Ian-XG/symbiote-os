// Files of older and of other programs: they open with what is in them, and a
// broken one, or one made to do harm, is refused or read in part.
#include "../src/office/DeckPaint.h"
#include "../src/office/Paper.h"
#include "../src/office/SheetXlsx.h"
#include "../src/office/Zip.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTextTable>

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

static void sums(const QString &path)
{
    SheetCore b;
    QStringList lost;
    is(path.endsWith("xls") ? readXls(path, b, &lost) : readOds(path, b, &lost), "", "a book opens");
    if (b.sheets.empty()) return;
    const SheetData &s = *b.sheets[0];
    const auto at = [&](int r, int c) { const Cell *x = s.at(r, c); return x ? b.typed(s, r, c) : QString(); };
    is(QString::number(b.sheets.size()), "3", "its sheets");
    is(QString("%1|%2|%3|%4").arg(at(0, 0), at(1, 1), at(1, 2), at(3, 3)), "Name|1234.5|2024-02-29|33.3333333333333%", "values");
    is(at(8, 0), "two\nlines", "words in two lines");
    is(b.style(b.styleAt(s, 1, 1)).format.section(u';', 0, 0).remove(u'"'), "#,##0.00 kr", "how a number is written");
    is(QString::number(b.style(b.styleAt(s, 0, 0)).fill, 16) + QString::number(b.style(b.styleAt(s, 0, 0)).bold), "ffffcc001", "how a cell looks");
    is(QString::number(s.meta.merges.size()) + QString::number(s.meta.links.size()) + QString::number(s.meta.filter.on), "111", "joined cells, links and the filter");
    if (b.sheets.size() < 2) return;
    b.recalc(true);
    const SheetData &f = *b.sheets[1];
    const auto both = [&](int r) { const Cell *x = f.at(r, 0); return x ? b.typed(f, r, 0) + u' ' + show(x->value(), {}) : QString(); };
    is(f.meta.name, QString::fromUtf8("Formulas é"), "the name of a sheet");
    is(both(0), "=SUM(Data!B2:B5) 1221.5", "a formula");
    is(both(1), "=Data!$B2+Data!B$3*2^-1 1224.5", "one with fixed places");
    is(both(3), "=VLOOKUP(\"Ana\",Data!$A$1:$E$5,2,FALSE) 1234.5", "one that looks up");
    is(both(8), "=AVERAGE(1,2,{3,4;5,6}) 3.5", "one with a list in it");
    is(both(20), "=Rate*2 2469", "one with a name");
    is(both(22), "=SUMIFS(Data!B2:B5,Data!A2:A5,\"Ana\") 1234.5", "a later function");
}

static void talk(const QString &path, const QString &what)
{
    deck::State s;
    QStringList lost;
    is(what == "ppt" ? deck::readPpt(path, &s, &lost) : deck::readOdp(path, &s, &lost), "", "a talk opens");
    if (s.slides.isEmpty()) return;
    is(QString::number(s.slides.size()), "1", "slides");
    is(QString::number(s.size.width() / s.size.height(), 'f', 2), "1.78", "the shape of a slide");
    QStringList words;
    int groups = 0, tables = 0, drawn = 0, turned = 0;
    for (const deck::Element &e : s.slides[0]->elements) {
        groups += e.kind == deck::Element::Group && e.parts.size() == 2;
        tables += e.kind == deck::Element::Grid || (e.kind == deck::Element::Group && e.parts.size() > 4);
        drawn += !e.strokes.isEmpty();
        turned += qRound(e.angle) == 330;
        if (!e.words.empty()) words << e.words.plain();
    }
    is(QString::number(turned), "1", "one is turned");
    is(QString::number(groups) + QString::number(tables) + QString::number(drawn), "111", "a group, a table and one drawn by hand");
    const QString all = words.join(u'|');
    yes(all.contains("By hand") && all.contains("One") && all.contains("Three") && all.contains("turned") && all.contains("At the foot"), qPrintable("its words: " + all));
    QString why;
    yes(!deck::writePptx(s, "pptx", &why).isEmpty(), "and can be kept as .pptx");
}

static void letter(const QString &path)
{
    Paper p;
    is(p.load(path), "", "a document opens");
    const QString t = p.doc()->toPlainText();
    for (const char *w : {"Title of it", "Plain, bold italic red 20 mono ñandú 日本 — “quotes”", "List Bullet 2 item", "r0c0", "after\twith tab", "next page x2", "see this link"})
        yes(t.contains(QString::fromUtf8(w)), w);
    yes(!t.contains("HYPERLINK"), "nothing of what makes a link is among the words");
    int tables = 0, pictures = 0, links = 0, heads = 0, lists = 0, broken = 0;
    const auto frames = p.doc()->rootFrame()->childFrames();
    for (QTextFrame *f : frames)
        if (auto *k = qobject_cast<QTextTable *>(f)) { ++tables; is(QString("%1 %2 %3 %4").arg(k->rows()).arg(k->columns()).arg(k->cellAt(0, 0).columnSpan()).arg(k->cellAt(1, 2).rowSpan()), "3 3 2 2", "its table"); }
    for (QTextBlock b = p.doc()->begin(); b.isValid(); b = b.next()) {
        heads += p.model()->outlineOf(b) >= 0, lists += b.blockFormat().intProperty(Prop::List) > 0, broken += b.blockFormat().pageBreakPolicy() != QTextFormat::PageBreak_Auto;
        for (auto i = b.begin(); !i.atEnd(); ++i) pictures += i.fragment().charFormat().isImageFormat(), links += i.fragment().charFormat().anchorHref() == "https://example.com/x";
    }
    is(QString("%1 %2 %3 %4 %5 %6").arg(tables).arg(pictures).arg(links).arg(heads).arg(lists).arg(broken), "1 1 1 2 5 1", "tables, pictures, links, headings, lists and new pages");
    is(QString::number(p.model()->s.sections[0].paper.width(), 'f', 0), "595", "its paper");
}

static void open(const QString &path, const QString &kind)
{
    if (kind == "xls" || kind == "ods") { SheetCore b; QStringList l; kind == "xls" ? readXls(path, b, &l) : readOds(path, b, &l); }
    else if (kind == "doc") { Paper p; p.load(path); }
    else {
        deck::State s;
        QStringList lost;
        if (!(kind == "ppt" ? deck::readPpt(path, &s, &lost) : deck::readOdp(path, &s, &lost)).isEmpty()) return;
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
    Zip all;
    is(all.open(qEnvironmentVariable("SYMBIOTE_OLDER")), "", "the files to try");
    const int seed = qEnvironmentVariableIntValue("SEED"), times = seed ? 1500 : 60;
    for (const QString &n : all.names()) {
        if (const QString only = qEnvironmentVariable("ONLY"); !only.isEmpty() && !n.endsWith(only)) continue;
        const QString path = dir.filePath(n), kind = n.section(u'.', -1);
        const QByteArray b = all.file(n);
        put(path, b);
        if (n.startsWith("sums")) sums(path);
        else if (n.startsWith("talk")) talk(path, kind);
        else letter(path);
        // Broken: bytes that are others, or that are not there.
        QRandomGenerator any(seed + 5);
        QList<Zip::Part> parts;
        if (Zip z; kind.startsWith(u'o') && z.open(path).isEmpty()) for (const QString &p : z.names()) parts << Zip::Part{p, z.file(p)};
        QElapsedTimer t;
        t.start();
        const QString hurt = dir.filePath("hurt." + kind);
        for (int i = 0; i < times; ++i) {
            QByteArray h = b;
            if (parts.isEmpty()) {
                if (i % 6 == 0) h.truncate(any.bounded(int(h.size())));
                else for (int k = 0; k < 12; ++k) {
                    // Most of them where the lengths and places are.
                    const int at = any.bounded(k % 3 ? int(h.size()) : 4096);
                    const int what = any.bounded(4);
                    for (int j = 0; j < (what == 3 ? 4 : 1) && at + j < h.size(); ++j) h[at + j] = what == 0 ? char(any.bounded(256)) : what == 1 ? char(h[at] ^ (1 << any.bounded(8))) : char(what == 2 ? 0 : 0xff);
                }
            } else {
                QList<Zip::Part> now = parts;
                for (int k = 0; k < 6; ++k) {
                    QByteArray &x = now[any.bounded(int(now.size()))].bytes;
                    if (x.isEmpty()) continue;
                    const int at = any.bounded(int(x.size())), digit = int(x.indexOf("=\"", at));
                    if (k % 3 == 0) x.remove(at, any.bounded(200));
                    else if (k % 3 == 1) x[at] = char(any.bounded(256));
                    else if (digit > 0) x.insert(digit + 2, any.bounded(2) ? "999999999" : "-7");
                }
                h = Zip::pack(now);
            }
            if (seed) put(QStringLiteral("/dev/shm/older-last%1.").arg(seed) + kind, h);
            put(hurt, h);
            open(hurt, kind);
        }
        yes(t.elapsed() < (seed ? 3000000 : 60000), "and in time");
        qInfo("%s: %d broken ones in %lld ms", qPrintable(n), times, t.elapsed());
    }
    qInfo("Older files: %d of %d right", tried - bad, tried);
    return bad ? 1 : 0;
}
