// The word processor: its pages, editing, and the files it reads and writes.
#include "src/office/Paper.h"
#include "src/office/PaperLayout.h"
#include "src/office/Zip.h"
#include "src/apps/Drafts.h"
#include <QClipboard>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QPainter>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <cstdio>

static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("paper.cpp:%d: %s\n", __LINE__, #x); } } while (0)
#define SAME(a, b) do { const auto x_ = QString(a), y_ = QString(b); if (x_ != y_) { ++bad; \
    std::printf("paper.cpp:%d:\n  %s\n  %s\n", __LINE__, qPrintable(x_.left(900)), qPrintable(y_.left(900))); } } while (0)

/** Where everything stands, to compare. */
static QString places(Paper &p)
{
    QString out;
    QTextStream o(&out);
    PaperLayout *l = p.model()->layout();
    o << l->pageCount() << " pages\n";
    for (QTextBlock b = p.doc()->begin(); b.isValid(); b = b.next()) {
        const BlockBox *x = l->box(b);
        o << b.blockNumber() << ' ' << qRound(x->at.x()) << ' ' << qRound(x->at.y()) << ' ' << b.layout()->lineCount() << ' ' << x->label;
        for (const auto &line : x->lines)
            o << ' ' << qRound(line.top);
        o << '\n';
    }
    for (int i = 0; i < l->pageCount(); ++i)
        o << "page " << i << ' ' << l->page(i).number << ' ' << qRound(l->page(i).top) << ' ' << l->page(i).notes.size() << '\n';
    return out;
}

static QString fresh(Paper &p)
{
    p.doc()->markContentsDirty(0, p.doc()->characterCount());
    return places(p);
}

/** What it says and how it looks, in words. */
static QString told(Paper &p)
{
    QString out;
    QTextStream o(&out);
    const auto doc = [&](const QTextDocument *d) {
        for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
            const QTextBlockFormat f = b.blockFormat();
            if (f.boolProperty(Prop::Hidden))
                continue;
            if (QTextTable *t = QTextCursor(b).currentTable()) {
                const QTextTableCell c = t->cellAt(b.position());
                o << '[' << c.row() << ',' << c.column() << ' ' << c.rowSpan() << 'x' << c.columnSpan() << ' ' << c.format().background().color().name() << "] ";
            }
            o << PaperModel::styleOf(b) << " a" << int(f.alignment()) << " l" << qRound(f.leftMargin() * 20) << " i" << qRound(f.textIndent() * 20)
              << " s" << qRound(f.topMargin() * 20) << '/' << qRound(f.bottomMargin() * 20) << " h" << qRound(f.lineHeight()) << ' '
              << (f.intProperty(Prop::List) ? QStringLiteral("L%1 ").arg(f.intProperty(Prop::Level)) : QString())
              << (f.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore ? "break " : "");
            eachRun(b, [&](int from, int n, const QTextCharFormat &c) {
                o << '{' << b.text().mid(from - b.position(), n) << '|' << c.fontFamilies().toStringList().value(0) << ' ' << c.fontPointSize() << (c.fontWeight() > 500 ? " b" : "")
                  << (c.fontItalic() ? " i" : "") << (c.fontUnderline() ? " u" : "") << (c.fontStrikeOut() ? " s" : "") << ' ' << int(c.verticalAlignment()) << ' '
                  << (c.hasProperty(QTextFormat::ForegroundBrush) ? c.foreground().color().name() : QString()) << ' '
                  << (c.hasProperty(QTextFormat::BackgroundBrush) ? c.background().color().name() : QString()) << c.anchorHref() << c.stringProperty(Prop::Field)
                  << (c.isImageFormat() ? QStringLiteral(" %1x%2").arg(qRound(c.toImageFormat().width())).arg(qRound(c.toImageFormat().height())) : QString()) << '}';
            });
            o << '\n';
        }
    };
    doc(p.doc());
    for (int i = 0; i < p.model()->s.sections.size(); ++i) {
        const auto &s = p.model()->s.sections[i];
        o << "sheet " << qRound(s.paper.width()) << 'x' << qRound(s.paper.height()) << ' ' << qRound(s.margins.left()) << ' ' << qRound(s.margins.top()) << '\n';
    }
    return out;
}

