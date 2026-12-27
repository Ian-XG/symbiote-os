#include "SheetCore.h"

#include <algorithm>

/* Changing a book so that it can be changed back. Every change is written down
 * as what was there and what is there now; coming and going of rows is written
 * down as that, with the formulas it took something from. */

static constexpr qint64 KEEP = 3000000;             // cells remembered in all steps together

void SheetCore::begin(const QString &what)
{
    if (m_deep++)
        return;
    m_open = {};
    m_open.what = what;
}

SheetCore::Act &SheetCore::act(Act::Kind k, int sheet)
{
    if (k != Act::Cells || m_open.acts.empty() || m_open.acts.back().kind != Act::Cells || m_open.acts.back().sheet != sheet) {
        m_open.acts.emplace_back();
        m_open.acts.back().kind = k;
        m_open.acts.back().sheet = sheet;
    }
    return m_open.acts.back();
}

bool SheetCore::end()
{
    if (--m_deep)
        return false;
    if (m_open.acts.empty())
        return false;
    recalc();
    while (m_steps.size() > m_at) {
        m_kept -= m_steps.last().cost;
        m_steps.removeLast();
    }
    m_open.id = ++m_stepIds;
    for (const Act &a : m_open.acts)
        m_open.cost += qint64(a.cells.size() + a.lost.size()) + 50;
    m_kept += m_open.cost;
    m_steps << std::move(m_open);
    m_open = {};
    while (m_steps.size() > 1 && (m_kept > KEEP || m_steps.size() > 1000)) {
        m_kept -= m_steps.first().cost;
        m_steps.removeFirst();
    }
    m_at = m_steps.size();
    return true;
}

void SheetCore::put(SheetData &s, int r, int c, const Content &x)
{
    Content was = content(s, r, c);
    if (was == x)
        return;
    putRaw(s, r, c, x);
    act(Act::Cells, s.id).cells.push_back({r, c, std::move(was), x});
}

void SheetCore::setMeta(SheetData &s, const Meta &m)
{
    Act &a = act(Act::Metas, s.id);
    a.before = s.meta;
    a.after = m;
    s.meta = m;
}

void SheetCore::rethinkNames()
{
    ++m_nameTurn;
    eachFormula([this](SheetData &s, int r, int c, Cell &x) {
        if (x.f->t->named)
            reread(s, r, c, x, formulaText(*x.f, r, c));
    });
    linkAll();
    m_allDirty = true;
}

void SheetCore::reread(SheetData &s, int r, int c, Cell &x, const QString &text)
{
    x.f->t = intern(text, s.id, r, c);
    if (x.f->kept && x.f->t->ast && !x.f->t->strange)
        x.f->kept = false;
}

void SheetCore::setNames(const QMap<QString, Name> &n, const QMap<QString, QString> &text)
{
    Act &a = act(Act::Names, 0);
    a.hadNames = names, a.hadText = nameText;
    a.hasNames = names = n;
    a.hasText = nameText = text;
    rethinkNames();
}

/** False if what it means has gone. */
bool SheetCore::move(Ref &r, bool rows, int at, int n)
{
    if (rows ? r.wholeCols : r.wholeRows)
        return true;
    int &a = rows ? r.r1 : r.c1, &b = rows ? r.r2 : r.c2;
    const int most = rows ? MAX_ROWS : MAX_COLS;
    if (n > 0) {
        if (a >= at) a += n;
        if (b >= at) b += n;
        if (a >= most) return false;
        b = qMin(b, most - 1);
        return true;
    }
    const int k = -n;
    if (a >= at && b < at + k)
        return false;
    a = a < at ? a : a < at + k ? at : a - k;
    b = b < at ? b : b < at + k ? at - 1 : b - k;
    return true;
}

