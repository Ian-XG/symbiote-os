#include "SheetCore.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

// ── small things ────────────────────────────────────────────────────────────
bool Style::operator==(const Style &o) const
{
    return format == o.format && font == o.font && size == o.size && bold == o.bold && italic == o.italic
        && strike == o.strike && wrap == o.wrap && underline == o.underline && ink == o.ink && fill == o.fill
        && left == o.left && right == o.right && top == o.top && bottom == o.bottom && h == o.h && v == o.v
        && indent == o.indent && turn == o.turn;
}

size_t qHash(const Style &s, size_t seed)
{
    const auto edge = [](const Edge &e) { return quint64(e.kind) << 32 | e.color; };
    return qHashMulti(seed, s.format, s.font, s.size, s.bold, s.italic, s.strike, s.wrap, s.underline, s.ink, s.fill,
                      edge(s.left), edge(s.right), edge(s.top), edge(s.bottom), int(s.h), int(s.v), s.indent, s.turn);
}

Value Cell::value() const
{
    Value v;
    v.kind = Value::Kind(kind);
    v.n = n;
    v.s = s;
    return v;
}

Content Content::of(const Value &v, int style)
{
    Content c;
    c.style = style;
    c.n = v.n;
    c.s = v.s;
    c.kind = v.kind == Value::Number ? Number : v.kind == Value::Text ? Text : v.kind == Value::Bool ? Bool
        : v.kind == Value::Error ? Error : Empty;
    return c;
}

bool Content::operator==(const Content &o) const
{
    return kind == o.kind && style == o.style && s == o.s && n == o.n && implicit == o.implicit
        && fixedRows == o.fixedRows && fixedCols == o.fixedCols;
}

QString boxText(const Box &b)
{
    const QString a = columnName(b.c1) + QString::number(b.r1 + 1), z = columnName(b.c2) + QString::number(b.r2 + 1);
    return a == z ? a : a + u':' + z;
}

QList<Box> boxesOf(const QString &s)
{
    QList<Box> out;
    for (const QString &one : s.split(u' ', Qt::SkipEmptyParts)) {
        const QList<Piece> p = pieces(one);
        if (p.size() == 1 && p[0].kind == Piece::Reference)
            out << Box{p[0].ref.r1, p[0].ref.c1, p[0].ref.r2, p[0].ref.c2};
        if (out.size() > 20000)
            break;
    }
    return out;
}

// ── a sheet ─────────────────────────────────────────────────────────────────
int SheetData::from(const Column &col, int chunk)
{
    return int(std::lower_bound(col.chunks.begin(), col.chunks.end(), chunk,
                                [](const auto &a, int k) { return a.first < k; }) - col.chunks.begin());
}

SheetData::Chunk *SheetData::chunkOf(int r, int c) const
{
    if (c < 0 || c >= int(cols.size()) || r < 0)
        return nullptr;
    const Column &col = cols[size_t(c)];
    const int i = from(col, r / DEEP);
    return i < int(col.chunks.size()) && col.chunks[size_t(i)].first == r / DEEP ? col.chunks[size_t(i)].second.get() : nullptr;
}

const Cell *SheetData::at(int r, int c) const
{
    const Chunk *k = chunkOf(r, c);
    return k ? &k->cells[r % DEEP] : nullptr;
}

Cell &SheetData::make(int r, int c)
{
    if (c >= int(cols.size()))
        cols.resize(size_t(c) + 1);
    Column &col = cols[size_t(c)];
    const int i = from(col, r / DEEP);
    if (i == int(col.chunks.size()) || col.chunks[size_t(i)].first != r / DEEP) {
        col.chunks.emplace(col.chunks.begin() + i, r / DEEP, std::make_unique<Chunk>());
        ++count;
    }
    return col.chunks[size_t(i)].second->cells[r % DEEP];
}

void SheetData::used(int *rows, int *columns, bool looks) const
{
    if (!looks && usedKnown) {
        *rows = usedRows, *columns = usedCols;
        return;
    }
    int r = 0, k = 0;
    for (size_t c = 0; c < cols.size(); ++c)
        for (auto i = cols[c].chunks.rbegin(); i != cols[c].chunks.rend(); ++i) {
            int last = DEEP - 1;
            while (last >= 0 && !(looks ? !i->second->cells[last].blank() : i->second->cells[last].holds()))
                --last;
            if (last < 0)
                continue;
            r = qMax(r, i->first * DEEP + last + 1);
            k = int(c) + 1;
            break;
        }
    if (!looks) {
        usedRows = r, usedCols = k;
        usedKnown = true;
    }
    *rows = r, *columns = k;
}

int SheetData::leap(int r, int c, int dr, int dc) const
{
    const int d = dr + dc, end = dr ? MAX_ROWS - 1 : MAX_COLS - 1;
    int rows = 0, wide = 0;
    used(&rows, &wide);
    const auto is = [&](int i) { return dr ? full(i, c) : full(r, i); };
    int i = dr ? r : c;
    const int last = dr ? rows : wide;          // nothing is behind this
    if (i + d < 0 || i + d > end)
        return i;
    if (is(i) && is(i + d)) {
        while (i + d >= 0 && i + d <= end && is(i + d)) i += d;
        return i;
    }
    for (i += d; i > 0 && i < end; i += d) {
        if (d > 0 && i >= last) return end;
        if (d < 0 && i > last) i = last;
        if (is(i)) return i;
    }
    return i;
}

