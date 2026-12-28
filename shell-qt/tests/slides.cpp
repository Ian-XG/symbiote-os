// The tests of Slides: what is made comes back from the file as it was, files
// made to do harm do none, and everything can be undone.
#include "../src/office/Deck.h"
#include "../src/office/DeckPaint.h"
#include "../src/office/Zip.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QRandomGenerator>
#include <QTemporaryDir>

using namespace deck;

static int wrong = 0;
#define OK(...) do { if (!(__VA_ARGS__)) { ++wrong; qWarning("line %d: %s", __LINE__, #__VA_ARGS__); } } while (0)

static QByteArray png(int w, int h, QColor c)
{
    QImage im(w, h, QImage::Format_RGB32);
    im.fill(c);
    QPainter p(&im);
    p.fillRect(0, 0, w / 2, h / 2, Qt::white);
    p.end();
    QByteArray b;
    QBuffer f(&b);
    f.open(QIODevice::WriteOnly);
    im.save(&f, "png");
    return b;
}
static const Slide &at(const State &s, int i) { return *s.slides[i]; }
static const Element &last(const Deck &d) { return at(d.state(), d.current()).elements.last(); }

/** How far two pictures are apart, 0 to 255. */
static double apart(const QImage &a, const QImage &b)
{
    if (a.size() != b.size())
        return 255;
    qint64 sum = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            sum += qAbs(qRed(p) - qRed(q)) + qAbs(qGreen(p) - qGreen(q)) + qAbs(qBlue(p) - qBlue(q));
        }
    return double(sum) / 3 / (a.width() * a.height());
}

/** A deck with some of everything. */
static void fill(Deck &d, const QString &dir, const QString &theme)
{
    d.start(theme);
    d.addSlide(1);
    for (const Element &e : at(d.state(), 1).elements)
        if (roleKind(e.role) == QLatin1String("title")) {
            d.select({e.id});
            d.write(e.id);
            d.type(QStringLiteral("Ünïcode & <tags>"));
            d.stopWriting();
            break;
        }
    d.addText();
    d.type(QStringLiteral("One\nTwo\nThree"));
    d.set(QStringLiteral("marks"), 1);
    d.set(QStringLiteral("level"), 1);
    d.stopWriting();
    d.set(QStringLiteral("bold"), true);
    d.set(QStringLiteral("size"), 31);
    d.set(QStringLiteral("ink"), QStringLiteral("#c81e5a"));
    d.addSlide(9);
    for (const char *g : {"rect", "roundRect", "ellipse", "star5", "line", "rightArrow", "cloud"})
        d.addShape(QString::fromLatin1(g));
    d.set(QStringLiteral("fill"), QStringLiteral("t:6"));
    d.set(QStringLiteral("fill2"), QStringLiteral("#ff8800"));
    d.set(QStringLiteral("shadow"), true);
    d.set(QStringLiteral("opacity"), .5);
    d.set(QStringLiteral("angle"), 30);
    d.setSlide(QStringLiteral("transition"), QStringLiteral("push"));
    d.setSlide(QStringLiteral("ms"), 700);
    d.setNotes(QStringLiteral("Say this\nand that"));
    d.addSlide(9);
    d.addTable(3, 4);
    d.type(QStringLiteral("cell"));
    d.stopWriting();
    QFile f(dir + QStringLiteral("/a.png"));
    OK(f.open(QIODevice::WriteOnly) && f.write(png(400, 300, Qt::darkGreen)) > 0);
    f.close();
    OK(d.addPicture(f.fileName()).isEmpty());
    d.set(QStringLiteral("alt"), QStringLiteral("Green"));
    d.set(QStringLiteral("radius"), 20);
    d.setSlide(QStringLiteral("transition"), QStringLiteral("morph"));
    for (const char *k : {"columns", "bars", "lines", "area", "pie", "ring", "scatter"}) {
        d.addSlide(9);
        d.addChart(QString::fromLatin1(k));
        d.setChartCell(1, 1, QStringLiteral("42.5"));
    }
    d.hideSlides(true);
    d.addSlide(9);
    d.addShape(QStringLiteral("rect"));
    d.addShape(QStringLiteral("ellipse"));
    d.selectAll();
    d.group();
    d.setSlide(QStringLiteral("ground"), QStringLiteral("#203040"));
}