static QTextBlock blockWith(Paper &p, const QString &t)
{
    for (QTextBlock b = p.doc()->begin(); b.isValid(); b = b.next())
        if (b.text().contains(t))
            return b;
    return {};
}

/** The outline and the counts come a moment after the typing. */
static void moment(Paper &p)
{
    QEventLoop l;
    QObject::connect(&p, &Paper::countsChanged, &l, &QEventLoop::quit);
    QTimer::singleShot(3000, &l, &QEventLoop::quit);
    l.exec();
}

static void pick(Paper &p, int from, int to)
{
    QTextCursor c(p.doc());
    c.setPosition(from);
    c.setPosition(to, QTextCursor::KeepAnchor);
    p.setCursor(c);
}

static void editing()
{
    Paper p;
    p.fill("blank");
    CHECK(p.blank());
    p.type("Hello");
    CHECK(!p.blank());
    CHECK(p.modified());
    p.newLine(false);
    for (const QChar c : QString("# Title"))
        p.type(c);
    SAME(PaperModel::styleOf(p.cursor().block()), "Heading1");
    SAME(p.cursor().block().text(), "Title");
    moment(p);
    CHECK(p.outline().size() == 1);
    p.newLine(false);
    SAME(PaperModel::styleOf(p.cursor().block()), "Normal");
    for (const QChar c : QString("- one"))
        p.type(c);
    CHECK(p.cursor().blockFormat().intProperty(Prop::List) > 0);
    p.newLine(false);
    CHECK(p.tab(false));
    CHECK(p.cursor().blockFormat().intProperty(Prop::Level) == 1);
    p.type("two");
    p.newLine(false);
    p.newLine(false);                           // twice: back a level, then out of it
    p.newLine(false);
    CHECK(p.cursor().blockFormat().intProperty(Prop::List) == 0);
    for (const QChar c : QString("1. first"))
        p.type(c);
    SAME(p.model()->layout()->box(p.cursor().block())->label, "1.");
    p.newLine(false);
    p.type("second");
    SAME(p.model()->layout()->box(p.cursor().block())->label, "2.");
    p.newLine(false);
    p.newLine(false);
    for (const QChar c : QString("He said \"no\" -- it's"))
        p.type(c);
    CHECK(p.cursor().block().text().contains(QChar(0x201c)) && p.cursor().block().text().contains(QChar(0x201d)) && p.cursor().block().text().contains(QChar(0x2019)));
    p.setProperty("smart", false);
    p.newLine(false);
    for (const QChar c : QString("\"plain\""))
        p.type(c);
    SAME(p.cursor().block().text(), "\"plain\"");
    // letters
    const QTextBlock b = p.cursor().block();
    pick(p, b.position() + 1, b.position() + 6);
    p.act("bold");
    CHECK(p.here().value("bold").toBool());
    p.act("size", 20);
    p.act("color", "#ff0000");
    CHECK(p.cursor().charFormat().fontPointSize() == 20);
    const QString then = told(p);
    p.undo();
    p.undo();
    p.undo();
    CHECK(p.cursor().charFormat().fontWeight() < 500 || !p.here().value("bold").toBool());
    p.redo();
    p.redo();
    p.redo();
    SAME(told(p), then);
    p.act("plain");
    // a style, changed: what is written in it follows, what was set by hand stays
    pick(p, blockWith(p, "Title").position(), blockWith(p, "Title").position() + 2);
    p.act("italic");
    p.changeStyle("Heading1", {{"size", 40}});
    CHECK(QTextCursor(blockWith(p, "Title")).blockCharFormat().fontPointSize() == 40);
    QTextCursor c(blockWith(p, "Title"));
    c.setPosition(c.position() + 1);
    CHECK(c.charFormat().fontItalic() && c.charFormat().fontPointSize() == 40);
    p.undo();
    CHECK(QTextCursor(blockWith(p, "Title")).blockCharFormat().fontPointSize() != 40);
    SAME(places(p), fresh(p));
    // all the way back
    for (int i = 0; i < 200; ++i)
        p.undo();
    CHECK(p.doc()->characterCount() == 1);
    for (int i = 0; i < 200; ++i)
        p.redo();
    CHECK(blockWith(p, "\"plain\"").isValid());
}