const Box *SheetData::mergeAt(int r, int c) const
{
    for (const Box &b : meta.merges)
        if (b.has(r, c))
            return &b;
    return nullptr;
}

// ── the book ────────────────────────────────────────────────────────────────
SheetCore::SheetCore()
{
    m_styles.push_back(Style());
    m_styleIds.insert(Style(), 0);
}
SheetCore::~SheetCore() = default;

void SheetCore::clear()
{
    sheets.clear();
    names.clear();
    nameText.clear();
    font = QStringLiteral("Calibri");
    size = 11;
    shownSheet = 0;
    m_styles.assign(1, Style());
    m_styleIds.clear();
    m_styleIds.insert(Style(), 0);
    m_templates.clear();
    m_byId.clear();
    m_nextId = 1;
    for (int i : {0, 1}) { m_links[i].clear(); m_fresh[i].clear(); }
    memset(m_levels, 0, sizeof m_levels);
    m_restless.clear(); m_changed.clear(); m_dirty.clear(); m_anchors.clear(); m_blocked.clear();
    m_index.clear();
    m_open = {};
    m_deep = 0;
    forgetSteps();
    nameSheets();
}

void SheetCore::nameSheets()
{
    m_sheetIds.clear();
    std::fill(m_byId.begin(), m_byId.end(), nullptr);
    m_byId.resize(size_t(m_nextId) + 1, nullptr);
    for (const SheetP &s : sheets) {
        m_sheetIds.insert(s->meta.name.toLower(), s->id);
        m_byId[size_t(s->id)] = s.get();
    }
}

SheetP SheetCore::addRaw(const QString &name)
{
    auto s = std::make_shared<SheetData>();
    s->id = m_nextId++;
    s->meta.name = name;
    sheets.push_back(s);
    nameSheets();
    return s;
}

SheetP SheetCore::byId(int id) const
{
    for (const SheetP &s : sheets)
        if (s->id == id)
            return s;
    return {};
}

int SheetCore::indexOf(const QString &name) const
{
    for (size_t i = 0; i < sheets.size(); ++i)
        if (!sheets[i]->meta.name.compare(name, Qt::CaseInsensitive))
            return int(i);
    return -1;
}

QString SheetCore::badSheetName(const QString &name, int except) const
{
    if (name.trimmed().isEmpty())
        return QStringLiteral("It needs a name");
    if (name.size() > 31)
        return QStringLiteral("A name can have 31 letters at most");
    static const QRegularExpression no(QStringLiteral("[\\[\\]:*?/\\\\]"));
    if (name.contains(no) || name.startsWith(u'\'') || name.endsWith(u'\''))
        return QStringLiteral("A name cannot have : \\ / ? * [ ] in it");
    const int at = indexOf(name);
    return at >= 0 && at != except ? QStringLiteral("There is a sheet of that name") : QString();
}

QString SheetCore::freeSheetName(const QString &like) const
{
    if (badSheetName(like).isEmpty())
        return like;
    static const QRegularExpression tail(QStringLiteral(" ?\\(?\\d+\\)?$"));
    const QString base = QString(like).remove(tail);
    for (int i = 2;; ++i) {
        const QString n = QString::number(i), s = (base.isEmpty() ? QStringLiteral("Sheet") : base).left(30 - n.size()) + u' ' + n;
        if (badSheetName(s).isEmpty() || i > 100000)
            return s;
    }
}

int SheetCore::styleId(const Style &s)
{
    const auto i = m_styleIds.constFind(s);
    if (i != m_styleIds.constEnd())
        return *i;
    m_styles.push_back(s);
    m_styleIds.insert(s, int(m_styles.size()) - 1);
    return int(m_styles.size()) - 1;
}

int SheetCore::styleAt(const SheetData &s, int r, int c) const
{
    if (const Cell *x = s.at(r, c); x && x->style >= 0)
        return x->style;
    if (const auto i = s.meta.rowStyles.constFind(r); i != s.meta.rowStyles.constEnd())
        return *i;
    if (const auto i = s.meta.colStyles.constFind(c); i != s.meta.colStyles.constEnd())
        return *i;
    return 0;
}

// ── formulas ────────────────────────────────────────────────────────────────
NodeP SheetCore::parse(const QString &text, QString *why, int sheet) const
{
    return parseFormula(text, why, [this, sheet](const QString &n, QString *means) {
        auto i = names.constFind(QString::number(sheet) + u' ' + n.toUpper());
        if (i == names.constEnd())
            i = names.constFind(QStringLiteral("0 ") + n.toUpper());
        if (i == names.constEnd())
            return false;
        // The same place wherever it is used from.
        *means = rewriteFormula(i->means, [](Ref &r) { r.ar1 = r.ar2 = r.ac1 = r.ac2 = true; return true; });
        return true;
    });
}

