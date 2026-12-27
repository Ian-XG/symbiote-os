#include "Paper.h"

#include <QDate>
#include <QLocale>
#include <QTextBlock>
#include <QTextTable>

/* What a new document can start from. */

/** Lines and fills of a table: "grid", "lines" or "plain". */
void dressTable(QTextTable *t, const QString &look)
{
    const int heads = t->format().headerRowCount();
    const QColor strong(0x11, 0x11, 0x11), thin(0xd4, 0xd4, 0xd4);
    const bool grid = look == QLatin1String("grid"), lines = look == QLatin1String("lines");
    for (int r = 0; r < t->rows(); ++r)
        for (int c = 0; c < t->columns(); ++c) {
            QTextTableCell cell = t->cellAt(r, c);
            if (cell.row() != r || cell.column() != c)
                continue;
            QTextTableCellFormat f = cell.format().toTableCellFormat();
            f.setBorder(0);
            f.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            f.setBorderBrush(thin);
            if (grid)
                f.setBorder(0.5);
            if (lines) {
                f.setBottomBorder(0.5);
                if (r + 1 == heads)
                    f.setBottomBorder(1), f.setBottomBorderBrush(strong);
                if (r == 0 && !heads)
                    f.setTopBorder(0.5);
            }
            const QColor usual(0xf1, 0xf1, 0xf1);
            if (grid && r < heads)
                f.setBackground(usual);
            else if (f.background().color() == usual)
                f.clearBackground();
            f.setProperty(Prop::RowWhole, true);
            cell.setFormat(f);
        }
}

static const auto S = [](const char *t) { return QString::fromUtf8(t); };
static QString today() { return QLocale(QLocale::English, QLocale::UnitedKingdom).toString(QDate::currentDate(), QStringLiteral("d MMMM yyyy")); }
static void grey(QTextCharFormat &f) { f.setForeground(QColor(0x6a, 0x6a, 0x6a)); }
static void bold(QTextCharFormat &f) { f.setFontWeight(QFont::Bold); }

/** The text at the head or foot of the sheets. */
static int strip(PaperModel *m, const QString &left, const QString &right, bool number)
{
    const int id = m->addSub();
    QTextDocument *d = m->sub(id);
    d->setUndoRedoEnabled(false);
    QTextCursor c(d);
    QTextBlockFormat b = m->blockOf(S("Header"));
    b.setTabPositions({QTextOption::Tab(m->s.sections[0].body().width(), QTextOption::RightTab)});
    QTextCharFormat l = m->lettersOf(S("Header"));
    c.setBlockFormat(b);
    PaperModel::setMark(c, l);
    c.insertText(left + u'\t' + right, l);
    if (number) {
        l.setObjectType(Prop::FieldObject);
        l.setProperty(Prop::Field, S("PAGE"));
        c.insertText(QString(QChar::ObjectReplacementCharacter), l);
    }
    return id;
}

/** A row of words, each in its cell. */
static void row(PaperPen &p, QTextTable *t, int r, const QStringList &words)
{
    for (int c = 0; c < words.size(); ++c) {
        p.cell(t, r, c);
        p.text(words[c]);
    }
}

static const struct { const char *name, *fill, *ink; } SEVERITIES[] = {
    {"Critical", "#f6d5d2", "#7a1a12"}, {"High", "#fbe3cf", "#7a3a08"}, {"Medium", "#fbf1c8", "#5e4a05"}, {"Low", "#dcecf9", "#1c4566"}, {"Note", "#ededed", "#444444"}};

static void severity(PaperPen &p, QTextTable *t, int r, int c, int which)
{
    QTextTableCell cell = t->cellAt(r, c);
    QTextTableCellFormat f = cell.format().toTableCellFormat();
    f.setBackground(QColor(QLatin1String(SEVERITIES[which].fill)));
    cell.setFormat(f);
    p.cell(t, r, c);
    p.text(QLatin1String(SEVERITIES[which].name), [&](QTextCharFormat &l) { bold(l); l.setForeground(QColor(QLatin1String(SEVERITIES[which].ink))); });
}

/** Names on the left, what they are on the right, thin lines between. */
static void facts(PaperPen &p, const QList<QPair<QString, QString>> &all, qreal first)
{
    QTextTable *t = p.table(int(all.size()), 2, {first, 100 - first});
    QTextTableFormat f = t->format();
    f.setHeaderRowCount(0);
    t->setFormat(f);
    dressTable(t, S("lines"));
    for (int r = 0; r < all.size(); ++r) {
        p.cell(t, r, 0);
        p.letters.setFontWeight(QFont::Normal);
        p.text(all[r].first, grey);
        p.cell(t, r, 1);
        p.letters.setFontWeight(QFont::Normal);
        p.text(all[r].second);
    }
    p.after(t);
}

