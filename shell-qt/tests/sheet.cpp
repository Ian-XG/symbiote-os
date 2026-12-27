/* The engine of Sheet: formulas, what depends on what, undoing, and files that
   have to come back as they were. */
#include "../src/office/SheetText.h"
#include "../src/office/SheetXlsx.h"
#include "../src/office/Zip.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

static int bad = 0, tried = 0;
static void is(const QString &got, const QString &want, const QString &of)
{
    ++tried;
    if (got == want)
        return;
    ++bad;
    std::printf("FAILED %s: %s, not %s\n", qPrintable(of), qPrintable(got), qPrintable(want));
}

static SheetCore book;
static SheetData *s = nullptr;

static void type(const char *cell, const QString &text)
{
    const Box b = boxesOf(QString::fromLatin1(cell)).value(0);
    QString f;
    if (text.startsWith(u'=')) book.put(*s, b.r1, b.c1, Content::formula(text.mid(1)));
    else book.put(*s, b.r1, b.c1, Content::of(understand(text, &f)));
}
static void set(const char *cell, const QString &text) { book.begin("Typing"); type(cell, text); book.end(); }
static QString at(const char *cell)
{
    const Box b = boxesOf(QString::fromLatin1(cell)).value(0);
    const Cell *x = s->at(b.r1, b.c1);
    return x ? x->kind == Value::Number ? joinedNumber(x->n) : show(x->value(), {}) : QString();
}
static QString formulaIn(const char *cell)
{
    const Box b = boxesOf(QString::fromLatin1(cell)).value(0);
    return book.typed(*s, b.r1, b.c1);
}
static void fresh()
{
    book.clear();
    s = book.addRaw(QStringLiteral("One")).get();
}