std::shared_ptr<Template> SheetCore::intern(const QString &text, int sheet, int r, int c)
{
    // The same for all cells that say the same from where they are.
    QString key;
    key.reserve(text.size() + 16);
    int done = 0;
    bool named = false;
    const QList<Piece> all = pieces(text);
    for (const Piece &p : all) {
        named = named || p.kind == Piece::Name;
        if (p.kind != Piece::Reference)
            continue;
        key += QStringView(text).mid(done, p.from - done);
        const Ref &q = p.ref;
        key += QChar(1);
        key += q.sheet;
        const auto one = [&key](int v, bool fixed, int from) { key += fixed ? u'$' : u','; key += QString::number(fixed ? v : v - from); };
        if (!q.wholeCols) { one(q.r1, q.ar1, r); if (q.block) one(q.r2, q.ar2, r); }
        else key += u'c';
        if (!q.wholeRows) { one(q.c1, q.ac1, c); if (q.block) one(q.c2, q.ac2, c); }
        else key += u'r';
        done = p.to;
    }
    key += QStringView(text).mid(done);
    if (named)
        key += QChar(2) + QString::number(m_nameTurn) + QChar(2) + QString::number(sheet);
    if (const auto old = m_templates.value(key).lock())
        return old;
    auto t = std::make_shared<Template>();
    t->text = text;
    t->r = r, t->c = c;
    t->named = named;
    t->ast = parse(text, nullptr, sheet);
    if (t->ast) {
        eachRef(t->ast.get(), [&](const Ref &x) { t->refs << x; });
        const std::function<void(const Node *)> look = [&](const Node *n) {
            t->restless = t->restless || n->op == Node::Span || n->op == Node::Spill || (n->op == Node::Call && restlessFunction(n->name));
            t->strange = t->strange || (n->op == Node::Call && !knownFunction(n->name));
            for (const NodeP &a : n->args)
                look(a.get());
        };
        look(t->ast.get());
    }
    m_templates.insert(key, t);
    if (m_templates.size() % 50000 == 0)
        m_templates.removeIf([](const auto &i) { return i.value().expired(); });
    return t;
}

QString SheetCore::carried(const QString &formula, int down, int right)
{
    if (!down && !right)
        return formula;
    return rewriteFormula(formula, [&](Ref &r) {
        if (!r.wholeCols) { if (!r.ar1) r.r1 += down; if (!r.ar2) r.r2 += down; }
        if (!r.wholeRows) { if (!r.ac1) r.c1 += right; if (!r.ac2) r.c2 += right; }
        if (r.r1 > r.r2) { std::swap(r.r1, r.r2); std::swap(r.ar1, r.ar2); }
        if (r.c1 > r.c2) { std::swap(r.c1, r.c2); std::swap(r.ac1, r.ac2); }
        return r.r1 >= 0 && r.c1 >= 0 && r.r2 < MAX_ROWS && r.c2 < MAX_COLS;
    });
}

QString SheetCore::formulaText(const Formula &f, int r, int c) const
{
    return carried(f.t->text, r - f.t->r, c - f.t->c);
}

void SheetCore::setFormula(SheetData &s, int r, int c, Cell &x, const Content &y)
{
    x.f = std::make_unique<Formula>();
    Formula &f = *x.f;
    f.t = intern(y.s, s.id, r, c);
    f.implicit = y.implicit;
    f.fixedRows = y.fixedRows, f.fixedCols = y.fixedCols;
    f.kept = y.last && (!f.t->ast || f.t->strange);
    x.set(f.kept ? *y.last : f.t->ast ? Value::num(0) : Value::error("#NAME?"));
    link(s.id, r, c, *f.t);
    if (f.t->restless)
        m_restless.push_back(key(s.id, r, c));
}

/** Take what is in a cell out of it, with all it had filled. */
void SheetCore::drop(SheetData &s, int r, int c, Cell &x)
{
    if (x.spilt) {
        // Whoever filled it has less room now, or more.
        if (const Anchor *a = anchorAt(s.id, r, c))
            m_changed.push_back(a->key);
        x.spilt = false;
    }
    if (x.f && (x.f->rows > 1 || x.f->cols > 1)) {
        const quint64 k = key(s.id, r, c);
        s.each({r, c, r + x.f->rows - 1, c + x.f->cols - 1}, [&](int rr, int cc, Cell &y) {
            if (!y.spilt) return;
            y.spilt = false;
            y.set({});
            changed(s, rr, cc);
        });
        m_anchors.erase(std::remove_if(m_anchors.begin(), m_anchors.end(), [k](const Anchor &a) { return a.key == k; }), m_anchors.end());
    }
    x.f.reset();
    x.set({});
}

void SheetCore::changed(SheetData &s, int r, int c)
{
    if (!m_allDirty)
        m_changed.push_back(key(s.id, r, c));
    ++s.cols[size_t(c)].stamp;
    s.usedKnown = false;
}

void SheetCore::putRaw(SheetData &s, int r, int c, const Content &y)
{
    if (r < 0 || c < 0 || r >= MAX_ROWS || c >= MAX_COLS)
        return;
    if (y.kind == Content::Empty && y.style < 0 && !s.at(r, c))
        return;
    Cell &x = s.make(r, c);
    const bool full = x.holds();
    // A look alone is nothing to work out.
    if (y.kind == Content::Empty && x.spilt) {
        x.style = y.style;
        return;
    }
    if (x.f || x.spilt)
        drop(s, r, c, x);
    x.style = y.style;
    if (y.kind == Content::Formula) {
        setFormula(s, r, c, x, y);
    } else {
        x.kind = quint8(y.kind == Content::Number ? Value::Number : y.kind == Content::Text ? Value::Text : y.kind == Content::Bool ? Value::Bool
            : y.kind == Content::Error ? Value::Error : Value::Empty);
        x.n = y.n;
        x.s = y.s;
    }
    if (full || x.holds())
        changed(s, r, c);
}