static void finding()
{
    Paper p;
    p.fill("blank");
    p.setProperty("smart", false);
    p.type("one two One twofold two");
    p.find("two", false, false);
    CHECK(p.hits() == 3);
    p.find("two", false, true);
    CHECK(p.hits() == 2);
    p.find("One", true, false);
    CHECK(p.hits() == 1);
    p.find("two", false, true);
    CHECK(p.replaceAll("2") == 2);
    SAME(p.doc()->toPlainText(), "one 2 One twofold 2");
    p.undo();
    SAME(p.doc()->toPlainText(), "one two One twofold two");
    moment(p);
    CHECK(p.counts().value("words").toInt() == 5);
}

static void tables()
{
    Paper p;
    p.fill("blank");
    p.type("before");
    p.newLine(false);
    p.insertTable(2, 3);
    QTextTable *t = p.cursor().currentTable();
    CHECK(t);
    if (!t)
        return;
    for (int i = 0; i < 6; ++i) {
        p.type(QString::number(i));
        CHECK(p.tab(false));                    // the last one makes a new row
    }
    t = p.cursor().currentTable();
    CHECK(t && t->rows() == 3 && t->columns() == 3);
    SAME(t->cellAt(1, 2).firstCursorPosition().block().text(), "5");
    p.type("last");
    p.act("colRight");
    CHECK(t->columns() == 4);
    p.act("deleteColumn");
    CHECK(t->columns() == 3);
    p.setCursor(t->cellAt(0, 0).firstCursorPosition());
    p.act("rowBelow");
    CHECK(t->rows() == 4);
    p.type("new");
    SAME(t->cellAt(1, 0).firstCursorPosition().block().text(), "new");
    // two cells made one, and cut again
    QTextCursor c = t->cellAt(2, 0).firstCursorPosition();
    c.setPosition(t->cellAt(3, 1).lastPosition(), QTextCursor::KeepAnchor);
    p.setCursor(c);
    CHECK(p.cursor().hasComplexSelection());
    p.act("merge");
    CHECK(t->cellAt(2, 0).rowSpan() == 2 && t->cellAt(2, 0).columnSpan() == 2);
    SAME(places(p), fresh(p));
    p.setCursor(t->cellAt(2, 0).firstCursorPosition());
    p.act("split");
    CHECK(t->cellAt(2, 0).rowSpan() == 1);
    p.act("cellColor", "#ffeeaa");
    p.act("cellAlign", "middle");
    p.act("tableLook", "lines");
    SAME(places(p), fresh(p));
    p.act("deleteRow");
    p.act("deleteTable");
    CHECK(!p.cursor().currentTable());
    CHECK(p.doc()->toPlainText().startsWith("before"));
    p.undo();
    CHECK(p.doc()->rootFrame()->childFrames().size() == 1);
    SAME(places(p), fresh(p));
}

/** Everything a paper can have. */
static void rich(Paper &p, const QString &dir)
{
    QImage im(120, 60, QImage::Format_RGB32);
    im.fill(QColor(20, 90, 160));
    im.save(dir + "/a.png");
    p.fill("report");
    QTextCursor c(p.doc());
    c.movePosition(QTextCursor::End);
    p.setCursor(c);
    if (c.currentTable()) {
        c.setPosition(c.currentTable()->lastPosition() + 1);
        p.setCursor(c);
    }
    p.newLine(false);
    p.type("Some words with a note");
    p.act("note");
    CHECK(p.area() > 0);
    p.type("The note itself");
    p.enter(0, 0);
    p.type(" and more. ");
    SAME(p.insertPicture(dir + "/a.png"), "");
    p.newLine(false);
    p.type("linked");
    pick(p, p.cursor().position() - 6, p.cursor().position());
    p.act("link", "https://example.com/a?b=1&c=2");
    p.act("remark", "Is this right?");
    c = p.cursor();
    c.clearSelection();
    p.setCursor(c);
    p.newLine(false);
    p.act("plain");
    p.act("align", "center");
    p.act("line", 1.5);
    p.act("before", 12);
    p.type("In the middle");
    p.newLine(false);
    p.act("section");
    p.act("wide", true);
    p.type("Lying down");
}