static void formulas()
{
    fresh();
    book.begin("Fill");
    const char *rows[][4] = {{"Host", "Port", "Risk", "Open"}, {"10.0.0.5", "22", "7.5", "yes"}, {"10.0.0.7", "443", "3.1", "no"},
                             {"10.0.1.9", "22", "9.8", "yes"}, {"10.0.2.1", "80", "5", "yes"}};
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 4; ++c)
            book.put(*s, r, c, Content::of(understand(QString::fromLatin1(rows[r][c]))));
    book.end();
    const auto f = [](const char *formula, const char *want) {
        const Value v = book.ask(QString::fromUtf8(formula), *s, 20, 20);
        QString got;
        if (v.kind == Value::Array) {
            for (int r = 0; r < v.rows; ++r) { if (r) got += u';'; for (int c = 0; c < v.cols; ++c) got += (c ? QStringLiteral(",") : QString()) + (v.at(r, c).kind == Value::Number ? joinedNumber(v.at(r, c).n) : show(v.at(r, c), {})); }
        } else {
            got = v.kind == Value::Number ? joinedNumber(v.n) : show(v, {});
        }
        is(got, QString::fromUtf8(want), QString::fromUtf8(formula));
    };
    f("1+2*3", "7"); f("-2^2", "4"); f("2^3^2", "64"); f("10%", "0.1"); f("1.1-1-0.1", "0"); f("\"a\"&1/4", "a0.25"); f("1/0", "#DIV/0!");
    f("\"5\"+1", "6"); f("\"x\"+1", "#VALUE!"); f("TRUE+1", "2"); f("\"a\"=\"A\"", "TRUE"); f("1<\"a\"", "TRUE"); f("Z99=0", "TRUE"); f("Z99=\"\"", "TRUE");
    f("SUM(B2:B5)", "567"); f("SUM(A1:D5,\"3\")", "595.4"); f("AVERAGE(C2:C5)", "6.35"); f("COUNTA(A:A)", "5"); f("COUNTBLANK(A1:A8)", "3");
    f("COUNTIF(B2:B5,22)", "2"); f("COUNTIF(A2:A5,\"10.0.0.*\")", "2"); f("COUNTIF(C2:C5,\">=5\")", "3"); f("COUNTIF(A1:A9,\"\")", "4"); f("COUNTIF(A1:A9,\"<>\")", "5");
    f("SUMIFS(C2:C5,B2:B5,22,D2:D5,\"yes\")", "17.3"); f("MAXIFS(C2:C5,D2:D5,\"no\")", "3.1"); f("SUMIF(B2:B5,\">100\",C2:C5)", "3.1");
    f("VLOOKUP(\"10.0.1.9\",A2:C5,3,FALSE)", "9.8"); f("VLOOKUP(\"x\",A2:C5,3,FALSE)", "#N/A"); f("INDEX(A1:D5,3,2)", "443"); f("MATCH(80,B2:B5,0)", "4");
    f("XLOOKUP(443,B2:B5,A2:A5)", "10.0.0.7"); f("XLOOKUP(1,B2:B5,A2:A5,\"none\")", "none"); f("SUM(XLOOKUP(\"Port\",A1:D1,A2:D5))", "567"); f("SUM(A1:INDEX(B:B,3))", "465");
    f("SORT(B2:B5)", "22;22;80;443"); f("UNIQUE(B2:B5)", "22;443;80"); f("FILTER(A2:A5,D2:D5=\"yes\")", "10.0.0.5;10.0.1.9;10.0.2.1"); f("SUM((B2:B5=22)*C2:C5)", "17.3");
    f("TRANSPOSE({1,2;3,4})", "1,3;2,4"); f("SEQUENCE(2,3)", "1,2,3;4,5,6"); f("{1,2}+{10;20}", "11,12;21,22"); f("IF({1,0},\"a\",\"b\")", "a,b");
    f("IF(FALSE,1/0,2)", "2"); f("IFERROR(1/0,\"no\")", "no"); f("LET(x,5,y,x*2,x+y)", "15"); f("SWITCH(2,1,\"a\",2,\"b\",\"c\")", "b"); f("CHOOSE(2,1,5)", "5");
    f("TEXTJOIN(\", \",TRUE,A2:A3)", "10.0.0.5, 10.0.0.7"); f("TEXTSPLIT(\"a,b;c,d\",\",\",\";\")", "a,b;c,d"); f("TEXTBEFORE(\"a.b.c\",\".\",-1)", "a.b"); f("TEXTAFTER(\"a.b.c\",\".\")", "b.c");
    f("SEARCH(\"B?D\",\"abcd\")", "2"); f("SUBSTITUTE(\"a-b-c\",\"-\",\"+\",2)", "a-b+c"); f("PROPER(\"john o'neil\")", "John O'Neil"); f("TEXT(1234.5,\"#,##0.00\")", "1,234.50");
    f("TEXT(5.123,\"0.0E+00\")", "5.1E+00"); f("TEXT(2.25,\"# ?/?\")", "2 1/4"); f("TEXT(-0.257,\"0.0%\")", "-25.7%"); f("DEC2BIN(-2.5,8)", "1111111110");
    f("TEXT(DATE(2026,3,1),\"yyyy-mm-dd\")", "2026-03-01"); f("DATE(2024,2,30)-DATE(2024,3,1)", "0"); f("EOMONTH(DATE(2024,1,31),1)", "45351"); f("WEEKDAY(DATE(2026,12,25),2)", "5"); f("NETWORKDAYS(DATE(2026,12,1),DATE(2026,12,31))", "23"); f("DATEDIF(DATE(2020,2,29),DATE(2026,3,1),\"y\")", "6");
    f("ROUND(2.5,0)", "3"); f("ROUND(-2.5,0)", "-3"); f("ROUND(1.005,2)", "1.01"); f("MOD(-3,2)", "1"); f("MOD(0.3,0.1)", "0"); f("ROUND(1234,-2)", "1200"); f("HEX2DEC(\"FFFFFFFFFF\")", "-1"); f("DEC2BIN(5,8)", "00000101"); f("ROMAN(1994)", "MCMXCIV");
    f("PMT(0.01,12,1000)", "-88.8487886783417"); f("ROUND(IRR({-100,60,60}),6)", "0.130662"); f("ROUND(RATE(12,-88.8488,1000),6)", "0.01"); f("ROUND(NORM.S.INV(0.975),6)", "1.959964");
    f("IPIN(\"10.0.1.9\",\"10.0.0.0/23\")", "TRUE"); f("IPNETWORK(\"192.168.7.33/27\")", "192.168.7.32/27"); f("IPADD(\"10.0.0.255\",1)", "10.0.1.0"); f("CVSS(\"CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H\")", "9.8"); f("CVSS(\"CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:C/C:H/I:H/A:H\")", "10"); f("CVSS(\"CVSS:3.1/AV:N/AC:H/PR:L/UI:N/S:U/C:H/I:N/A:N\")", "5.3");
    f("HASH(\"abc\",\"md5\")", "900150983cd24fb0d6963f7d28e17f72"); f("NOSUCH(1)", "#NAME?"); f("SUM(1,2", "#NAME?"); f("SUM(Two!A1)", "#REF!"); f("OFFSET(A1,1,1)", "22"); f("SUM(OFFSET(A1,1,1,4,1))", "567"); f("INDIRECT(\"B\"&3)", "443");
    f(qPrintable("1" + QString("+1").repeated(5000)), "5001"); f(qPrintable(QString("(").repeated(5000) + "1"), "#NAME?");
}