void SheetCore::putFormula(SheetData &s, int r, int c, const QString &text, const Value &last, bool implicit, int fixedRows, int fixedCols)
{
    Content x = Content::formula(text, s.at(r, c) ? s.at(r, c)->style : -1);
    x.implicit = implicit;
    x.fixedRows = fixedRows, x.fixedCols = fixedCols;
    x.last = std::make_shared<Value>(last);
    putRaw(s, r, c, x);
}

void SheetCore::changedAll() { m_allDirty = true; }

Content SheetCore::content(const SheetData &s, int r, int c) const
{
    const Cell *x = s.at(r, c);
    if (!x)
        return {};
    Content y;
    if (x->f) {
        y = Content::formula(formulaText(*x->f, r, c));
        y.implicit = x->f->implicit;
        y.fixedRows = x->f->fixedRows, y.fixedCols = x->f->fixedCols;
        if (x->f->kept)
            y.last = std::make_shared<Value>(x->value());
    } else if (!x->spilt) {
        y = Content::of(x->value());
    }
    y.style = x->style;
    return y;
}

QString SheetCore::typed(const SheetData &s, int r, int c) const
{
    const Cell *x = s.at(r, c);
    if (!x)
        return {};
    if (x->f)
        return u'=' + formulaText(*x->f, r, c);
    const Value v = x->value();
    if (v.kind == Value::Text) {
        // What would be taken for something else keeps its mark.
        return !v.s.isEmpty() && (v.s[0] == u'=' || v.s[0] == u'\'' || understand(v.s).kind != Value::Text) ? u'\'' + v.s : v.s;
    }
    if (v.kind != Value::Number)
        return show(v, {});
    const QString f = style(styleAt(s, r, c)).format;
    if (isDateFormat(f) && v.n >= 0 && v.n < 2958466) {
        const bool day = v.n >= 1, clock = v.n != std::floor(v.n);
        const QString t = show(v, day && clock ? QStringLiteral("yyyy-mm-dd hh:mm:ss") : day ? QStringLiteral("yyyy-mm-dd") : QStringLiteral("hh:mm:ss"));
        if (const Value back = understand(t); back.kind == Value::Number && std::fabs(back.n - v.n) < 1e-6)
            return t;
    }
    if (f.endsWith(u'%') && !f.contains(u';')) {
        const QString t = joinedNumber(v.n * 100);
        if (!t.contains(u'E'))
            return t + u'%';
    }
    return plainNumber(v.n);
}

QString SheetCore::shown(const SheetData &s, int r, int c) const
{
    const Cell *x = s.at(r, c);
    return x ? show(x->value(), style(styleAt(s, r, c)).format) : QString();
}

// ── who depends on whom ─────────────────────────────────────────────────────
static int levelOf(int n, int first, int step)
{
    int l = 0;
    for (int size = first; size < n; size *= step)
        ++l;
    return l;
}
static quint64 tile(int sheet, int lr, int lc, int r, int c)
{
    return quint64(sheet) << 44 | quint64(lr) << 40 | quint64(lc) << 36 | quint64(r >> (4 + 2 * lr)) << 14 | quint64(c >> (2 * lc));
}

/** The reference of a template as it is from another cell. */
bool settled(Ref *q, int down, int right)
{
    if (!q->wholeCols) { if (!q->ar1) q->r1 += down; if (!q->ar2) q->r2 += down; }
    if (!q->wholeRows) { if (!q->ac1) q->c1 += right; if (!q->ac2) q->c2 += right; }
    return q->r1 >= 0 && q->c1 >= 0 && q->r2 < MAX_ROWS && q->c2 < MAX_COLS && q->r1 <= q->r2 && q->c1 <= q->c2;
}

void SheetCore::link(int sheet, int r, int c, const Template &t)
{
    const quint64 me = key(sheet, r, c);
    for (Ref q : t.refs) {
        if (!settled(&q, r - t.r, c - t.c))
            continue;
        int on = sheet;
        if (!q.sheet.isEmpty()) {
            on = m_sheetIds.value(q.sheet.toLower(), 0);
            if (!on)
                continue;
        }
        if (q.r1 == q.r2 && q.c1 == q.c2) {
            m_fresh[0].emplace_back(key(on, q.r1, q.c1), me);
            continue;
        }
        /* A block is noted under tiles of about its own size, so that it is
           under four at most, and a cell has to look under few. */
        const int lr = levelOf(q.r2 - q.r1 + 1, 16, 4), lc = levelOf(q.c2 - q.c1 + 1, 1, 4);
        m_levels[lr][lc] = true;
        quint64 last = 0;
        for (const int rr : {q.r1, q.r2})
            for (const int cc : {q.c1, q.c2})
                if (const quint64 k = tile(on, lr, lc, rr, cc); k != last)
                    m_fresh[1].emplace_back(last = k, me);
    }
}

void SheetCore::mergeLinks()
{
    for (int i : {0, 1}) {
        auto &all = m_links[i], &now = m_fresh[i];
        if (now.empty())
            continue;
        std::sort(now.begin(), now.end());
        if (now.size() > all.size() / 8 + 2000) {
            const auto mid = all.insert(all.end(), now.begin(), now.end());
            std::inplace_merge(all.begin(), mid, all.end());
            all.erase(std::unique(all.begin(), all.end()), all.end());
            now.clear();
        }
    }
}