static void letter(PaperModel *m)
{
    PaperPen p(m);
    const auto tight = [](QTextBlockFormat &b) { b.setBottomMargin(0); };
    p.para(S("Normal"), tight), p.text(S("Your Name"), bold);
    p.para(S("Normal"), tight), p.text(S("12 Example Street, 1000 Example City"), grey);
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(40); }), p.text(S("name@example.com"), grey);
    p.para(S("Normal"), tight), p.text(S("Recipient Name"));
    p.para(S("Normal"), tight), p.text(S("Example Company"));
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(28); }), p.text(S("34 Sample Avenue, 2000 Sample City"));
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(18); }), p.text(today(), grey);
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(10); }), p.text(S("What this letter is about"), bold);
    p.para(S("Normal")), p.text(S("Dear Recipient,"));
    p.para(S("Normal")), p.text(S("Say in the first lines why you are writing, so that whoever reads it knows at once what it is about and what you would like to happen."));
    p.para(S("Normal")), p.text(S("Use the middle for what they need to know: the facts, the dates, and anything they may want to look up later. Short paragraphs are kinder than long ones."));
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(22); }), p.text(S("Close by saying what happens next, and how you can be reached. Thank you for your time."));
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(44); }), p.text(S("Yours sincerely,"));
    p.para(S("Normal")), p.text(S("Your Name"));
}

static void notes(PaperModel *m)
{
    PaperPen p(m);
    p.para(S("Title"), [](QTextBlockFormat &b) { b.setBottomMargin(2); }), p.text(S("Notes"));
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(14); }), p.text(today(), grey);
    p.para(S("Heading2")), p.text(S("What it is about"));
    p.para(S("Normal")), p.text(S("One or two sentences, so that it still makes sense in half a year."));
    p.para(S("Heading2")), p.text(S("Points"));
    const int dots = m->newList(PaperModel::bulletList());
    p.item(dots), p.text(S("The first thing worth keeping"));
    p.item(dots), p.text(S("The second, with something under it"));
    p.item(dots, 1), p.text(S("Press Tab for a level further in, and Shift+Tab to come back"));
    p.item(dots), p.text(S("The third"));
    p.para(S("Heading2")), p.text(S("Decided"));
    const int numbers = m->newList(PaperModel::numberList());
    p.item(numbers), p.text(S("What was agreed, in one line"));
    p.item(numbers), p.text(S("And who said so"));
    p.para(S("Heading2")), p.text(S("To do"));
    ListDef boxes = PaperModel::bulletList();
    boxes.levels[0].text = S("☐");
    const int todo = m->newList(boxes);
    p.item(todo), p.text(S("Somebody, something, by some day"));
    p.item(todo), p.text(S("The next one"));
    p.para(S("Normal"));
}