static void files(const QString &dir)
{
    Paper p;
    rich(p, dir);
    CHECK(p.doc()->characterCount() > 1500);
    CHECK(p.model()->s.sections.size() >= 2);
    SAME(places(p), fresh(p));
    SAME(p.save(dir + "/one.docx", false), "");
    CHECK(!p.modified());
    Paper q;
    SAME(q.load(dir + "/one.docx"), "");
    SAME(q.losses().join("; "), "");
    const QString a = told(p), b = told(q);
    const QStringList la = a.split('\n'), lb = b.split('\n');
    CHECK(la.size() == lb.size());
    int shown = 0;
    for (int i = 0; i < qMin(la.size(), lb.size()) && shown < 4; ++i)
        if (la[i] != lb[i]) {
            ++shown;
            SAME(la[i], lb[i]);
        }
    CHECK(q.model()->s.remarks.size() == 1);
    CHECK(q.model()->layout()->pageCount() == p.model()->layout()->pageCount());
    SAME(places(q), fresh(q));
    // twice through is the same as once
    SAME(q.save(dir + "/two.docx", false), "");
    Paper r;
    SAME(r.load(dir + "/two.docx"), "");
    SAME(told(r), told(q));
    // the others
    for (const char *e : {"md", "html", "txt"}) {
        const QString at = dir + "/x." + e;
        SAME(p.exportTo(at), "");
        Paper o;
        SAME(o.load(at), "");
        if (o.outline().isEmpty())
            moment(o);
        CHECK(blockWith(o, "Findings").isValid());
        CHECK(blockWith(o, "In the middle").isValid());
        if (e[0] != 't') {
            QStringList heads;
            for (const QVariant &h : o.outline())
                heads << h.toMap().value("t").toString();
            CHECK(heads.contains("How to see it") && heads.contains("How severity is judged"));
            CHECK(!o.doc()->rootFrame()->childFrames().isEmpty());
            CHECK(o.outline().size() > 3);
        }
    }
    SAME(p.exportTo(dir + "/x.pdf"), "");
    QFile f(dir + "/x.pdf");
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray pdf = f.readAll();
    CHECK(pdf.startsWith("%PDF-") && pdf.trimmed().endsWith("%%EOF"));
    CHECK(pdf.contains("https://example.com/a?b=1&c=2"));
    CHECK(pdf.contains("/Outlines"));
    CHECK(pdf.contains("/Dest"));
    // cut, and put somewhere else, with everything in it
    p.act("selectAll");
    p.copy(false);
    Paper s;
    s.fill("blank");
    CHECK(s.canPaste());
    s.paste(false);
    CHECK(s.doc()->rootFrame()->childFrames().size() == p.doc()->rootFrame()->childFrames().size());
    SAME(PaperModel::styleOf(blockWith(s, "Scope and method")), PaperModel::styleOf(blockWith(p, "Scope and method")));
    s.undo();
    CHECK(s.doc()->characterCount() <= 2);
    s.paste(true);
    CHECK(blockWith(s, "Scope and method").isValid());
}