void SheetCore::linkAll()
{
    for (int i : {0, 1}) { m_links[i].clear(); m_fresh[i].clear(); }
    memset(m_levels, 0, sizeof m_levels);
    m_anchors.clear();
    m_restless.clear();
    m_blocked.clear();
    eachFormula([&](SheetData &s, int r, int c, Cell &x) {
        link(s.id, r, c, *x.f->t);
        if (x.f->rows > 1 || x.f->cols > 1) m_anchors.push_back({key(s.id, r, c), x.f->rows, x.f->cols});
        if (x.f->t->restless) m_restless.push_back(key(s.id, r, c));
        if (x.f->blocked) m_blocked.push_back(key(s.id, r, c));
    });
}

const SheetCore::Anchor *SheetCore::anchorAt(int sheet, int r, int c) const
{
    for (const Anchor &a : m_anchors) {
        int s = 0, ar = 0, ac = 0;
        unkey(a.key, &s, &ar, &ac);
        if (s == sheet && r >= ar && r < ar + a.rows && c >= ac && c < ac + a.cols)
            return &a;
    }
    return nullptr;
}

bool SheetCore::spillAt(const SheetData &s, int r, int c, Box *box) const
{
    const Anchor *a = anchorAt(s.id, r, c);
    if (!a)
        return false;
    int id = 0;
    unkey(a->key, &id, &box->r1, &box->c1);
    box->r2 = box->r1 + a->rows - 1, box->c2 = box->c1 + a->cols - 1;
    return true;
}

Formula *SheetCore::formula(quint64 k, SheetData **s, Cell **x) const
{
    int id = 0, r = 0, c = 0;
    unkey(k, &id, &r, &c);
    SheetData *d = id < int(m_byId.size()) ? m_byId[size_t(id)] : nullptr;
    Cell *y = d ? d->at(r, c) : nullptr;
    if (s) *s = d;
    if (x) *x = y;
    return y ? y->f.get() : nullptr;
}

bool SheetCore::refers(quint64 dependent, int sheet, int r, int c) const
{
    const Formula *f = formula(dependent);
    if (!f)
        return false;
    int ds = 0, dr = 0, dc = 0;
    unkey(dependent, &ds, &dr, &dc);
    for (Ref q : f->t->refs)
        if (settled(&q, dr - f->t->r, dc - f->t->c) && r >= q.r1 && r <= q.r2 && c >= q.c1 && c <= q.c2
            && (q.sheet.isEmpty() ? ds : m_sheetIds.value(q.sheet.toLower(), 0)) == sheet)
            return true;
    return false;
}

template<class F> void SheetCore::dependents(quint64 k, F f)
{
    int s = 0, r = 0, c = 0;
    unkey(k, &s, &r, &c);
    const auto look = [&](int i, quint64 under) {
        for (const auto *v : {&m_links[i], &m_fresh[i]})
            for (auto at = std::lower_bound(v->begin(), v->end(), Link(under, 0)); at != v->end() && at->first == under; ++at) {
                --m_budget;
                const Formula *g = formula(at->second);
                if (g && g->state == Formula::Clean && refers(at->second, s, r, c))
                    f(at->second);
            }
    };
    look(0, k);
    for (int lr = 0; lr < 10; ++lr)
        for (int lc = 0; lc < 9; ++lc)
            if (m_levels[lr][lc])
                look(1, tile(s, lr, lc, r, c));
}

// ── working out ─────────────────────────────────────────────────────────────
/* What has to be worked out again is marked first, all that depends on it too.
 * Then each is worked out, and what it needs before it. That could be a hundred
 * thousand deep, so it is kept in a list and not by calling and calling. */

void SheetCore::soil(quint64 k)
{
    SheetData *s = nullptr;
    Cell *x = nullptr;
    Formula *f = formula(k, &s, &x);
    if (!f || f->state != Formula::Clean || f->kept)
        return;
    f->state = Formula::Dirty;
    int id = 0, r = 0, c = 0;
    unkey(k, &id, &r, &c);
    ++s->chunkOf(r, c)->dirty;
    m_dirty.push_back(k);
}

void SheetCore::spreadSoil(std::vector<quint64> &queue)
{
    for (size_t i = 0; i < queue.size() && m_budget > 0; ++i)
        dependents(queue[i], [&](quint64 d) {
            const Formula *f = formula(d);
            if (f->kept) return;
            soil(d);
            queue.push_back(d);
        });
}

void SheetCore::recalc(bool all)
{
    if (m_working)
        return;
    m_working = true;
    ++m_turn;
    mergeLinks();
    m_dirty.clear();
    m_nextDirty = 0;
    int formulas = int(m_links[0].size() + m_links[1].size());
    m_budget = 200000 + 4ll * formulas;
    all = all || m_allDirty || m_changed.size() > 300000;
    if (!all) {
        std::vector<quint64> queue;
        queue.swap(m_changed);
        std::sort(queue.begin(), queue.end());
        queue.erase(std::unique(queue.begin(), queue.end()), queue.end());
        for (const auto *v : {&m_restless, &m_blocked})
            for (const quint64 k : *v)
                if (const Formula *f = formula(k); f && (f->t->restless || f->blocked)) queue.push_back(k);
        for (const quint64 k : queue)
            soil(k);
        spreadSoil(queue);
        all = m_budget <= 0;            // it is as quick to do everything
    }
    if (all) {
        m_changed.clear();
        eachFormula([&](SheetData &s, int r, int c, Cell &) { soil(key(s.id, r, c)); });
        m_budget = 200000 + 4ll * formulas;
    }
    m_allDirty = false;
    m_blocked.clear();
    // The list grows while it is gone through, if something fills other cells.
    for (; m_nextDirty < m_dirty.size(); ++m_nextDirty)
        settle(m_dirty[m_nextDirty]);
    m_dirty.clear();
    m_dirty.shrink_to_fit();
    m_changed.clear();
    m_known.clear();
    m_working = false;
}