static void depending()
{
    fresh();
    set("A1", "1"); set("A2", "=A1+1"); set("A3", "=A2*2"); set("B1", "=SUM(A1:A3)");
    is(at("B1"), "7", "a sum of formulas"); set("A1", "5"); is(at("B1"), "23", "and what was changed under it");
    set("C1", "=C2"); set("C2", "=C1+1"); is(at("C1") + at("C2"), "#CYCLE!#CYCLE!", "a circle"); set("C1", "1"); is(at("C2"), "2", "a circle that was opened");
    set("D1", "=IF(TRUE,1,D2)"); set("D2", "=D1+1"); is(at("D1") + at("D2"), "12", "no circle, only the look of one");
    set("E1", "=SUM(E1:E5)"); is(at("E1"), "#CYCLE!", "a sum of itself"); set("E1", "");
    set("F1", "=SEQUENCE(A3)"); is(at("F12") + "|" + at("F13"), "12|", "a block that fills cells"); set("G1", "=SUM(F1:F100)"); is(at("G1"), "78", "and a sum over it");
    set("A1", "0"); is(at("F2") + "|" + at("F3") + "|" + at("G1"), "2||3", "a block that shrinks"); set("F2", "x"); is(at("F1") + at("G1"), "#SPILL!#SPILL!", "a block in the way"); set("F2", ""); is(at("G1"), "3", "and out of it");
    set("H1", "=SUM(F1#)"); is(at("H1"), "3", "all a formula has filled");
    set("I1", "=SEQUENCE(10-COUNT(I2:I20))"); is(at("I1"), "#CYCLE!", "a block that fills what it is made of"); set("I1", "");
    // A hundred thousand in a row, from the wrong end too.
    fresh();
    book.begin("Chain");
    type("A1", "1");
    for (int r = 1; r < 100000; ++r) book.putRaw(*s, r, 0, Content::formula(QStringLiteral("A%1+1").arg(r)));
    for (int r = 0; r < 99999; ++r) book.putRaw(*s, r, 1, Content::formula(QStringLiteral("B%1+1").arg(r + 2)));
    book.putRaw(*s, 99999, 1, Content::of(Value::num(1)));
    QElapsedTimer t; t.start();
    book.end();
    is(at("A100000") + at("B1"), "100000100000", "a chain of a hundred thousand");
    const qint64 first = t.restart();
    set("A1", "2"); is(at("A100000"), "100001", "and changed at its beginning");
    std::printf("chain: %lld ms, then %lld ms\n", static_cast<long long>(first), static_cast<long long>(t.restart()));
    book.evaluations = 0; set("A99999", "7"); is(QString::number(book.evaluations), "1", "only what depends on it");
    fresh();
    for (int r = 0; r < 3000; ++r) { book.putRaw(*s, r, 0, Content::of(Value::num(1))); book.putRaw(*s, r, 1, Content::formula(QStringLiteral("SUM(A$1:A%1)").arg(r + 1))); book.putRaw(*s, r, 2, Content::formula(QStringLiteral("IF(ROW()=3000,1,SUM(C%1:C3000))").arg(r + 2))); }
    s->at(2999, 2)->f.reset(); book.putRaw(*s, 2999, 2, Content::of(Value::num(1)));
    book.begin("x"); type("Z1", "1"); book.end();
    is(at("B3000") + " " + at("C2990"), "3000 512", "running sums and sums of sums");
}