/** Whatever is done, setting only what changed gives what setting all gives. */
static void anyhow(const QString &dir)
{
    Paper p;
    rich(p, dir);
    const int before = bad;
    QRandomGenerator any(qEnvironmentVariableIsSet("SEED") ? qEnvironmentVariableIntValue("SEED") : 7);
    const QStringList acts{"bold", "italic", "indent", "bullets", "numbers", "pageBreak", "note", "keepNext", "rowBelow", "colRight", "deleteRow", "merge", "section",
                           "larger", "cellColor", "plain", "toc", "updateToc", "rule", "header", "footer", "restart", "acceptAll", "deleteColumn", "split", "strike"};
    const QStringList styles{"Heading1", "Heading2", "Normal", "Quote", "Code", "Title", "Caption"};
    for (int i = 0; i < (qEnvironmentVariableIsSet("SEED") ? 1500 : 260) && bad == before; ++i) {
        const int kind = any.bounded(12);
        if (p.area() && any.bounded(3) == 0)
            p.enter(0, 0);
        QTextDocument *d = p.areaDoc();
        if (kind < 5) {
            QTextCursor c(d);
            c.setPosition(any.bounded(d->characterCount()));
            if (any.bounded(3) == 0)
                c.setPosition(qMin(d->characterCount() - 1, c.position() + int(any.bounded(120))), QTextCursor::KeepAnchor);
            p.setCursor(c);
        }
        QString did;
        switch (kind) {
        case 0: case 5: did = "type"; p.type("some more words here "); break;
        case 1: did = "line"; p.newLine(any.bounded(5) == 0); break;
        case 2: did = "erase"; p.erase(any.bounded(2), any.bounded(2)); break;
        case 3: did = "style"; p.act("style", styles[any.bounded(int(styles.size()))]); break;
        case 4: case 6: case 7: did = acts[any.bounded(int(acts.size()))]; p.act(did, did == "cellColor" ? QVariant("#ddeeff") : QVariant()); break;
        case 8: did = "undo"; p.undo(); break;
        case 9: did = "redo"; p.redo(); break;
        case 10: did = "table"; if (any.bounded(3) == 0) p.insertTable(3, 3); break;
        default: did = "tab"; p.tab(any.bounded(2)); break;
        }
        for (QTextFrame *f : p.doc()->rootFrame()->childFrames())
            if (auto *t = qobject_cast<QTextTable *>(f))
                for (int r = 0; r < t->rows(); ++r)
                    for (int k = 0; k < t->columns(); ++k)
                        if (const int at = t->cellAt(r, k).firstPosition(); at < t->firstPosition() || at > t->lastPosition()) {
                            std::printf("after %d, %s: a cell is not in its table\n", i, qPrintable(did));
                            ++bad;
                            r = 9999;
                            break;
                        }
        if (bad != before)
            return;
        QCoreApplication::sendPostedEvents();   // steps back tell of the lists and sheets only then
        const QString now = places(p), all = fresh(p);
        if (now != all) {
            std::printf("after %d, %s\n", i, qPrintable(did));
            const QStringList x = now.split('\n'), y = all.split('\n');
            for (int k = 0, n = 0; k < qMin(x.size(), y.size()) && n < 3; ++k)
                if (x[k] != y[k]) {
                    ++n;
                    SAME(x[k], y[k]);
                }
            CHECK(x.size() == y.size());
        }
    }
    QImage im(600, 850, QImage::Format_RGB32);
    QPainter q(&im);
    q.scale(0.05, 0.05);
    PaperLook l;
    for (int i = 0; i < p.model()->layout()->pageCount(); ++i)
        p.model()->layout()->drawPage(&q, i, l);
    QString no;
    CHECK(!writeDocx(p.model(), &no).isEmpty());
    for (int i = 0; i < 600; ++i)
        p.undo();
    QCoreApplication::sendPostedEvents();
    SAME(places(p), fresh(p));
}

static void write(const QString &at, const QByteArray &b)
{
    QFile f(at);
    if (f.open(QIODevice::WriteOnly))
        f.write(b);
}