/** What a formula needs and is not worked out yet, as far as that can be seen. */
void SheetCore::scan(const Formula &f, int sheet, int r, int c, std::vector<quint64> *out, size_t most) const
{
    for (Ref q : f.t->refs) {
        if (!settled(&q, r - f.t->r, c - f.t->c))
            continue;
        const int id = q.sheet.isEmpty() ? sheet : m_sheetIds.value(q.sheet.toLower(), 0);
        const SheetData *s = id < int(m_byId.size()) ? m_byId[size_t(id)] : nullptr;
        if (!s)
            continue;
        for (int cc = q.c1; cc <= qMin(q.c2, int(s->cols.size()) - 1); ++cc) {
            const auto &v = s->cols[size_t(cc)].chunks;
            for (auto i = v.begin() + SheetData::from(s->cols[size_t(cc)], q.r1 / SheetData::DEEP); i != v.end() && i->first * SheetData::DEEP <= q.r2; ++i) {
                if (!i->second->dirty)
                    continue;
                for (int k = 0; k < SheetData::DEEP; ++k) {
                    const int rr = i->first * SheetData::DEEP + k;
                    const Cell &x = i->second->cells[k];
                    if (rr < q.r1 || rr > q.r2 || !x.f || x.f->state != Formula::Dirty)
                        continue;
                    out->push_back(key(id, rr, cc));
                    if (out->size() >= most)
                        return;
                }
            }
        }
    }
}

void SheetCore::miss(quint64 k)
{
    m_missing.push_back(k);
    stop = true;
}

void SheetCore::settle(quint64 start)
{
    /* `asked`: the one below really needs it, and did not just look as if. Only
       such ones make a circle; IF(TRUE,1,A1) in A1 is none. */
    struct Frame { quint64 key; int parent; bool asked; };
    std::vector<Frame> stack{{start, -1, true}};
    std::vector<quint64> want;
    while (!stack.empty()) {
        const int me = int(stack.size()) - 1;
        const quint64 k = stack.back().key;
        SheetData *s = nullptr;
        Cell *x = nullptr;
        Formula *f = formula(k, &s, &x);
        if (!f || f->state == Formula::Clean) {
            stack.pop_back();
            continue;
        }
        int id = 0, r = 0, c = 0;
        unkey(k, &id, &r, &c);
        f->state = Formula::Open;
        if (!f->noScan && !f->t->refs.isEmpty()) {
            want.clear();
            scan(*f, id, r, c, &want, stack.size() > 100000 ? 1 : 256);
            if (!want.empty()) {
                for (auto i = want.rbegin(); i != want.rend(); ++i)     // the first of them on top
                    stack.push_back({*i, me, false});
                continue;
            }
        }
        if (f->turn != m_turn) {
            f->turn = m_turn;
            f->rounds = 0;
        }
        Value v;
        if (++f->rounds > 60) {
            v = Value::error("#CYCLE!");            // it fills what it depends on
        } else {
            m_missing.clear();
            stop = false;
            m_here = s;
            sheetRow = r, sheetCol = c;
            downBy = r - f->t->r, rightBy = c - f->t->c;
            implicit = f->implicit && !f->fixedRows;
            arrays = false;
            ++evaluations;
            v = f->t->ast ? evaluate(f->t->ast.get(), *this) : Value::error("#NAME?");
            f->arrays = arrays;
        }
        if (!stop || m_missing.empty()) {
            stop = false;
            finish(*s, r, c, *x, v);
            stack.pop_back();
            continue;
        }
        stop = false;
        --f->rounds;                        // only looked for what it needs
        quint64 loop = 0;
        for (const quint64 m : m_missing)
            if (const Formula *g = formula(m); g && g->state == Formula::Open) loop = m;
        if (!loop) {
            for (auto i = m_missing.rbegin(); i != m_missing.rend(); ++i)
                stack.push_back({*i, me, true});
            continue;
        }
        // Back to where it was asked for the first time.
        int at = me;
        bool sure = true;
        std::vector<int> path{me};
        while (at >= 0 && stack[size_t(at)].key != loop) {
            if (!stack[size_t(at)].asked) {
                sure = false;
                formula(stack[size_t(stack[size_t(at)].parent)].key)->noScan = true;
            }
            at = stack[size_t(at)].parent;
            path.push_back(at);
        }
        for (const int i : path) {
            SheetData *ps = nullptr;
            Cell *px = nullptr;
            Formula *g = formula(stack[size_t(i)].key, &ps, &px);
            if (!sure) {
                g->state = Formula::Dirty;
                continue;
            }
            int pid = 0, pr = 0, pc = 0;
            unkey(stack[size_t(i)].key, &pid, &pr, &pc);
            finish(*ps, pr, pc, *px, Value::error("#CYCLE!"));
        }
        stack.resize(size_t(at) + (sure ? 0 : 1));
    }
}

void SheetCore::finish(SheetData &s, int r, int c, Cell &x, const Value &v)
{
    x.f->state = Formula::Clean;
    --s.chunkOf(r, c)->dirty;
    store(s, r, c, x, v);
}