static void changing()
{
    fresh();
    set("A1", "1"); set("A2", "2"); set("A3", "3"); set("B1", "=SUM(A1:A3)"); set("B2", "=A3"); set("B3", "=$A$2"); set("B5", "=B1*2");
    int on = 0; Box b;
    const auto all = [] { return at("B1") + " " + formulaIn("B1") + " " + formulaIn("B2") + " " + formulaIn("B3") + " " + formulaIn("B5"); };
    const QString was = all();
    book.begin("Insert"); book.shift(*s, true, 1, 2); book.end();
    is(at("B1") + formulaIn("B1") + formulaIn("B4") + formulaIn("B5") + formulaIn("B7"), "6=SUM(A1:A5)=A5=$A$4=B1*2", "rows put in");
    book.undo(&on, &b); is(all(), was, "and undone"); book.redo(&on, &b); is(formulaIn("B1"), "=SUM(A1:A5)", "and redone"); book.undo(&on, &b);
    book.begin("Delete"); book.shift(*s, true, 1, -1); book.end();
    is(at("B1") + formulaIn("B1") + formulaIn("B2") + formulaIn("B4"), "4=SUM(A1:A2)=#REF!=B1*2", "a row taken out");
    book.undo(&on, &b); is(all(), was, "a row back with all that knew it");
    book.begin("Columns"); book.shift(*s, false, 0, 1); book.end(); is(formulaIn("C1") + formulaIn("C5"), "=SUM(B1:B3)=C1*2", "a column put in");
    book.begin("Columns"); book.shift(*s, false, 1, -1); book.end(); is(formulaIn("B1") + at("B5"), "=SUM(#REF!)#REF!", "a column taken out");
    book.undo(&on, &b); book.undo(&on, &b); is(all(), was, "both undone");
    SheetData *one = s;
    book.begin("Sheet"); const SheetP two = book.copySheet(*s); book.addSheet(two, 1); book.end();
    set("C1", "=SUM('One 2'!A1:A3)+'One 2'!B1"); is(at("C1"), "12", "from another sheet");
    s = two.get(); set("A1", "11"); s = one; is(at("C1"), "32", "changed on another sheet");
    book.begin("Name"); book.rename(*two, "It's"); book.end(); is(formulaIn("C1"), "=SUM('It''s'!A1:A3)+'It''s'!B1", "a sheet with another name");
    book.begin("Rows"); book.shift(*two, true, 0, 1); book.end(); is(formulaIn("C1") + at("C1"), "=SUM('It''s'!A2:A4)+'It''s'!B232", "rows put in on another sheet");
    book.begin("Away"); book.removeSheet(1); book.end(); is(at("C1"), "#REF!", "a sheet that is gone");
    for (int i = 0; i < 4; ++i) book.undo(&on, &b);
    is(formulaIn("C1") + at("C1"), "=SUM('One 2'!A1:A3)+'One 2'!B112", "all of that undone");
    book.begin("Names"); book.setNames({{"0 RATE", {"One!$A$3", 0, false}}}, {{"0 RATE", "Rate"}}); book.end();
    set("D1", "=Rate*10"); is(at("D1"), "30", "a name"); set("A3", "4"); is(at("D1"), "40", "what a name stands for, changed");
    book.begin("Rows"); book.shift(*s, true, 0, 3); book.end(); is(at("D4") + book.names["0 RATE"].means, "40One!$A$6", "a name after rows were put in");
    is(SheetCore::carried("SUM(A1:$B$2,C3)", 1, 1), "SUM(B2:$B$2,D4)", "a formula copied"); is(SheetCore::carried("A1", -1, 0), "#REF!", "copied off the sheet");
}