static void hostile(const QString &dir)
{
    // broken in any way it says so, or shows what it can: it never falls over
    Zip z;
    SAME(z.open(dir + "/one.docx"), "");
    QList<Zip::Part> parts;
    for (const QString &n : z.names())
        parts << Zip::Part{n == "[content_types].xml" ? QString("[Content_Types].xml") : n, z.file(n)};
    QRandomGenerator any(qEnvironmentVariableIsSet("SEED") ? qEnvironmentVariableIntValue("SEED") : 11);
    const QList<QByteArray> bits{"w:val=\"-99999999\"", "w:val=\"999999999999\"", "<w:tbl>", "</w:tc>", "<w:p/>", "w:val=\"\"", "&#0;", "<w:tr></w:tr>", "w:w=\"-5\"", "<w:gridSpan w:val=\"4000\"/>",
                                 "<w:vMerge/>", "\xff\xfe", "<w:sectPr/>", "<w:br w:type=\"page\"/>", "<w:numPr><w:ilvl w:val=\"77\"/><w:numId w:val=\"1\"/></w:numPr>"};
    for (int i = 0; i < (qEnvironmentVariableIsSet("SEED") ? 1500 : 60); ++i) {
        QList<Zip::Part> now = parts;
        for (int k = 0; k < 6; ++k) {
            Zip::Part &p = now[any.bounded(int(now.size()))];
            if (p.bytes.isEmpty())
                continue;
            int at = any.bounded(int(p.bytes.size()));
            switch (any.bounded(4)) {
            case 0: p.bytes.remove(at, any.bounded(200)); break;
            case 1: p.bytes[at] = char(any.bounded(256)); break;
            case 2:
                if (const int g = int(p.bytes.indexOf('<', at)); g >= 0)
                    p.bytes.insert(g, bits[any.bounded(int(bits.size()))]);
                break;
            default:
                if (const int g = int(p.bytes.indexOf("w:val=\"", at)); g >= 0)
                    p.bytes.replace(g, p.bytes.indexOf('"', g + 7) + 1 - g, bits[any.bounded(2)]);
            }
        }
        write(dir + "/broken.docx", Zip::pack(now));
        Paper p;
        if (p.load(dir + "/broken.docx").isEmpty()) {
            QImage im(100, 100, QImage::Format_RGB32);
            QPainter q(&im);
            q.scale(0.01, 0.01);
            p.model()->layout()->drawPage(&q, 0, {});
        }
    }
    const auto doc = [&](const QByteArray &body) {
        QList<Zip::Part> now;
        for (const auto &p : parts)
            now << Zip::Part{p.name, p.name == "word/document.xml" ? body : p.bytes};
        write(dir + "/broken.docx", Zip::pack(now));
        Paper p;
        const QString no = p.load(dir + "/broken.docx");
        return no.isEmpty() ? "ok " + p.doc()->toPlainText().left(60) : no;
    };
    const QByteArray head = "<?xml version=\"1.0\"?><w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>", tail = "</w:body></w:document>";
    CHECK(!doc("<!DOCTYPE x [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;\">]>" + head + "<w:p><w:r><w:t>&b;</w:t></w:r></w:p>" + tail).startsWith("ok"));
    doc(head + QByteArray("<w:tbl><w:tr><w:tc>").repeated(5000) + tail);
    doc(head + QByteArray("<w:tbl><w:tr><w:tc>").repeated(200) + "<w:p/>" + QByteArray("</w:tc></w:tr></w:tbl>").repeated(200) + tail);
    doc(head + QByteArray("<w:ins>").repeated(100000) + tail);
    CHECK(doc(head + "<w:p><w:r><w:t>fine</w:t></w:r></w:p>" + tail).startsWith("ok fine"));
    CHECK(doc("").startsWith("ok") == false);
    // the plain ones
    for (const QByteArray &t : {QByteArray(), QByteArray(1, '\0'), QByteArray("\xff\xfe\x41\x00", 4), QByteArray("\xc3\x28 text"), QByteArray(300000, 'a'), QByteArray("<table>").repeated(3000),
                                QByteArray("{\\rtf1 ").append(QByteArray("{\\b ").repeated(50000)), QByteArray("{\\rtf1\\ansi Hello \\b bold\\b0\\par Next \\'e9 \\u8364?\\par}"),
                                QByteArray("> ").repeated(20000), QByteArray("| a | b |\n|---|---|\n").append(QByteArray("| 1 | 2 | 3 |\n").repeated(40)), QByteArray("* a\n").append(QByteArray(9000, ' ')).append("* b")})
        for (const char *e : {"txt", "md", "html", "rtf", "odt", "docx"}) {
            write(dir + "/t." + e, t);
            Paper p;
            const QString no = p.load(dir + "/t." + e);
            if (e[0] == 'r' && t.contains("Hello")) {
                SAME(no, "");
                CHECK(p.doc()->toPlainText().startsWith(QString::fromUtf8("Hello bold\nNext é €")));
            }
        }
    write(dir + "/t.html", "<h1>Head</h1><p>Some <b>bold</b> <i>text</i> <a href='https://example.com'>link</a><script>alert(1)</script><img src='file:///etc/passwd'><img src='http://example.com/x.png'></p><ul><li>a<ul><li>b</li></ul></li></ul>");
    Paper h;
    SAME(h.load(dir + "/t.html"), "");
    CHECK(!h.doc()->toPlainText().contains("alert"));
    CHECK(PaperModel::styleOf(h.doc()->begin()) == "Heading1");
    CHECK(blockWith(h, "b").isValid());
}