void SheetCore::write(SheetData &s, int r, int c, Cell &x, const Value &v)
{
    if (x.kind == v.kind && x.n == v.n && x.s == v.s)
        return;
    x.set(v);
    ++s.cols[size_t(c)].stamp;
    s.usedKnown = false;
    if (x.f)
        return;
    std::vector<quint64> queue{key(s.id, r, c)};
    m_budget = qMax<qint64>(m_budget, 100000);
    spreadSoil(queue);
}

void SheetCore::store(SheetData &s, int r, int c, Cell &x, Value v)
{
    Formula &f = *x.f;
    int rows = 1, cols = 1;
    if (f.fixedRows) {
        rows = f.fixedRows, cols = f.fixedCols;
    } else if (v.kind == Value::Array) {
        if (f.implicit) v = v.cells->isEmpty() ? Value::error("#CALC!") : v.at(0, 0);
        else rows = v.rows, cols = v.cols;
    }
    const Box had{r, c, r + f.rows - 1, c + f.cols - 1};
    Box has{r, c, r + rows - 1, c + cols - 1};
    f.blocked = false;
    if (rows > 1 || cols > 1) {
        bool room = has.r2 < MAX_ROWS && has.c2 < MAX_COLS;
        if (room)
            s.each(has, [&](int rr, int cc, Cell &y) {
                if ((rr != r || cc != c) && y.holds() && !(y.spilt && had.has(rr, cc))) room = false;
            });
        if (!room) {
            v = Value::error("#SPILL!");
            has = {r, c, r, c};
            f.blocked = true;
            m_blocked.push_back(key(s.id, r, c));
        }
    }
    const quint64 me = key(s.id, r, c);
    if (!(had == has)) {
        m_known.clear();
        if (had.rows() > 1 || had.cols() > 1) {
            s.each(had, [&](int rr, int cc, Cell &y) {
                if (y.spilt && !has.has(rr, cc)) { y.spilt = false; write(s, rr, cc, y, {}); }
            });
            m_anchors.erase(std::remove_if(m_anchors.begin(), m_anchors.end(), [me](const Anchor &a) { return a.key == me; }), m_anchors.end());
        }
        if (has.rows() > 1 || has.cols() > 1)
            m_anchors.push_back({me, has.rows(), has.cols()});
        f.rows = has.rows(), f.cols = has.cols();
    }
    if (has.rows() == 1 && has.cols() == 1) {
        write(s, r, c, x, v.kind == Value::Array ? v.at(0, 0) : v);
        return;
    }
    m_known.clear();
    for (int cc = has.c1; cc <= has.c2; ++cc)
        for (int rr = has.r1; rr <= has.r2; ++rr) {
            Value one = v;
            if (v.kind == Value::Array) {
                const int i = v.rows == 1 ? 0 : rr - r, j = v.cols == 1 ? 0 : cc - c;
                one = i < v.rows && j < v.cols ? v.at(i, j) : Value::error("#N/A");
            }
            if (one.kind == Value::Empty) one = Value::num(0);
            Cell &y = s.make(rr, cc);
            if (rr != r || cc != c) y.spilt = true;
            write(s, rr, cc, y, one);
        }
}

// ── what a formula may ask ──────────────────────────────────────────────────
SheetData *SheetCore::named(const QString &sheet) const
{
    if (sheet.isEmpty())
        return m_here;
    const int id = m_sheetIds.value(sheet.toLower(), 0);
    return id ? m_byId[size_t(id)] : nullptr;
}

Value SheetCore::cell(const QString &sheet, int r, int c)
{
    SheetData *s = named(sheet);
    const Cell *x = s ? s->at(r, c) : nullptr;
    if (!x)
        return {};
    if (x->f && x->f->state != Formula::Clean) {
        miss(key(s->id, r, c));
        return {};
    }
    if (x->spilt)
        if (const Anchor *a = anchorAt(s->id, r, c))
            if (const Formula *f = formula(a->key); f && f->state != Formula::Clean) {
                miss(a->key);
                return {};
            }
    return x->value();
}

void SheetCore::each(const Ref &q, Visitor &v)
{
    SheetData *s = named(q.sheet);
    if (!s)
        return;
    bool waiting = false;
    for (const Anchor &a : m_anchors)
        if (const Formula *f = formula(a.key); f && f->state != Formula::Clean) waiting = true;
    s->each({q.r1, q.c1, q.r2, q.c2}, [&](int r, int c, Cell &x) {
        if (x.kind == Value::Empty)
            return;
        if (x.f && x.f->state != Formula::Clean) {
            miss(key(s->id, r, c));
            return;
        }
        if (waiting && x.spilt)
            if (const Anchor *a = anchorAt(s->id, r, c))
                if (const Formula *f = formula(a->key); f && f->state != Formula::Clean) {
                    if (std::find(m_missing.begin(), m_missing.end(), a->key) == m_missing.end()) miss(a->key);
                    return;
                }
        if (!stop)
            v.at(r, c, Value::Kind(x.kind), x.n, x.s);
    });
}