static void there_and_back(const QString &dir)
{
    Deck a;
    fill(a, dir, QStringLiteral("mist"));
    const QString path = dir + QStringLiteral("/a.pptx");
    OK(a.save(path, true).isEmpty());
    Deck b;
    OK(b.load(path).isEmpty());
    OK(b.losses().isEmpty());
    const State &s = a.state(), &t = b.state();
    OK(s.slides.size() == t.slides.size());
    OK(s.size == t.size);
    OK(t.masters.size() == 1 && t.masters[0]->layouts.size() == s.masters[0]->layouts.size() && t.masters[0]->colours == s.masters[0]->colours);
    for (int i = 0; i < qMin(s.slides.size(), t.slides.size()); ++i) {
        const Slide &x = at(s, i), &y = at(t, i);
        OK(x.elements.size() == y.elements.size());
        OK(x.hidden == y.hidden && x.notes == y.notes && x.grounded == y.grounded && x.layout == y.layout);
        OK(x.transition.kind == y.transition.kind && (x.transition.kind == Transition::Cut || x.transition.ms == y.transition.ms));
        for (int k = 0; k < qMin(x.elements.size(), y.elements.size()); ++k) {
            const Element &e = x.elements[k], &f = y.elements[k];
            OK(e.kind == f.kind && e.geom == f.geom && e.role == f.role && e.alt == f.alt);
            OK(e.words.plain() == f.words.plain());
            OK(e.placed != f.placed || !e.placed || (QLineF(e.box.topLeft(), f.box.topLeft()).length() < .1 && qAbs(e.angle - f.angle) < .1));
            OK(!e.chart == !f.chart && (!e.chart || (e.chart->kind == f.chart->kind && (e.chart->kind == Chart::Scatter || e.chart->cats == f.chart->cats) && e.chart->series.size() == f.chart->series.size() && f.chart->series[0].values[0] == 42.5)));
            OK(!e.table == !f.table && (!e.table || (e.table->rows == f.table->rows && e.table->cells.size() == f.table->cells.size())));
            OK(e.parts.size() == f.parts.size());
        }
        OK(apart(paintImage(s, i, 320), paintImage(t, i, 320)) < 1.5);
    }
    // Written again it is still the same.
    OK(b.save(dir + QStringLiteral("/b.pptx"), true).isEmpty());
    Deck c;
    OK(c.load(dir + QStringLiteral("/b.pptx")).isEmpty() && c.count() == a.count());
    OK(apart(paintImage(t, 2, 320), paintImage(c.state(), 2, 320)) < .5);
    // And for others.
    OK(a.exportTo(dir + QStringLiteral("/a.pdf")).isEmpty() && a.exportTo(dir + QStringLiteral("/a1.png")).isEmpty());
    QFile pdf(dir + QStringLiteral("/a.pdf"));
    OK(pdf.open(QIODevice::ReadOnly) && pdf.read(5) == "%PDF-");
    OK(QImage(dir + QStringLiteral("/a1.png")).width() == 1920);
}

static void themes_and_layouts()
{
    for (const ThemeInfo &t : themes()) {
        State s = begin(t.key, {960, 540});
        const int n = s.masters[0]->layouts.size();
        OK(n == 10);
        // A deck belongs to whoever makes it: nothing of ours is drawn on it.
        for (const Layout &l : s.masters[0]->layouts)
            for (const Element &e : l.elements)
                OK(!e.name.contains(QLatin1String("spider"), Qt::CaseInsensitive));
        for (int i = 0; i < n; ++i)
            s.slides << fromLayout(s, 0, i);
        QString why;
        State back;
        OK(readPptx(writePptx(s, QStringLiteral("pptx"), &why), &back).isEmpty() && why.isEmpty());
        OK(back.slides.size() == s.slides.size());
        for (int i = 1; i < qMin(4, back.slides.size()); ++i)
            OK(apart(paintImage(s, i, 160), paintImage(back, i, 160)) < 2);
    }
}

