// The reader without a window: documents made here, marked, filled in, saved and opened again.
#include "../src/apps/Drafts.h"
#include "../src/daily/Reader.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}
static void yes(bool b, const char *what) { is(b ? "yes" : "no", "yes", what); }
static bool until(const std::function<bool()> &f, int ms = 15000)
{
    QElapsedTimer t;
    for (t.start(); t.elapsed() < ms;) { if (f()) return true; QCoreApplication::processEvents(QEventLoop::AllEvents, 20); }
    return f();
}
static QString state(const Reader &r) { return r.property("state").toString(); }

/** A form written by hand: a box for words, one to tick, two to choose from, a list. */
static void form(const QString &to)
{
    const QList<QByteArray> o{
        "<</Type/Catalog/Pages 2 0 R/AcroForm<</Fields[5 0 R 6 0 R 9 0 R 10 0 R]/DA(/Helv 12 Tf 0 g)/DR<</Font<</Helv 4 0 R>>>>/NeedAppearances true>>>>",
        "<</Type/Pages/Count 1/Kids[3 0 R]>>",
        "<</Type/Page/Parent 2 0 R/MediaBox[0 0 400 400]/Resources<</Font<</Helv 4 0 R>>>>/Annots[5 0 R 6 0 R 7 0 R 8 0 R 10 0 R]>>",
        "<</Type/Font/Subtype/Type1/BaseFont/Helvetica/Encoding/WinAnsiEncoding>>",
        "<</Type/Annot/Subtype/Widget/FT/Tx/T(name)/TU(Your name)/Rect[50 300 250 320]/P 3 0 R/F 4/DA(/Helv 12 Tf 0 g)/MaxLen 40>>",
        "<</Type/Annot/Subtype/Widget/FT/Btn/T(agree)/Rect[50 260 66 276]/P 3 0 R/F 4/V/Off/AS/Off/MK<</CA(4)>>/AP<</N<</Yes 11 0 R/Off 11 0 R>>>>>>",
        "<</Type/Annot/Subtype/Widget/Parent 9 0 R/Rect[50 220 66 236]/P 3 0 R/F 4/AS/S/AP<</N<</S 11 0 R/Off 11 0 R>>>>>>",
        "<</Type/Annot/Subtype/Widget/Parent 9 0 R/Rect[90 220 106 236]/P 3 0 R/F 4/AS/Off/AP<</N<</L 11 0 R/Off 11 0 R>>>>>>",
        "<</FT/Btn/Ff 49152/T(size)/V/S/Kids[7 0 R 8 0 R]>>",
        "<</Type/Annot/Subtype/Widget/FT/Ch/Ff 131072/T(colour)/Opt[(Black)(White)(Red)]/V(Black)/Rect[50 180 150 200]/P 3 0 R/F 4/DA(/Helv 12 Tf 0 g)>>",
        "<</Type/XObject/Subtype/Form/BBox[0 0 16 16]/Length 0>>\nstream\n\nendstream"};
    QByteArray b = "%PDF-1.6\n", table = "xref\n0 " + QByteArray::number(o.size() + 1) + "\n0000000000 65535 f \n";
    for (int i = 0; i < o.size(); ++i) { table += QByteArray::number(b.size()).rightJustified(10, '0') + " 00000 n \n"; b += QByteArray::number(i + 1) + " 0 obj\n" + o[i] + "\nendobj\n"; }
    const QByteArray at = QByteArray::number(b.size());
    b += table + "trailer\n<</Size " + QByteArray::number(o.size() + 1) + "/Root 1 0 R>>\nstartxref\n" + at + "\n%%EOF\n";
    QFile f(to); if (!f.open(QIODevice::WriteOnly)) abort(); f.write(b);
}
static QString value(Reader &r, const QString &kind, int nth = 0) { for (const auto &f : r.fields(0)) if (f.kind == kind && !nth--) return f.value; return "?"; }
static int idOf(Reader &r, const QString &kind, int nth = 0) { for (const auto &f : r.fields(0)) if (f.kind == kind && !nth--) return f.id; return -1; }

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir t;
    const QString book = t.filePath("book.pdf");
    {
        QPdfWriter w(book);
        w.setTitle("A book");
        QPainter p(&w);
        QFont f("Helvetica"); f.setPointSize(12); p.setFont(f);
        for (int i = 0; i < 12; ++i) {
            if (i) w.newPage();
            p.drawText(QPointF(200, 800), QString("Page %1 has words").arg(i + 1));
            p.drawText(QPointF(200, 1200), i == 2 || i == 7 ? "Here is an Árbol" : "Nothing else");
        }
    }
    {   // open, read, search
        Reader r;
        r.open(book);
        is(state(r), "open", "a book opens"); is(QString::number(r.count()), "12", "all its pages");
        QString words; for (const auto &l : r.letters(0)) words += l.text + (l.line ? "|" : l.space ? " " : "");
        is(words, "Page 1 has words|Nothing else|", "its words in their order");
        r.setWanted("arbol");
        yes(until([&] { return !r.property("searching").toBool(); }), "the search ends");
        is(QString::number(r.found()), "2", "without the accent, and whatever the case");
        if (r.found() == 2) is(QString("%1 %2").arg(r.hits()[0].page).arg(r.hits()[1].page), "2 7", "on those pages");
        r.step(1); is(r.property("hit").toString(), "1", "the next"); r.step(1); is(r.property("hit").toString(), "0", "and round again");
        r.setWanted("else here"); until([&] { return !r.property("searching").toBool(); }); is(QString::number(r.found()), "0", "pages are not run together");

        // drawn in the other thread, and the last that was asked for is what comes
        QObject who; int n = 0; QSize size;
        r.draw(&who, 0, {1, 3, {}, false, 0}, 1, [&](const QImage &, const Reader::Ask &) { ++n; });
        r.draw(&who, 0, {1, 1, {}, false, 0}, 1, [&](const QImage &i, const Reader::Ask &) { ++n; size = i.size(); });
        yes(until([&] { return n > 0; }), "a page is drawn"); until([&] { return size.isValid(); });
        is(QString("%1 %2").arg(size.width()).arg(size.height()), QString("%1 %2").arg(qRound(r.size(1).width())).arg(qRound(r.size(1).height())), "as large as it was asked for");
        n = 0; r.draw(&who, 1, {1, 1, QRect(10, 10, 50, 40), true, 90}, 1, [&](const QImage &i, const Reader::Ask &) { ++n; size = i.size(); }); until([&] { return n > 0; });
        is(QString("%1 %2").arg(size.width()).arg(size.height()), "40 50", "a part of it, turned");

        // marks
        Pdf::Mark m; m.kind = "highlight"; m.colour = Qt::yellow; m.boxes = Reader::lines(r.letters(0), 0, 6);
        is(QString::number(m.boxes.size()), "1", "letters of a line are one box");
        yes(r.mark(0, m), "marked"); yes(r.modified(), "which is a change");
        Pdf::Mark note; note.kind = "note"; note.text = "Añade esto"; note.boxes << QRectF(100, 100, 20, 20); yes(r.mark(0, note), "a note");
        Pdf::Mark pen; pen.kind = "ink"; pen.colour = Qt::blue; pen.lines << QVector<QPointF>{{50, 50}, {80, 90}, {120, 60}}; yes(r.mark(1, pen), "the pen");
        Pdf::Mark text; text.kind = "text"; text.text = "Señor"; text.colour = Qt::black; text.width = 14; text.boxes << QRectF(100, 300, 120, 24); yes(r.mark(1, text), "words on the page");
        is(QString::number(r.undo()), "1", "undone"); is(QString::number(r.marks(1).size()), "1", "only the last one");
        r.unmark(0, r.marks(0).value(0).name); is(QString::number(r.marks(0).size()), "1", "taken off"); r.undo(); is(QString::number(r.marks(0).size()), "2", "and put back");
        const QString out = t.filePath("marked.pdf");
        is(r.save(out), "", "saved under another name"); yes(!r.modified(), "and then nothing is left to save");
        Reader again; again.open(out); is(QString("%1 %2").arg(again.marks(0).size()).arg(again.marks(1).size()), "2 1", "the marks are in the file");
        bool said = false; for (const auto &x : again.marks(0)) said |= x.kind == "note" && x.text == "Añade esto"; yes(said, "with what the note says");
        is(QString::number(Reader().count()), "0", "nothing open");
    }
    {   // a form
        const QString f = t.filePath("form.pdf"); form(f);
        QFile::setPermissions(f, QFile::ReadOwner | QFile::WriteOwner);
        Reader r; r.open(f);
        is(state(r), "open", "a form opens"); is(QString::number(r.fields(0).size()), "5", "all it asks");
        is(r.fields(0).value(0).label, "Your name", "what it asks for"); is(value(r, "choice"), "Black", "what was chosen");
        yes(r.fill(0, idOf(r, "text"), "Ana Núñez"), "words"); yes(r.fill(0, idOf(r, "box"), "1"), "a tick"); yes(r.fill(0, idOf(r, "radio", 1), "1"), "one of two"); yes(r.fill(0, idOf(r, "choice"), "Red"), "one of a list");
        is(value(r, "radio", 0) + "," + value(r, "radio", 1), ",1", "and the other is not");
        r.undo(); is(value(r, "choice"), "Black", "the list as it was"); r.undo(); is(value(r, "radio", 0) + "," + value(r, "radio", 1), "1,", "and the first of the two");
        is(r.save(), "", "saved where it was"); yes(QFileInfo(f).permissions() == (QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser), "with who may read it");
        Reader again; again.open(f); is(value(again, "text"), "Ana Núñez", "the words are in the file"); is(value(again, "box"), "1", "and the tick");
        is(QString::number(QDir(t.path()).entryList({".form*"}, QDir::Files | QDir::Hidden).size()), "0", "nothing left beside it");
        // what is not saved is kept aside, and brought back
        again.fill(0, idOf(again, "text"), "Otra cosa"); for (const auto &keep : Drafts::endings()) keep();
        const QString kept = Drafts::mine(f, ".pdf"); yes(QFile::exists(kept), "kept aside");
        Reader back; back.takeDraft(kept); is(value(back, "text"), "Otra cosa", "and brought back"); yes(back.modified(), "still to be saved"); is(back.name(), "form.pdf", "under its own name");
        yes(!back.made(), "and it may go where it came from"); is(back.save(), "", "which it does");
        Reader there; there.open(f); is(value(there, "text"), "Otra cosa", "and there it is"); is(QString::number(Drafts::left(f, ".pdf").size()), "0", "with nothing left aside");
        back.fill(0, idOf(back, "text"), "x");
        back.forget(); yes(!back.modified(), "forgotten");
        // where one was
        back.stay({{"page", 3}, {"zoom", 1.5}}); is(Reader().place().value("page").toString(), "", "not of another"); is(back.place().value("page").toString(), "3", "the place is kept");
    }
    {   // another program writes it again
        const QString f = t.filePath("again.pdf"); QFile::copy(book, f);
        Reader r; r.open(f); is(QString::number(r.count()), "12", "as it was");
        QFile::remove(f); form(f); yes(until([&] { return r.count() == 1; }), "what is seen is what there is now");
    }
    {   // a comic, and what is no document
        QDir(t.path()).mkdir("c");
        for (int i : {1, 2, 10}) { QImage p(200 + i, 300, QImage::Format_ARGB32); p.fill(i == 2 ? Qt::transparent : Qt::red); p.save(t.filePath(QString("c/p%1.%2").arg(i).arg(i == 1 ? "jpg" : "png"))); }
        yes(Reader::bind({t.filePath("c/p10.png"), t.filePath("c/p2.png"), t.filePath("c/p1.jpg")}, t.filePath("bound.pdf")), "pictures are bound");
        Reader r; r.open(t.filePath("bound.pdf")); is(QString::number(r.count()), "3", "a page each");
        is(QString("%1").arg(r.size(2).width(), 0, 'f', 0), QString::number(qRound(210 * 842 / 300.0)), "in the order of their numbers");
        QObject who; QColor white; r.draw(&who, 0, {1, 1, {}, false, 0}, 1, [&](const QImage &i, const Reader::Ask &) { white = i.pixelColor(20, 20); }); until([&] { return white.isValid(); }); yes(white.lightness() > 250, "what was clear is white");
        QFile n(t.filePath("no.pdf")); if (n.open(QIODevice::WriteOnly)) n.write("nothing"); n.close();
        r.open(n.fileName()); is(state(r), "failed", "this is no document"); yes(!r.property("why").toString().isEmpty(), "and it says so");
        QFile h(t.filePath("half.pdf")); if (h.open(QIODevice::WriteOnly)) h.write("%PDF-1.4\n1 0 obj\n<<"); h.close(); r.open(h.fileName()); is(state(r), "failed", "nor is half of one");
        r.open(t.filePath("gone.pdf")); is(state(r), "failed", "nor what is not there");
    }
    {   // letters
        QList<Pdf::Letter> l; double x = 0; for (const char *w = "well-|known co-op"; *w; ++w) { if (*w == '|') { l.last().line = true; continue; } if (*w == ' ') { l.last().space = true; continue; } l.append({QRectF(x += 10, 0, 9, 10), QString(QLatin1Char(*w)), false, false}); }
        is(QString::number(Reader::seek(l, "wellknown").size()), "1", "a word that goes on in the next line"); is(QString::number(Reader::seek(l, "CO-OP").size()), "1", "a hyphen of its own");
        is(Reader::plain("ÁRBOL ﬁn"), "arbol fin", "plain letters");
    }
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