void SheetCore::moveCells(SheetData &s, bool rows, int at, int n)
{
    s.usedKnown = false;
    m_index.clear();
    if (!rows) {
        auto &v = s.cols;
        if (at >= int(v.size()))
            return;
        if (n > 0) {
            std::vector<SheetData::Column> more(static_cast<size_t>(n));
            v.insert(v.begin() + at, std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
            if (v.size() > size_t(MAX_COLS)) v.resize(size_t(MAX_COLS));
        } else {
            v.erase(v.begin() + at, v.begin() + qMin(int(v.size()), at - n));
        }
        return;
    }
    for (SheetData::Column &col : s.cols) {
        const int first = SheetData::from(col, at / SheetData::DEEP);
        std::vector<std::pair<int, Cell>> moved;
        for (size_t i = size_t(first); i < col.chunks.size(); ++i)
            for (int k = 0; k < SheetData::DEEP; ++k) {
                const int r = col.chunks[i].first * SheetData::DEEP + k;
                Cell &x = col.chunks[i].second->cells[k];
                if (r < at || x.blank()) continue;
                if (n > 0 || r >= at - n) moved.emplace_back(r + n, std::move(x));
                x = Cell();
            }
        ++col.stamp;
        // Those that are empty now.
        while (int(col.chunks.size()) > first + 1) { col.chunks.pop_back(); --s.count; }
        const int c = int(&col - s.cols.data());
        for (auto &m : moved)
            if (m.first < MAX_ROWS) s.make(m.first, c) = std::move(m.second);
    }
}

void SheetCore::shiftRaw(SheetData &on, bool rows, int at, int n, std::vector<Act::Lost> *lost)
{
    struct New { SheetData *s; int r, c; QString text; };
    std::vector<New> all;
    const int past = n > 0 ? at : at - n;           // the first that moves
    const QString called = on.meta.name;
    eachFormula([&](SheetData &s, int r, int c, Cell &x) {
        const bool own = &s == &on, moves = own && (rows ? r : c) >= past;
        const Template &t = *x.f->t;
        bool same = true, takes = false;
        for (Ref q : t.refs) {
            const bool here = q.sheet.isEmpty() ? own : !q.sheet.compare(called, Qt::CaseInsensitive);
            const bool fixed1 = rows ? q.ar1 : q.ac1, fixed2 = rows ? q.ar2 : q.ac2;
            if (!settled(&q, r - t.r, c - t.c)) { same = false; continue; }
            const int a = rows ? q.r1 : q.c1, b = rows ? q.r2 : q.c2;
            if (rows ? q.wholeCols : q.wholeRows) continue;
            if (!here) same = same && (!moves || (fixed1 && fixed2));
            else if (a >= past) same = same && moves && !fixed1 && !fixed2;
            else if (b < at) same = same && (!moves || (fixed1 && fixed2));
            else same = false;
            takes = takes || (here && n < 0 && a < past && b >= at);
        }
        if (same && !t.named && t.ast) return;
        const QString was = formulaText(*x.f, r, c);
        if (takes && lost) lost->push_back({s.id, r, c, content(s, r, c)});
        const QString text = rewriteFormula(was, [&](Ref &q) {
            const bool here = q.sheet.isEmpty() ? own : !q.sheet.compare(called, Qt::CaseInsensitive);
            return !here || move(q, rows, at, n);
        });
        all.push_back({&s, moves && rows ? r + n : r, moves && !rows ? c + n : c, text});
    });
    moveCells(on, rows, at, n);
    for (const New &x : all)
        if (Cell *y = x.s->at(x.r, x.c); y && y->f)
            reread(*x.s, x.r, x.c, *y, x.text);
    linkAll();
    m_changed.clear();
    m_allDirty = true;
}

QString SheetCore::movedText(const QString &f, const SheetData &own, const SheetData &on, bool rows, int at, int n) const
{
    return rewriteFormula(f, [&](Ref &q) {
        const bool here = q.sheet.isEmpty() ? &own == &on : !q.sheet.compare(on.meta.name, Qt::CaseInsensitive);
        return !here || move(q, rows, at, n);
    });
}

template<class V> static QMap<int, V> along(const QMap<int, V> &m, int at, int n)
{
    QMap<int, V> out;
    for (auto i = m.begin(); i != m.end(); ++i) {
        if (i.key() < at) out.insert(out.end(), i.key(), i.value());
        else if (n > 0 || i.key() >= at - n) out.insert(out.end(), i.key() + n, i.value());
    }
    return out;
}

static bool moveBox(Box *b, bool rows, int at, int n)
{
    Ref r;
    r.r1 = b->r1, r.r2 = b->r2, r.c1 = b->c1, r.c2 = b->c2;
    if (!SheetCore::move(r, rows, at, n))
        return false;
    *b = {r.r1, r.c1, r.r2, r.c2};
    return true;
}
static void moveBoxes(QList<Box> *v, bool rows, int at, int n)
{
    v->erase(std::remove_if(v->begin(), v->end(), [&](Box &b) { return !moveBox(&b, rows, at, n); }), v->end());
}

/** What a sheet knows besides its cells, after rows of `on` have come or gone. */
Meta SheetCore::moved(const SheetData &own, const SheetData &on, bool rows, int at, int n) const
{
    Meta m = own.meta;
    for (Chart &c : m.charts)
        for (ChartLine &l : c.lines)
            for (QString *f : {&l.name, &l.x, &l.y})
                *f = movedText(*f, own, on, rows, at, n);
    for (Rule &r : m.rules)
        for (QString &f : r.a) f = movedText(f, own, on, rows, at, n);
    for (Check &c : m.checks)
        for (QString *f : {&c.a, &c.b}) *f = movedText(*f, own, on, rows, at, n);
    if (&own != &on)
        return m;
    if (rows) {
        m.heights = along(m.heights, at, n);
        m.grown = along(m.grown, at, n);
        m.rowStyles = along(m.rowStyles, at, n);
        m.hiddenRows = along(m.hiddenRows, at, n);
    } else {
        m.widths = along(m.widths, at, n);
        m.colStyles = along(m.colStyles, at, n);
        m.hiddenCols = along(m.hiddenCols, at, n);
    }
    int &freeze = rows ? m.freezeRows : m.freezeCols;
    if (at < freeze) freeze = n > 0 ? freeze + n : qMax(at, freeze + n);
    moveBoxes(&m.merges, rows, at, n);
    m.merges.erase(std::remove_if(m.merges.begin(), m.merges.end(), [](const Box &b) { return b.rows() == 1 && b.cols() == 1; }), m.merges.end());
    for (Rule &r : m.rules) moveBoxes(&r.where, rows, at, n);
    for (Check &c : m.checks) moveBoxes(&c.where, rows, at, n);
    m.rules.erase(std::remove_if(m.rules.begin(), m.rules.end(), [](const Rule &r) { return r.where.isEmpty(); }), m.rules.end());
    m.checks.erase(std::remove_if(m.checks.begin(), m.checks.end(), [](const Check &c) { return c.where.isEmpty(); }), m.checks.end());
    if (m.filter.on) {
        const int left = m.filter.box.c1;
        if (!moveBox(&m.filter.box, rows, at, n)) {
            m.filter = {};
        } else if (!rows && at > left) {
            m.filter.columns = along(m.filter.columns, at - left, n);
        }
    }
    QMap<quint64, QString> links;
    for (auto i = m.links.begin(); i != m.links.end(); ++i) {
        Box b{int(i.key() >> 14), int(i.key() & 0x3fff), int(i.key() >> 14), int(i.key() & 0x3fff)};
        if (moveBox(&b, rows, at, n)) links.insert(quint64(b.r1) << 14 | quint64(b.c1), i.value());
    }
    m.links = links;
    for (Chart &c : m.charts) {
        const auto one = [&](int &a, double &x) {
            if (n > 0) { if (a >= at) a += n; }
            else if (a >= at - n) a += n;
            else if (a >= at) { a = at; x = 0; }
        };
        one(rows ? c.r1 : c.c1, rows ? c.y1 : c.x1);
        one(rows ? c.r2 : c.c2, rows ? c.y2 : c.x2);
        if (rows ? c.r2 < c.r1 + 2 : c.c2 < c.c1 + 1) { if (rows) c.r2 = c.r1 + 6; else c.c2 = c.c1 + 3; }
    }
    return m;
}

bool SheetCore::shift(SheetData &s, bool rows, int at, int n)
{
    if (!n || at < 0)
        return false;
    int ur = 0, uc = 0;
    s.used(&ur, &uc, true);
    if (n > 0 && (rows ? ur + n > MAX_ROWS && at < ur : uc + n > MAX_COLS && at < uc))
        return false;                       // something would fall off the end
    if (n < 0) {
        std::vector<std::pair<int, int>> gone;
        s.each(rows ? Box{at, 0, at - n - 1, MAX_COLS - 1} : Box{0, at, MAX_ROWS - 1, at - n - 1},
               [&](int r, int c, Cell &) { gone.emplace_back(r, c); });
        for (const auto &g : gone)
            put(s, g.first, g.second, {});
    }
    std::vector<std::pair<SheetP, Meta>> metas;
    for (const SheetP &x : sheets)
        if (x.get() == &s || !x->meta.charts.isEmpty() || !x->meta.rules.isEmpty() || !x->meta.checks.isEmpty())
            metas.emplace_back(x, moved(*x, s, rows, at, n));
    QMap<QString, Name> now = names;
    bool other = false;
    for (Name &x : now) {
        const QString t = movedText(x.means, SheetData(), s, rows, at, n);
        other = other || t != x.means;
        x.means = t;
    }
    std::vector<Act::Lost> lost;
    shiftRaw(s, rows, at, n, n < 0 ? &lost : nullptr);
    Act &a = act(Act::Shift, s.id);
    a.rows = rows, a.at = at, a.n = n;
    a.lost = std::move(lost);
    for (const auto &m : metas)
        setMeta(*m.first, m.second);
    if (other)
        setNames(now, nameText);
    return true;
}

void SheetCore::renameRaw(SheetData &on, const QString &name)
{
    const QString was = on.meta.name;
    const auto re = [&](const QString &f) {
        return rewriteFormula(f, [&](Ref &q) { if (!q.sheet.isEmpty() && !q.sheet.compare(was, Qt::CaseInsensitive)) q.sheet = name; return true; });
    };
    for (Name &x : names) x.means = re(x.means);
    ++m_nameTurn;
    on.meta.name = name;
    nameSheets();
    for (const SheetP &s : sheets) {
        for (Chart &c : s->meta.charts) for (ChartLine &l : c.lines) for (QString *f : {&l.name, &l.x, &l.y}) *f = re(*f);
        for (Rule &r : s->meta.rules) for (QString &f : r.a) f = re(f);
        for (Check &c : s->meta.checks) for (QString *f : {&c.a, &c.b}) *f = re(*f);
    }
    eachFormula([&](SheetData &s, int r, int c, Cell &x) {
        bool other = x.f->t->named || !x.f->t->ast;
        for (const Ref &q : x.f->t->refs) other = other || !q.sheet.isEmpty();
        if (other) reread(s, r, c, x, re(formulaText(*x.f, r, c)));
    });
    linkAll();
    m_allDirty = true;
}

void SheetCore::rename(SheetData &s, const QString &name)
{
    if (name == s.meta.name)
        return;
    Act &a = act(Act::Rename, s.id);
    a.from = s.meta.name, a.to = name;
    renameRaw(s, name);
}

void SheetCore::addSheet(const SheetP &s, int at)
{
    Act &a = act(Act::Sheets, 0);
    a.had = sheets;
    sheets.insert(sheets.begin() + qBound(0, at, int(sheets.size())), s);
    a.has = sheets;
    nameSheets();
    linkAll();
    m_allDirty = true;
}

void SheetCore::removeSheet(int at)
{
    if (at < 0 || at >= int(sheets.size()) || sheets.size() < 2)
        return;
    const SheetP gone = sheets[size_t(at)];
    const QString name = gone->meta.name;
    const auto without = [&](const QString &f) { return rewriteFormula(f, [&](Ref &q) { return q.sheet.compare(name, Qt::CaseInsensitive) != 0; }); };
    struct New { SheetData *s; int r, c; Content x; };
    std::vector<New> all;
    eachFormula([&](SheetData &s, int r, int c, Cell &x) {
        if (&s == gone.get()) return;
        bool uses = false;
        for (const Ref &q : x.f->t->refs) uses = uses || !q.sheet.compare(name, Qt::CaseInsensitive);
        if (!uses) return;
        Content y = content(s, r, c);
        y.s = without(y.s);
        all.push_back({&s, r, c, y});
    });
    for (const New &n : all)
        put(*n.s, n.r, n.c, n.x);
    auto now = names;
    for (Name &n : now) n.means = without(n.means);
    if (std::any_of(names.begin(), names.end(), [&](const Name &n) { return without(n.means) != n.means; }))
        setNames(now, nameText);
    Act &a = act(Act::Sheets, 0);
    a.had = sheets;
    sheets.erase(sheets.begin() + at);
    a.has = sheets;
    nameSheets();
    linkAll();
    m_allDirty = true;
}

void SheetCore::moveSheet(int from, int to)
{
    const int n = int(sheets.size());
    if (from == to || from < 0 || to < 0 || from >= n || to >= n)
        return;
    Act &a = act(Act::Sheets, 0);
    a.had = sheets;
    const SheetP s = sheets[size_t(from)];
    sheets.erase(sheets.begin() + from);
    sheets.insert(sheets.begin() + to, s);
    a.has = sheets;
}

SheetP SheetCore::copySheet(const SheetData &from)
{
    auto s = std::make_shared<SheetData>();
    s->id = m_nextId++;
    s->meta = from.meta;
    s->meta.name = freeSheetName(from.meta.name);
    // What a chart shows is on the new sheet too.
    const auto own = [&](QString &f) {
        f = rewriteFormula(f, [&](Ref &q) { if (!q.sheet.compare(from.meta.name, Qt::CaseInsensitive)) q.sheet = s->meta.name; return true; });
    };
    for (Chart &c : s->meta.charts) for (ChartLine &l : c.lines) for (QString *f : {&l.name, &l.x, &l.y}) own(*f);
    from.each({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, [&](int r, int c, Cell &x) {
        Cell &y = s->make(r, c);
        y.style = x.style;
        if (x.spilt) return;
        y.set(x.value());
        if (x.f) {
            y.f = std::make_unique<Formula>(*x.f);
            y.f->state = Formula::Clean;
            y.f->rows = y.f->cols = 1;
            y.f->noScan = false;
        }
    });
    m_byId.resize(size_t(m_nextId) + 1, nullptr);
    return s;
}

// ── back and forth ──────────────────────────────────────────────────────────
void SheetCore::apply(Act &a, bool back)
{
    const SheetP on = byId(a.sheet);
    switch (a.kind) {
    case Act::Cells:
        if (!on) return;
        if (back) for (auto i = a.cells.rbegin(); i != a.cells.rend(); ++i) putRaw(*on, i->r, i->c, i->before);
        else for (const Change &x : a.cells) putRaw(*on, x.r, x.c, x.after);
        return;
    case Act::Metas:
        if (on) on->meta = back ? a.before : a.after;
        return;
    case Act::Shift:
        if (!on) return;
        shiftRaw(*on, a.rows, a.at, back ? -a.n : a.n, nullptr);
        if (back)
            for (const Act::Lost &l : a.lost)
                if (const SheetP s = byId(l.sheet)) putRaw(*s, l.r, l.c, l.before);
        return;
    case Act::Rename:
        if (on) renameRaw(*on, back ? a.from : a.to);
        return;
    case Act::Sheets:
        sheets = back ? a.had : a.has;
        nameSheets();
        ++m_nameTurn;
        linkAll();
        m_allDirty = true;
        return;
    case Act::Names:
        names = back ? a.hadNames : a.hasNames;
        nameText = back ? a.hadText : a.hasText;
        rethinkNames();
        return;
    }
}

static void about(int *sheet, Box *box, int s, const Box &b)
{
    if (*sheet && *sheet != s) return;
    if (!*sheet) { *sheet = s; *box = b; return; }
    *box = {qMin(box->r1, b.r1), qMin(box->c1, b.c1), qMax(box->r2, b.r2), qMax(box->c2, b.c2)};
}

bool SheetCore::undo(int *sheet, Box *box)
{
    if (!canUndo() || m_deep)
        return false;
    *sheet = 0;
    Step &s = m_steps[--m_at];
    for (auto i = s.acts.rbegin(); i != s.acts.rend(); ++i) {
        apply(*i, true);
        for (const Change &x : i->cells) about(sheet, box, i->sheet, {x.r, x.c, x.r, x.c});
        if (i->kind == Act::Shift) about(sheet, box, i->sheet, i->rows ? Box{i->at, 0, i->at + std::abs(i->n) - 1, MAX_COLS - 1} : Box{0, i->at, MAX_ROWS - 1, i->at + std::abs(i->n) - 1});
    }
    recalc();
    return true;
}

bool SheetCore::redo(int *sheet, Box *box)
{
    if (!canRedo() || m_deep)
        return false;
    *sheet = 0;
    Step &s = m_steps[m_at++];
    for (Act &a : s.acts) {
        apply(a, false);
        for (const Change &x : a.cells) about(sheet, box, a.sheet, {x.r, x.c, x.r, x.c});
        if (a.kind == Act::Shift && a.n > 0) about(sheet, box, a.sheet, a.rows ? Box{a.at, 0, a.at + a.n - 1, MAX_COLS - 1} : Box{0, a.at, MAX_ROWS - 1, a.at + a.n - 1});
    }
    recalc();
    return true;
}