static void report(PaperModel *m)
{
    // Chapters count themselves.
    ListDef d = PaperModel::numberList();
    for (int i = 0; i < 9; ++i) {
        d.levels[i].kind = i < 2 ? S("decimal") : S("none");
        d.levels[i].text = i == 0 ? S("%1") : i == 1 ? S("%1.%2") : QString();
        d.levels[i].left = d.levels[i].hang = i < 2 ? 30 : 0;
    }
    const int chapters = m->newList(d);
    for (int i = 0; i < 2; ++i) {
        ParaStyle *s = m->style(i ? S("Heading2") : S("Heading1"));
        s->block.setProperty(Prop::List, chapters);
        s->block.setProperty(Prop::Level, i);
        s->block.setLeftMargin(30);
        s->block.setTextIndent(-30);
    }
    m->s.title = S("Penetration test report");
    Section &sheet = m->s.sections[0];
    sheet.firstDiffers = true;
    sheet.header[0] = strip(m, S("Penetration test report"), S("Confidential"), false);
    sheet.footer[0] = strip(m, S("Example Company"), QString(), true);

    PaperPen p(m);
    const auto t = [&](const char *s, const std::function<void(QTextCharFormat &)> &how = {}) { p.text(S(s), how); };
    const auto body = [&](const char *s) { p.para(S("Normal")); t(s); };
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setTopMargin(150); b.setBottomMargin(10); });
    t("CONFIDENTIAL", [](QTextCharFormat &f) { bold(f); grey(f); f.setFontPointSize(9); f.setFontLetterSpacingType(QFont::AbsoluteSpacing); f.setFontLetterSpacing(1.6); });
    p.para(S("Title"), [](QTextBlockFormat &b) { b.setBottomMargin(6); });
    t("Penetration test report", [](QTextCharFormat &f) { f.setFontPointSize(38); f.setFontLetterSpacing(-1); });
    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setBottomMargin(190); });
    t("Example Company, customer portal", [](QTextCharFormat &f) { f.setFontPointSize(15); grey(f); });
    facts(p, {{S("Prepared for"), S("Example Company")}, {S("Prepared by"), S("Your Name")}, {S("Tested"), S("1 to 12 March")}, {S("Date"), today()}, {S("Version"), S("1.0")}}, 26);

    p.para(S("Normal"), [](QTextBlockFormat &b) { b.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore); b.setBottomMargin(12); });
    t("Contents", [](QTextCharFormat &f) { bold(f); f.setFontPointSize(18); });
    p.para(S("TOC1"), [](QTextBlockFormat &b) { b.setProperty(Prop::Toc, true); });

    p.para(S("Heading1"), [](QTextBlockFormat &b) { b.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore); b.setTopMargin(0); });
    t("Summary");
    body("Example Company asked for a test of its customer portal, to learn what an attacker without an account could reach. The work was done from the outside, over the internet, on the agreed days.");
    p.para(S("Normal"));
    t("One weakness lets anybody read the customer database.", bold);
    t(" It should be closed before anything else. The others are smaller, and most can be dealt with in the usual course of work.");
    body("Everything found is listed here with how serious it is. Each has a section of its own further on, with what was seen and what to do about it.");
    const struct { const char *id, *name; int how; const char *state; } found[] = {
        {"F-01", "Database can be read through the search form", 0, "Open"}, {"F-02", "Sessions stay valid after signing out", 1, "Open"},
        {"F-03", "No limit on wrong passwords", 2, "Open"}, {"F-04", "Old encryption still accepted", 3, "Fixed"}, {"F-05", "Server tells its version", 4, "Accepted"}};
    QTextTable *f = p.table(6, 4, {12, 54, 17, 17});
    dressTable(f, S("lines"));
    row(p, f, 0, {S("No."), S("Finding"), S("Severity"), S("Status")});
    for (int i = 0; i < 5; ++i) {
        p.cell(f, i + 1, 0), t(found[i].id, grey);
        p.cell(f, i + 1, 1), t(found[i].name);
        severity(p, f, i + 1, 2, found[i].how);
        p.cell(f, i + 1, 3), t(found[i].state);
    }
    p.after(f);

    p.para(S("Heading1")), t("Scope and method");
    body("Only what is listed here was tested. Nothing was done that could have stopped the service, and no data was kept.");
    const int dots = m->newList(PaperModel::bulletList());
    p.item(dots), t("https://portal.example.com, the customer portal");
    p.item(dots), t("https://api.example.com, the interface behind it");
    p.item(dots), t("Two test accounts, without special rights");

    p.para(S("Heading1")), t("Findings");
    p.para(S("Heading2")), t("Database can be read through the search form");
    facts(p, {{S("Severity"), S("Critical")}, {S("Score"), S("CVSS 3.1, 9.8")}, {S("Where"), S("https://portal.example.com/search")}}, 20);
    p.para(S("Heading3")), t("What was found");
    body("What is typed into the search form becomes part of a question to the database without being checked. A quotation mark is enough to change that question.");
    p.para(S("Heading3")), t("How to see it");
    p.para(S("Code")), t("GET /search?q=chair'+OR+'1'='1 HTTP/1.1");
    p.para(S("Code")), t("Host: portal.example.com");
    p.para(S("Heading3")), t("What to do");
    const int steps = m->newList(PaperModel::numberList());
    p.item(steps), t("Use prepared statements for every question to the database.");
    p.item(steps), t("Give the portal an account in the database that can only read what it shows.");
    p.item(steps), t("Look through the logs of the last months for signs that somebody was here before.");
    p.para(S("Heading2")), t("Sessions stay valid after signing out");
    facts(p, {{S("Severity"), S("High")}, {S("Score"), S("CVSS 3.1, 7.1")}, {S("Where"), S("https://portal.example.com/logout")}}, 20);
    p.para(S("Heading3")), t("What was found");
    body("Signing out clears the cookie in the browser, but the server goes on accepting it. Whoever has a copy stays signed in for up to thirty days.");
    p.para(S("Heading3")), t("What to do");
    body("End the session on the server when somebody signs out, and all sessions of an account when its password changes.");

    p.para(S("Heading1")), t("How severity is judged");
    QTextTable *k = p.table(6, 2, {18, 82});
    dressTable(k, S("lines"));
    row(p, k, 0, {S("Severity"), S("What it means")});
    const char *means[] = {"Can be used now, from anywhere, and does great harm. Act today.", "Does great harm, but needs something else to go wrong first. Act within days.",
                           "Limited harm, or hard to use. Plan it for the next weeks.", "Little harm by itself. Fix it when that part is worked on.", "Nothing wrong, but good to know."};
    for (int i = 0; i < 5; ++i) {
        severity(p, k, i + 1, 0, i);
        p.cell(k, i + 1, 1), t(means[i]);
    }
    p.after(k);
    p.para(S("Normal"));
}

void fillTemplate(PaperModel *m, const QString &which)
{
    QTextCursor c(m->doc());
    c.beginEditBlock();
    if (which == QLatin1String("letter"))
        letter(m);
    else if (which == QLatin1String("notes"))
        notes(m);
    else if (which == QLatin1String("report"))
        report(m);
    else
        PaperPen(m).para(S("Normal"));
    c.endEditBlock();
}