Value SheetCore::block(const Ref &q)
{
    SheetData *s = named(q.sheet);
    if (!s)
        return Value::error("#REF!");
    int rows = q.r2 - q.r1 + 1, cols = q.c2 - q.c1 + 1;
    if (q.wholeCols || q.wholeRows) {
        int ur = 0, uc = 0;
        s->used(&ur, &uc);
        rows = q.wholeCols ? qBound(1, ur - q.r1, rows) : rows;
        cols = q.wholeRows ? qBound(1, uc - q.c1, cols) : cols;
    }
    if (qint64(rows) * cols > 2 * 1024 * 1024)
        return Value::error("#NUM!");
    struct Take : Visitor {
        Value out;
        int r1, c1;
        void at(int r, int c, Value::Kind k, double n, const QString &text) override
        {
            if (r - r1 >= out.rows || c - c1 >= out.cols) return;
            Value &v = out.at(r - r1, c - c1);
            v.kind = k;
            v.n = n;
            v.s = text;
        }
    } t;
    t.out = Value::array(rows, cols);
    t.r1 = q.r1, t.c1 = q.c1;
    each(q, t);
    return t.out;
}

void SheetCore::used(const QString &sheet, int *rows, int *cols)
{
    *rows = *cols = 0;
    if (const SheetData *s = named(sheet))
        s->used(rows, cols);
}
bool SheetCore::knowsSheet(const QString &sheet) { return m_sheetIds.contains(sheet.toLower()); }
QString SheetCore::formulaAt(const QString &sheet, int r, int c)
{
    const SheetData *s = named(sheet);
    const Cell *x = s ? s->at(r, c) : nullptr;
    return x && x->f ? formulaText(*x->f, r, c) : QString();
}
bool SheetCore::spillOf(const QString &sheet, int r, int c, Ref *out)
{
    const SheetData *s = named(sheet);
    const Cell *x = s ? s->at(r, c) : nullptr;
    if (!x || !x->f)
        return false;
    if (x->f->state != Formula::Clean) {
        miss(key(s->id, r, c));
        return false;
    }
    out->r1 = r, out->c1 = c, out->r2 = r + x->f->rows - 1, out->c2 = c + x->f->cols - 1;
    out->block = true;
    return true;
}
int SheetCore::sheetNumber(const QString &sheet)
{
    const SheetData *s = named(sheet);
    for (size_t i = 0; i < sheets.size(); ++i)
        if (sheets[i].get() == s) return int(i) + 1;
    return 0;
}
bool SheetCore::rowHidden(const QString &sheet, int r, bool byHand)
{
    const SheetData *s = named(sheet);
    const int h = s ? s->meta.hiddenRows.value(r) : 0;
    return h & Meta::ByFilter || (byHand && h);
}

/** Numbers that are the same to compareValues mostly fall together here. */
static quint64 rounded(double v)
{
    quint64 b;
    memcpy(&b, &v, 8);
    return (b + (1ull << 7)) >> 8;
}

/* A thousand VLOOKUPs in a hundred thousand rows would be a hundred million
 * looks. From the second one on there is an index, as long as nobody writes to
 * the column. */
int SheetCore::find(const Ref &q, const Value &what)
{
    SheetData *s = named(q.sheet);
    if (!s || q.c1 >= int(s->cols.size()) || q.r2 - q.r1 < 200 || (what.kind != Value::Number && what.kind != Value::Text))
        return -2;
    const SheetData::Column &col = s->cols[size_t(q.c1)];
    for (const auto &k : col.chunks)
        if (k.second->dirty) return -2;
    Index &i = m_index[key(s->id, 0, q.c1)];
    if (i.stamp != col.stamp) {
        i = {};
        i.stamp = col.stamp;
    }
    if (++i.asked < 3)
        return -2;
    if (!i.built) {
        i.built = true;
        s->each({0, q.c1, MAX_ROWS - 1, q.c1}, [&](int r, int, Cell &x) {
            if (x.spilt) i.asked = -1000000000;
            if (x.kind == Value::Text) { const QString k = x.s.toCaseFolded(); if (!i.words.contains(k)) i.words.insert(k, r); }
            else if (x.kind == Value::Number) { const quint64 k = rounded(x.n); if (!i.numbers.contains(k)) i.numbers.insert(k, r); }
        });
        if (i.asked < 0) return -2;
    }
    int at = -1;
    if (what.kind == Value::Text) {
        at = i.words.value(what.s.toCaseFolded(), -1);
    } else {
        const quint64 k = rounded(what.n);
        for (const quint64 n : {k - 1, k, k + 1})
            if (const int r = i.numbers.value(n, -1); r >= 0) {
                if (n != k || !nearly(s->at(r, q.c1)->n, what.n)) return -2;
                at = r;
            }
    }
    return at < 0 || at > q.r2 ? -1 : at < q.r1 ? -2 : at - q.r1;
}

Value SheetCore::ask(const Node *n, const SheetData &s, int r, int c, int down, int right)
{
    if (!n || m_working)
        return {};
    m_here = const_cast<SheetData *>(&s);
    sheetRow = r, sheetCol = c;
    downBy = down, rightBy = right;
    implicit = arrays = stop = false;
    const Value v = evaluate(n, *this);
    m_missing.clear();
    stop = false;
    return v;
}

Value SheetCore::ask(const QString &formula, const SheetData &s, int r, int c)
{
    const NodeP n = parse(formula, nullptr, s.id);
    return n ? ask(n.get(), s, r, c, 0, 0) : Value::error("#NAME?");
}

bool SheetCore::known(const QString &what, Value *v)
{
    const auto i = m_known.constFind(QString::number(m_here->id) + what);
    if (i == m_known.constEnd()) return false;
    *v = *i;
    return true;
}

void SheetCore::keep(const QString &what, const Value &v)
{
    if (m_working && v.kind != Value::Array && m_known.size() < 200000) m_known.insert(QString::number(m_here->id) + what, v);
}