static void letters_and_grounds(const QString &dir)
{
    Deck d;
    d.start(QStringLiteral("paper"));
    d.addSlide(2);
    const quint64 was = d.state().masters[0]->stamp;
    d.setFonts(QStringLiteral("EB Garamond"), QString());
    OK(d.state().masters[0]->headFont == QLatin1String("EB Garamond") && d.state().masters[0]->bodyFont == QLatin1String("Inter"));
    OK(d.state().masters[0]->stamp != was);
    // The theme itself is as it was: another deck begins with its own letters.
    OK(makeTheme(QStringLiteral("paper"), d.state().size)->headFont == QLatin1String("Inter Light"));
    d.setSlide(QStringLiteral("ground"), QStringLiteral("blend:45:#ffffff:#204060"), true);
    for (int i = 0; i < 2; ++i) {
        const Fill &g = at(d.state(), i).ground;
        OK(at(d.state(), i).grounded && g.kind == Fill::Gradient && g.stops.size() == 2 && g.angle == 45);
    }
    OK(d.slideInfo().value(QStringLiteral("groundIs")) == QLatin1String("blend:45:#ffffff:#204060"));
    OK(d.save(dir + QStringLiteral("/f.pptx"), true).isEmpty());
    Deck b;
    OK(b.load(dir + QStringLiteral("/f.pptx")).isEmpty());
    OK(b.state().masters[0]->headFont == QLatin1String("EB Garamond") && at(b.state(), 0).ground.kind == Fill::Gradient);
    OK(apart(paintImage(d.state(), 0, 320), paintImage(b.state(), 0, 320)) < 1.5);
    // What makes no sense is no ground, and nothing breaks.
    for (const char *k : {"blend", "blend:", "blend:x:y", "blend:nan:#fff:#000", "blend:45:#ffffff", "blend:1e99:#fff:#000"}) {
        d.setSlide(QStringLiteral("ground"), QString::fromLatin1(k));
        paintImage(d.state(), 0, 64);
    }
    d.setSlide(QStringLiteral("ground"), QString());
    d.undo(); d.undo();
    d.setFonts(QString(), QString());
}

static void words()
{
    Deck d;
    d.start(QStringLiteral("plain"));
    d.addSlide(9);
    d.addText();
    d.type(QStringLiteral("Hello world"));
    OK(last(d).words.plain() == QLatin1String("Hello world"));
    d.stopWriting();
    d.set(QStringLiteral("italic"), true);
    OK(last(d).words.paras[0].runs[0].look.italic);
    d.set(QStringLiteral("align"), 2);
    OK(last(d).words.paras[0].stance.align == Stance::ToRight);
    OK(d.findNext(QStringLiteral("WORLD"), false) == 1);
    OK(d.replaceAll(QStringLiteral("world"), QStringLiteral("there")) == 1);
    OK(last(d).words.plain() == QLatin1String("Hello there"));
    // Every letter back again, and forward.
    int n = 0;
    while (d.canUndo() && n++ < 500)
        d.undo();
    OK(!d.modified() || d.count() == 1);
    OK(d.count() == 1);
    while (d.canRedo())
        d.redo();
    OK(d.count() == 2 && last(d).words.plain() == QLatin1String("Hello there"));
}

static void slides()
{
    Deck d;
    d.start(QStringLiteral("paper"));
    for (int i = 0; i < 4; ++i)
        d.addSlide(1);
    const quint64 second = at(d.state(), 1).uid;
    d.pick(1, 0);
    d.moveSlides(5);
    OK(at(d.state(), 4).uid == second);
    d.pick(0, 0);
    d.pick(2, 2);
    d.removeSlides();
    OK(d.count() == 2);
    d.undo();
    OK(d.count() == 5);
    d.pick(0, 0);
    d.pick(4, 2);
    d.removeSlides();
    OK(d.count() >= 1);                     // there is always one
    d.undo();
    d.pick(3, 0);
    d.hideSlides(true);
    OK(d.beyond(2, 1) == 4 && d.beyond(4, 1) == -1);
    d.duplicateSlides();
    OK(d.count() == 6);
    const QSet<quint64> all = [&] { QSet<quint64> u; for (const SlideP &s : d.state().slides) u << s->uid; return u; }();
    OK(all.size() == 6);
    d.setTheme(QStringLiteral("ink"));
    d.setSlideSize(720, 540);
    OK(d.slideWidth() == 720);
}

/** Files that are broken, or were made to do harm: they may be refused or
    read in part, but in time and without falling over. */