static void marks()
{
    // tracked changes and what becomes of them
    Paper p;
    p.fill("blank");
    p.type("keep");
    QTextCursor c = p.cursor();
    QTextCharFormat f = c.charFormat();
    const int id = 1;
    p.model()->change([&](PaperState &s) { s.changes.insert(id, {}); });
    f.setProperty(Prop::Added, id);
    c.insertText(" new", f);
    f.clearProperty(Prop::Added);
    f.setProperty(Prop::Removed, id);
    c.insertText(" old", f);
    p.act("acceptAll");
    SAME(p.doc()->toPlainText(), "keep new");
    p.undo();
    p.act("rejectAll");
    SAME(p.doc()->toPlainText(), "keep old");
}

/** What is kept aside, and who may have it back. */
static void drafts(const QString &dir)
{
    const auto end = [] { for (const auto &keep : Drafts::endings()) keep(); };
    const auto here = [] { return QDir(Drafts::folder()).entryList(QDir::Files).size(); };
    /** As if the window that wrote them had been gone for long. */
    const auto orphan = [] {
        static int n = 0;
        for (const QFileInfo &f : QDir(Drafts::folder()).entryInfoList(QDir::Files))
            if (Drafts::held(f.filePath().remove(QStringLiteral(".of")))) {
                const QString name = f.fileName();
                QFile::rename(f.filePath(), Drafts::folder() + name.section(u'-', 0, 0) + QStringLiteral("-999999999.%1").arg(n)
                              + name.mid(name.indexOf(QLatin1String(".docx"))));
            }
        ++n;
    };
    CHECK(here() == 0);
    {
        Paper p;
        CHECK(!p.hasDraft());
        end();
        CHECK(here() == 0);                     // nothing in it, nothing kept
        p.type("Half a letter");
        end();
        CHECK(here() == 2);
        CHECK(Drafts::all().isEmpty());         // this window is still here
        Paper second;
        CHECK(!second.hasDraft());
        orphan();
    }
    CHECK(Drafts::all().size() == 1);
    CHECK(Drafts::all().value(0).toMap()["app"].toString() == "writer");
    {
        // Working on without answering: both are kept.
        Paper p;
        CHECK(p.hasDraft());
        p.type("Something else");
        end();
        CHECK(here() == 4);
        // Saving is no answer either.
        SAME(p.save(dir + "/else.docx", false), "");
        CHECK(here() == 2);
        CHECK(p.hasDraft());
        p.takeDraft();
        CHECK(p.doc()->toPlainText().contains("Half a letter"));
        CHECK(p.modified() && !p.hasDraft() && here() == 2);
        CHECK(Drafts::all().isEmpty());         // it is this window's now
        orphan();
    }
    // Of a file, and only for that file.
    CHECK(Drafts::all().value(0).toMap()["path"].toString() == dir + "/else.docx");
    {
        Paper p;
        CHECK(!p.hasDraft());
        SAME(p.load(dir + "/else.docx"), "");
        CHECK(p.hasDraft());
        p.dropDraft();
        CHECK(here() == 0);
        p.type("More");
        end();
        CHECK(here() == 2);
        p.forget();
        CHECK(here() == 0);
        // By name, as the desktop asks for it.
        p.type("Again");
        end();
        orphan();
        Paper q;
        q.takeDraft(Drafts::all().value(0).toMap()["file"].toString());
        CHECK(q.doc()->toPlainText().contains("Again"));
        q.forget();
        CHECK(here() == 0);
    }
}

int main(int c, char **v)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(c, v);
    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;
    if (qEnvironmentVariableIsSet("SEED")) {    // to look for longer than a test may take
        files(dir.path());
        hostile(dir.path());
        anyhow(dir.path());
        return bad;
    }
    drafts(dir.path());
    editing();
    finding();
    tables();
    marks();
    files(dir.path());
    hostile(dir.path());
    anyhow(dir.path());
    if (bad)
        std::printf("paper: %d wrong\n", bad);
    else
        std::printf("paper: all right\n");
    return bad ? 1 : 0;
}