/** All that is kept of a book, for comparing one with another. */
static QString all(const SheetCore &b)
{
    QString o;
    for (const SheetP &p : b.sheets) {
        const Meta &m = p->meta;
        const auto map = [&](const char *n, const auto &q) { o += QLatin1String(n); for (auto i = q.begin(); i != q.end(); ++i) o += QStringLiteral(" %1:%2").arg(i.key()).arg(i.value()); o += u'\n'; };
        const auto look = [&](const Style &s) { return QStringLiteral("%1/%2/%3 %4%5%6%7%8 %9").arg(s.format, s.font).arg(s.size).arg(s.bold).arg(s.italic).arg(s.strike).arg(s.wrap).arg(s.underline).arg(s.ink, 0, 16)
            + QStringLiteral(" %1 %2%3 %4 %5 %6%7 %8 %9").arg(s.fill, 0, 16).arg(s.left.kind).arg(s.left.color, 0, 16).arg(s.right.kind).arg(s.top.kind).arg(s.bottom.kind).arg(s.h).arg(s.v).arg(s.indent * 1000 + s.turn); };
        o += m.name + QStringLiteral(" %1%2 %3 %4 %5 %6 %7\n").arg(m.hidden).arg(m.grid).arg(m.tab, 0, 16).arg(m.freezeRows).arg(m.freezeCols).arg(m.repeatRows).arg(m.across);
        map("widths", m.widths); map("heights", m.heights); map("hidden", m.hiddenRows); map("hidden", m.hiddenCols); map("links", m.links);
        for (const Box &x : m.merges) o += boxText(x) + u' ';
        for (const Rule &r : m.rules) { o += QStringLiteral("rule %1 %2 %3 %4 %5%6").arg(boxText(r.where.value(0))).arg(r.kind).arg(r.op, r.a.join(u'|')).arg(r.rank).arg(r.bottom) + look(r.look); for (const auto &x : r.stops) o += x.type + x.value + QString::number(x.color, 16); o += u'\n'; }
        for (const Check &c : m.checks) o += QStringLiteral("check %1 %2 %3 %4 %5 %6\n").arg(boxText(c.where.value(0)), c.type, c.op, c.a, c.b, c.words);
        if (m.filter.on) { o += QStringLiteral("filter ") + boxText(m.filter.box); for (auto i = m.filter.columns.begin(); i != m.filter.columns.end(); ++i) o += QStringLiteral(" %1 %2 %3%4").arg(i.key()).arg(i->values.join(u','), i->op1, i->v1); o += u'\n'; }
        for (const Chart &c : m.charts) { o += QStringLiteral("chart %1 %2 %3 %4 %5 %6 %7,%8 %9").arg(c.kind).arg(c.stacked).arg(c.title, c.xTitle, c.yTitle, c.legend).arg(c.r1).arg(c.c1).arg(c.x1) + QStringLiteral(" %1%2%3%4").arg(c.grid).arg(c.marks).arg(c.joined).arg(c.smooth); for (const ChartLine &l : c.lines) o += u' ' + l.name + u' ' + l.x + u' ' + l.y + QString::number(l.color, 16); o += u'\n'; }
        p->each({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, [&](int r, int c, Cell &x) { o += columnName(c) + QString::number(r + 1) + u' ' + b.typed(*p, r, c) + u' ' + show(x.value(), {}) + u' ' + look(b.style(b.styleAt(*p, r, c))) + (x.f ? QStringLiteral(" %1 %2").arg(x.f->implicit && x.f->arrays).arg(x.f->fixedRows) : QString()) + u'\n'; });
    }
    for (auto i = b.names.begin(); i != b.names.end(); ++i) o += b.nameText.value(i.key()) + u'=' + i->means + u'\n';
    return o;
}

static void files()
{
    fresh();
    SheetData *one = s;
    const SheetP two = book.addRaw(QStringLiteral("It's & <2>"));
    book.names.insert("0 RATE", {"One!$B$2", 0, false}); book.nameText.insert("0 RATE", "Rate");
    set("A1", "Text & <b> \"x\""); set("A2", " spaces "); set("A3", QString("two\nlines ") + QChar(0x1f600 >> 10 | 0) + QChar(7) + "_x0041_"); set("B2", "0.1"); set("B3", "=Rate*2"); set("B4", "=SUM('It''s & <2>'!A1:A2)"); set("B5", "=1/0"); set("B6", "TRUE");
    set("C1", "=SEQUENCE(3)"); set("D1", "=SUM(C1#)"); set("D2", "=LET(x,2,x*3)"); set("D3", "=XLOOKUP(2,C1:C3,C1:C3)&\"_xlfn.\""); set("D4", "=IPADD(\"10.0.0.1\",4)"); set("D5", "=TEXT(B2,\"0%\")"); set("D6", "=SUM((C1:C3>1)*C1:C3)");
    Style st; st.bold = true; st.fill = 0xff336699; st.ink = 0xffffffff; st.format = "#,##0.00 \"kr\""; st.top.kind = Edge::Double; st.top.color = 0xffff0000; st.h = Style::Center; st.v = Style::Top; st.wrap = true; st.turn = -30; st.font = "Inter"; st.size = 14; st.underline = 2;
    one->at(1, 1)->style = book.styleId(st);
    Style italic; italic.italic = true; italic.format = "yyyy-mm-dd";
    Meta m = one->meta;
    m.widths = {{0, 140}, {2, 33}}; m.heights = {{4, 40}}; m.hiddenRows = {{8, 1}}; m.hiddenCols = {{6, 1}}; m.merges = {{9, 0, 10, 2}}; m.freezeRows = 1; m.freezeCols = 2; m.tab = 0xff00aa00; m.grid = false; m.repeatRows = 1; m.across = true;
    m.colStyles = {{4, book.styleId(italic)}}; m.links = {{quint64(3) << 14, "https://example.org/?a=1&b=2"}, {quint64(4) << 14, "#'It''s & <2>'!A1"}};
    Rule r; r.where = {{0, 1, 9, 1}}; r.kind = Rule::Compare; r.op = "greaterThan"; r.a = QStringList{"$B$2"}; r.look.bold = true; r.look.fill = 0xffffcccc; m.rules << r;
    r.kind = Rule::Contains; r.op.clear(); r.a = QStringList{"a\"b"}; m.rules << r; r.kind = Rule::Scale; r.a.clear(); r.look = {}; r.stops = {{"min", {}, 0xffffffff}, {"max", {}, 0xff000000}}; m.rules << r;
    m.checks << Check{{{0, 6, 5, 6}}, "list", {}, "\"yes,no\"", {}, "No", "Only yes or no", {}, {}, {}, true, true, true, false};
    m.filter.on = true; m.filter.box = {0, 2, 3, 3}; m.filter.columns[1].some = true; m.filter.columns[1].values = QStringList{"3"};
    Chart c; c.id = 1; c.kind = Chart::Lines; c.title = "A & B"; c.xTitle = "x"; c.marks = true; c.joined = true; c.lines = {{"=One!$A$1", "One!$A$1:$A$3", "One!$C$1:$C$3", 0xff123456}}; m.charts << c; c.id = 2; c.kind = Chart::Points; c.joined = false; c.lines[0].color = 0; c.x1 = 5; m.charts << c; c.id = 3; c.lines[0].color = 0xff654321; c.x1 = 9; m.charts << c;
    one->meta = m;
    s = two.get(); set("A1", "3"); set("A2", "2026-03-01"); two->meta.hidden = true;
    book.recalc(true);
    s = one; is(at("B4") + " " + at("D2") + " " + at("D6"), "46085 6 5", "the book before it is saved");
    const QString was = all(book);
    QTemporaryDir dir; const QString path = dir.filePath("a.xlsx");
    QString why; QByteArray b = writeXlsx(book, &why);
    { QFile f(path); if (!f.open(QFile::WriteOnly)) return; f.write(b); }
    SheetCore back; QStringList losses;
    is(readXlsx(path, back, &losses), "", "opening what was saved"); is(losses.join(u','), "", "and nothing of it is lost");
    const QStringList x = was.split(u'\n'), y = all(back).split(u'\n');
    for (int i = 0; i < qMax(x.size(), y.size()); ++i) is(y.value(i), x.value(i), "saved and opened again");
    // Files that mean harm, or are cut off somewhere.
    int opened = 0;
    for (int i = 0; i < 60; ++i) {
        QByteArray h = b;
        if (i < 20) h.truncate(int(b.size()) * i / 20); else for (int k = 0; k < 4; ++k) h[(i * 7919 + k * 104729) % h.size()] = char(i * 31 + k);
        { QFile f(path); if (!f.open(QFile::WriteOnly)) return; f.write(h); }
        opened += readXlsx(path, back, &losses).isEmpty();
    }
    const auto with = [&](const QString &name, const QByteArray &sheet) {
        const QByteArray types = "<Types/>", rel = "<Relationships><Relationship Id=\"r1\" Type=\"x/officeDocument\" Target=\"w.xml\"/></Relationships>", rels = "<Relationships><Relationship Id=\"r1\" Type=\"x/worksheet\" Target=\"s.xml\"/></Relationships>";
        const QByteArray w = "<workbook xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets><sheet name=\"A\" r:id=\"r1\"/></sheets></workbook>";
        { QFile f(path); if (!f.open(QFile::WriteOnly)) return; f.write(Zip::pack({{"[Content_Types].xml", types}, {"_rels/.rels", rel}, {"w.xml", w}, {"_rels/w.xml.rels", rels}, {"s.xml", sheet}})); }
        losses.clear();
        const QString why = readXlsx(path, back, &losses);
        is(why + (back.sheets.empty() || !back.sheets[0]->at(0, 0) ? QString() : back.typed(*back.sheets[0], 0, 0)), name, QString::fromLatin1(sheet.left(80)));
    };
    const auto cell = [](const QByteArray &x) { return "<worksheet><sheetData><row r=\"1\">" + x + "</row></sheetData></worksheet>"; };
    with("5", cell("<c r=\"A1\"><v>5</v></c>")); with("The file is damaged", cell("<c r=\"A99999999999\"><v>5</v></c>")); with("The file is damaged", cell("<c r=\"ZZZZZZ1\"><v>5</v></c>")); with("The file is damaged", "<worksheet><sheetData>");
    with("The file is damaged", "<!DOCTYPE a [<!ENTITY b \"c\">]><worksheet><sheetData><row r=\"1\"><c r=\"A1\" t=\"str\"><v>&b;</v></c></row></sheetData></worksheet>");
    with("7", cell("<c r=\"A1\"><f>[1]Other!A1+1</f><v>7</v></c>")); is(QString::number(losses.size()), "1", "a link to another file is said"); with("7", cell("<c r=\"A1\"><f>SUM((</f><v>7</v></c>")); with("=_xlfn.NEWER(1)", cell("<c r=\"A1\"><f>_xlfn.NEWER(1)</f><v>7</v></c>")); is(QString::number(back.sheets[0]->at(0, 0)->n), "7", "keeps the value of what it does not know");
    with("=SEQUENCE(1048576,16384)", cell("<c r=\"A1\"><f t=\"array\" ref=\"A1:XFD1048576\">_xlfn._xlws.SEQUENCE(1048576,16384)</f></c>"));
}

static void lists()
{
    const auto read = [](const QByteArray &b) {
        SheetCore book; TextKind k; QStringList lost;
        const QString why = readText(b, "a.csv", book, &k, &lost);
        if (!why.isEmpty()) return why;
        const SheetData &s = *book.sheets[0];
        int rows = 0, cols = 0;
        s.used(&rows, &cols);
        QStringList out;
        for (int r = 0; r < rows; ++r) { QStringList l; for (int c = 0; c < cols; ++c) l << book.shown(s, r, c) + (s.at(r, c) && s.at(r, c)->kind == Value::Number ? "#" : ""); out << l.join(u'|'); }
        return out.join(u'/') + " " + k.encoding + " " + (k.between == u'\t' ? "tab" : QString(k.between));
    };
    is(read("a,b\n1,\"x, \"\"y\"\"\"\n"), "a|b/1#|x, \"y\" UTF-8 ,", "commas");
    is(read("a\tb\n1.5\t2025-03-09\n"), "a|b/1.5#|2025-03-09# UTF-8 tab", "tabs");
    is(read("N;B;D;Nr\nM\xfcller;1.234,50;09.03.2025;007\nG;-3,2;10.03.2025;008\n"), QString::fromUtf8("N|B|D|Nr/M\u00fcller|1234.5#|09.03.2025#|007/G|-3.2#|10.03.2025#|008 Windows-1252 ;"), "semicolons, commas in numbers, Latin letters");
    is(read(QByteArray("\xff\xfe") + QByteArray("a\0,\0b\0\n\0", 8)), "a|b UTF-16LE ,", "two bytes a letter");
    is(read("=1+1,+49,@x\n"), "=1+1|+49|@x UTF-8 ,", "nothing in it runs");
    is(read("\"never closed,1\n2,3"), "never closed,1\n2,3 UTF-8 ,", "a quote that never ends");
    is(QString::number(tableOf("<p><table><tr><td>1<td colspan=2>a &amp; b</tr><tr><th>x</th></tr></table>").size()), "2", "rows of a web page");
    is(tableOf("<table><tr><td>1<td>a &amp; b").value(0).join(u'|'), "1|a & b", "and what is in them");
    is(joinText({"a", "b\tc", "d\"e"}, u'\t'), "a\t\"b\tc\"\t\"d\"\"e\"", "copied for others");
    // A column that is divided by its own sum, and has to notice when that changes.
    fresh();
    set("A1", "=SEQUENCE(200)");
    for (int i = 1; i <= 200; ++i) set(qPrintable("B" + QString::number(i)), "=A" + QString::number(i) + "/SUM(A$1:A$200)*COUNTIF(A$1:A$200,\">100\")");
    is(at("B200"), QString::number(200.0 * 100 / 20100, 'g', 15), "one sum for all of them"); set("A1", "=SEQUENCE(200)*2"); is(at("B200"), QString::number(400.0 * 150 / 40200, 'g', 15), "and again after a change");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    formulas();
    depending();
    changing();
    files();
    lists();
    std::printf("%d of %d right\n", tried - bad, tried);
    return bad ? 1 : 0;
}