static void hostile(const QString &dir)
{
    State s;
    OK(!readPptx(QByteArray(), &s).isEmpty());
    OK(!readPptx(QByteArray("PK\3\4 not at all"), &s).isEmpty());
    Deck small;                             // without big pictures, for it is read often
    fill(small, dir, QStringLiteral("plain"));
    QFile f(dir + QStringLiteral("/h.pptx"));
    OK(small.save(f.fileName(), true).isEmpty() && f.open(QIODevice::ReadOnly));
    const QByteArray good = f.readAll();
    f.close();
    for (int cut : {1, 100, int(good.size() / 2), int(good.size() - 30)})
        readPptx(good.left(cut), &s);

    Zip zip;
    OK(zip.open(f.fileName()).isEmpty());
    QList<Zip::Part> parts;
    for (const QString &n : zip.names())
        parts << Zip::Part{n, zip.file(n)};
    const auto with = [&](const QString &name, const QByteArray &bytes) {
        QList<Zip::Part> p = parts;
        for (Zip::Part &x : p)
            if (x.name == name)
                x.bytes = bytes;
        return Zip::pack(p);
    };
    const auto swapped = [&](const QString &name, const char *from, const QByteArray &to) {
        QByteArray b = zip.file(name);
        OK(b.contains(from));
        return with(name, b.replace(from, to));
    };
    QElapsedTimer t;
    t.start();
    const auto paint = [&](const QByteArray &b) {
        State r;
        if (readPptx(b, &r).isEmpty())
            for (int i = 0; i < qMin(3, r.slides.size()); ++i)
                paintImage(r, i, 64);
    };
    const QString one = QStringLiteral("ppt/slides/slide3.xml"), grid = QStringLiteral("ppt/slides/slide4.xml");
    OK(zip.has(one) && zip.has(grid));
    // Nested without end, named without end, and things that name themselves.
    paint(with(one, QByteArray("<p:sld>") + QByteArray("<p:grpSp>").repeated(200000)));
    paint(with(one, "<!DOCTYPE a [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;&a;&a;&a;&a;&a;\">]><p:sld>&b;</p:sld>"));
    paint(with(one, QByteArray()));
    // Very many pieces in one line, and in a box they have to shrink into.
    const QByteArray piece = "<a:r><a:rPr><a:hlinkClick r:id=\"\" action=\"ppaction://hlinkshowjump?jump=nextslide\"/></a:rPr><a:t>ab </a:t></a:r>";
    QByteArray shape = zip.file(one);
    OK(shape.contains("<p:sp>") && shape.contains("</p:spTree>"));
    shape.replace("</p:spTree>", "<p:sp><p:nvSpPr><p:cNvPr id=\"99\" name=\"x\"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr><p:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"900000\" cy=\"900000\"/></a:xfrm></p:spPr>"
                                  "<p:txBody><a:bodyPr><a:normAutofit/></a:bodyPr><a:p>" + piece.repeated(60000) + "</a:p></p:txBody></p:sp></p:spTree>");
    {
        QElapsedTimer took;
        took.start();
        paint(with(one, shape));
        OK(took.elapsed() < 15000);
    }
    // Numbers that are none, or too many.
    for (const char *n : {"-1", "0", "99999999999999999999", "nan", "2147483647", "-2147483648", "x"}) {
        paint(swapped(one, "<a:ext cx=\"", QByteArray("<a:ext cx=\"") + n + "\" x=\""));
        paint(swapped(one, "<a:off x=\"", QByteArray("<a:off x=\"") + n + "\" z=\""));
        paint(swapped(grid, "<a:gridCol w=\"", QByteArray("<a:gridCol w=\"") + n + "\" z=\""));
        paint(swapped(grid, "<a:tc>", QByteArray("<a:tc gridSpan=\"") + n + "\" rowSpan=\"" + n + "\">"));
        paint(swapped(QStringLiteral("ppt/presentation.xml"), "<p:sldSz cx=\"", QByteArray("<p:sldSz cx=\"") + n + "\" z=\""));
        for (const char *c : {"ppt/charts/chart1.xml", "ppt/charts/chart5.xml"})
            paint(swapped(QString::fromLatin1(c), "<c:v>42.5", QByteArray("<c:v>") + n));
    }
    // A way out of the file is no way.
    for (const char *n : {"_rels/.rels", "ppt/_rels/presentation.xml.rels", "ppt/slides/_rels/slide4.xml.rels", "ppt/slides/_rels/slide5.xml.rels"})
        paint(swapped(QString::fromLatin1(n), "Target=\"", "Target=\"../../../../../../etc/"));
    // Letters changed at random, always the same ones.
    QRandomGenerator dice(7);
    for (int i = 0; i < 60; ++i) {
        const Zip::Part &p = parts[dice.bounded(int(parts.size()))];
        QByteArray b = p.bytes;
        if (b.isEmpty())
            continue;
        for (int k = 0; k < 6; ++k)
            b[dice.bounded(int(b.size()))] = "<>\"/ 09-&aZ\0"[dice.bounded(12)];
        if (dice.bounded(3) == 0)
            b.truncate(dice.bounded(int(b.size())));
        paint(with(p.name, b));
    }
    OK(t.elapsed() < 60000);                // under the sanitizers; else a tenth of it
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir dir;
    OK(dir.isValid());
    words();
    slides();
    there_and_back(dir.path());
    themes_and_layouts();
    letters_and_grounds(dir.path());
    hostile(dir.path());
    qInfo("Slides: %s", wrong ? "NOT all right" : "all right");
    return wrong ? 1 : 0;
}
