#include "Deck.h"

#include "Iwa.h"
#include "Zip.h"

#include <QBuffer>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QSaveFile>
#include <QSet>
#include <QUrl>

using namespace deck;

namespace {

const QString PARTS = QStringLiteral("application/x-symbiote-slides-things"), SLIDES = QStringLiteral("application/x-symbiote-slides");
constexpr int STEPS = 200;

double num(const QVariant &v, double low, double high) { const double d = v.toDouble(); return std::isfinite(d) ? qBound(low, d, high) : low; }

/** A colour, or "blend:40:#ffffff:#c0d0e0": an angle and the colours along it. */
Fill groundFrom(const QVariant &v)
{
    const QStringList p = v.toString().split(u':');
    if (p[0] != QLatin1String("blend"))
        return Fill::of(inkFrom(v.toString()));
    Fill f;
    for (int i = 2; i < p.size() && i < 8; ++i)
        if (const QColor c(p[i]); c.isValid())
            f.stops << Fill::Stop{0, Ink::of(c)};
    if (f.stops.size() < 2)
        return Fill::of(f.stops.value(0).ink);
    for (int i = 0; i < f.stops.size(); ++i)
        f.stops[i].at = float(i) / (f.stops.size() - 1);
    f.kind = Fill::Gradient;
    f.angle = std::fmod(p[1].toFloat(), 360.f);
    return f;
}

/** Text boxes and shapes the letters of which would be lost on it. */
Element textBox(const QRectF &box)
{
    Element e;
    e.name = QStringLiteral("Text");
    e.isText = true;
    e.box = box;
    e.words.set = Words::FitS;
    e.words.fit = Words::Grow;
    e.words.paras << Para();
    return e;
}

} // namespace

Ink inkFrom(const QString &t)
{
    if (t.startsWith(QLatin1String("t:"))) {
        const QStringList p = t.split(u':');
        Ink i = Ink::of(Slot(qBound(0, p.value(1).toInt(), SLOTS - 1)), p.size() > 2 ? qBound(0.f, p[2].toFloat(), 4.f) : 1, p.size() > 3 ? qBound(0.f, p[3].toFloat(), 1.f) : 0);
        return p.size() > 4 ? i.withAlpha(qBound(0.f, p[4].toFloat(), 1.f)) : i;
    }
    const QColor c(t);
    return c.isValid() && !t.isEmpty() ? Ink::of(c) : Ink();
}

QString inkText(const Ink &i)
{
    if (i.kind == Ink::Rgb)
        return QColor::fromRgb(i.rgb).name();
    if (i.kind != Ink::Theme)
        return {};
    float mod = 1, off = 0;
    for (const auto &m : i.mods)
        if (m.first == Ink::LumMod) mod *= m.second;
        else if (m.first == Ink::LumOff) off += m.second;
    return mod == 1 && off == 0 ? QStringLiteral("t:%1").arg(int(i.slot)) : QStringLiteral("t:%1:%2:%3").arg(int(i.slot)).arg(double(mod)).arg(double(off));
}

// ── the strip ──────────────────────────────────────────────────────────────

QVariant DeckStrip::data(const QModelIndex &i, int role) const
{
    if (i.row() < 0 || i.row() >= m_rows.size())
        return {};
    const Row &r = m_rows[i.row()];
    switch (role - Qt::UserRole) {
    case 0: return QString::number(r.uid);
    case 1: return r.hidden;
    case 2: return r.picked;
    case 3: return r.notes;
    case 4: return r.moves;
    }
    return {};
}
QHash<int, QByteArray> DeckStrip::roleNames() const
{ return {{Qt::UserRole, "uid"}, {Qt::UserRole + 1, "hidden"}, {Qt::UserRole + 2, "picked"}, {Qt::UserRole + 3, "noted"}, {Qt::UserRole + 4, "moves"}}; }

void DeckStrip::follow(const State &s, const QVector<int> &picks)
{
    QVector<Row> now;
    for (int i = 0; i < s.slides.size(); ++i) {
        const Slide &k = *s.slides.at(i);
        now.append({k.uid, k.hidden, picks.contains(i), !k.notes.isEmpty(), k.transition.kind != Transition::Cut});
    }
    // Only what is between what stayed the same at either end is replaced.
    int a = 0, b = 0;
    const int n = m_rows.size(), m = now.size();
    while (a < n && a < m && m_rows[a].uid == now[a].uid) ++a;
    while (b < n - a && b < m - a && m_rows[n - 1 - b].uid == now[m - 1 - b].uid) ++b;
    if (n - a - b > 0) {
        beginRemoveRows({}, a, n - b - 1);
        m_rows.remove(a, n - a - b);
        endRemoveRows();
    }
    if (m - a - b > 0) {
        beginInsertRows({}, a, m - b - 1);
        for (int i = a; i < m - b; ++i)
            m_rows.insert(i, now[i]);
        endInsertRows();
    }
    for (int i = 0; i < m; ++i)
        if (!(m_rows[i] == now[i])) {
            m_rows[i] = now[i];
            emit dataChanged(index(i), index(i));
        }
}

// ── the deck ───────────────────────────────────────────────────────────────

Deck::Deck(QObject *parent) : OfficeFile(parent)
{
    adopt(deck::begin(QStringLiteral("paper"), {960, 540}));
    m_themeKey = QStringLiteral("paper");
}

void Deck::adopt(const State &s)
{
    m_state = s;
    if (m_state.slides.isEmpty() && !m_state.masters.isEmpty())
        m_state.slides << fromLayout(m_state, 0, 0);
    m_undo.clear();
    m_redo.clear();
    m_key.clear();
    m_now = 0;
    m_sel.clear();
    m_picks = {m_state.slides.at(0)->uid};
    m_spot = {};
    changedAll(true);
}

void Deck::changedAll(bool reset)
{
    m_now = qBound(0, m_now, qMax(0, int(m_state.slides.size()) - 1));
    m_strip.follow(m_state, picks());
    if (!reset)
        touch();
    emit changed();
    emit currentChanged();
    emit selChanged();
}

QString Deck::read(const QString &path, QStringList *losses)
{
    State s;
    Zip zip;
    const bool open = zip.open(path).isEmpty() && zip.has(QStringLiteral("content.xml"));
    QFile f(path);
    const bool old = f.open(QIODevice::ReadOnly) && f.read(4) == "\xD0\xCF\x11\xE0";
    const QString why = Iwa::is(path) ? readKey(path, &s, losses) : old ? readPpt(path, &s, losses) : open ? readOdp(path, &s, losses) : readPptx(path, &s, losses);
    if (!why.isEmpty())
        return why;
    adopt(s);
    return {};
}

QByteArray Deck::bytes(const QString &path, QString *why)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("pdf"))
        return paintPdf(m_state);
    if (ext == QLatin1String("png") || ext == QLatin1String("jpg") || ext == QLatin1String("jpeg")) {
        QByteArray b;
        QBuffer f(&b);
        f.open(QIODevice::WriteOnly);
        paintImage(m_state, m_now, 1920).convertToFormat(QImage::Format_RGB32).save(&f, ext == QLatin1String("png") ? "PNG" : "JPG", ext == QLatin1String("png") ? 60 : 92);
        return b;
    }
    return writePptx(m_state, ext, why);
}

void Deck::mark(const QString &key)
{
    if (!key.isEmpty() && key == m_key && !m_undo.isEmpty() && (key.startsWith(QLatin1String("drag")) || m_since.elapsed() < 1500)) {
        m_since.restart();
        m_redo.clear();
        return;
    }
    m_undo.append({m_state, m_now, m_sel});
    if (m_undo.size() > STEPS)
        m_undo.removeFirst();
    m_redo.clear();
    m_key = key;
    m_since.restart();
}

void Deck::go(QVector<Step> &from, QVector<Step> &to)
{
    if (from.isEmpty())
        return;
    to.append({m_state, m_now, m_sel});
    const Step s = from.takeLast();
    m_state = s.state;
    m_now = s.now;
    m_sel = s.sel;
    m_key.clear();
    if (m_spot.id && (!words() || !m_sel.contains(m_spot.id)))
        m_spot = {};
    if (const Words *w = words())
        m_caret = m_anchor = qMin(m_caret, w->size());
    m_picks = {m_state.slides.at(qBound(0, m_now, count() - 1))->uid};
    changedAll();
}
void Deck::undo() { go(m_undo, m_redo); }
void Deck::redo() { go(m_redo, m_undo); }

void Deck::edit(const QString &key, const std::function<void(Slide &)> &f)
{
    if (!count())
        return;
    mark(key);
    Slide &s = here();
    f(s);
    s.stamp = newStamp();
    QVector<int> left;
    for (int id : std::as_const(m_sel))
        if (findElement(std::as_const(s).elements, id))
            left << id;
    m_sel = left;
    changedAll();
}

void Deck::drag(const QString &key, const std::function<void(Slide &)> &f)
{
    if (key == m_key && !m_undo.isEmpty())
        m_state.slides[m_now] = m_undo.last().state.slides.at(m_now);
    edit(key, f);
}

const Element *Deck::find(int id, QTransform *outer) const
{
    std::function<const Element *(const QVector<Element> &, const QTransform &, int)> in = [&](const QVector<Element> &all, const QTransform &t, int deep) -> const Element * {
        for (const Element &e : all) {
            if (e.id == id) {
                if (outer)
                    *outer = t;
                return &e;
            }
            if (e.kind == Element::Group && deep < MAX_DEEP)
                if (const Element *k = in(e.parts, e.turn() * t, deep + 1))
                    return k;
        }
        return nullptr;
    };
    return id && count() ? in(slide().elements, {}, 0) : nullptr;
}

// ── slides ─────────────────────────────────────────────────────────────────

void Deck::setCurrent(int i)
{
    i = qBound(0, i, qMax(0, count() - 1));
    if (i != m_now)
        pick(i, 0);
}

QVector<int> Deck::picks() const
{
    QVector<int> p;
    for (int i = 0; i < count(); ++i)
        if (i == m_now || m_picks.contains(m_state.slides.at(i)->uid))
            p << i;
    return p;
}

void Deck::pick(int i, int how)
{
    if (i < 0 || i >= count())
        return;
    const quint64 uid = m_state.slides.at(i)->uid;
    if (how == 1 && m_picks.contains(uid) && m_picks.size() > 1) {
        m_picks.removeAll(uid);
        if (i == m_now)
            for (int k = 0; k < count(); ++k)
                if (m_picks.contains(m_state.slides.at(k)->uid)) {
                    m_now = k;
                    break;
                }
    } else {
        if (how == 0)
            m_picks.clear();
        if (how == 2)
            for (int k = qMin(i, m_now); k <= qMax(i, m_now); ++k)
                m_picks << m_state.slides.at(k)->uid;
        m_picks << uid;
        if (how != 2)
            m_now = i;
    }
    m_sel.clear();
    m_spot = {};
    m_key.clear();
    m_strip.follow(m_state, picks());
    emit currentChanged();
    emit selChanged();
}

void Deck::start(const QString &theme)
{
    const QSizeF size = m_state.size;
    adopt(deck::begin(theme, size));
    m_themeKey = theme;
    OfficeFile::begin();
}

void Deck::addSlide(int layout)
{
    const Slide &was = slide();
    const Master &m = m_state.masterOf(was);
    if (count() >= MAX_SLIDES)
        return;
    if (layout < 0) {
        // After a title comes something to say; otherwise more of the same.
        const QString t = m_state.layoutOf(was).type;
        layout = t == QLatin1String("title") || t == QLatin1String("secHead") ? layoutLike(m, QStringLiteral("obj")) : was.layout;
    }
    mark({});
    const int master = was.master;
    SlideP s = fromLayout(m_state, master, qBound(0, layout, int(m.layouts.size()) - 1));
    s->transition = was.transition;
    m_state.slides.insert(++m_now, s);
    m_picks = {s->uid};
    m_sel.clear();
    m_spot = {};
    changedAll();
}

void Deck::duplicateSlides()
{
    const QVector<int> p = picks();
    if (count() + p.size() > MAX_SLIDES)
        return;
    mark({});
    m_picks.clear();
    int at = p.last() + 1;
    m_now = at;
    for (int i : p) {
        SlideP s = m_state.slides.at(i);
        s->uid = newStamp();
        s->stamp = newStamp();
        m_picks << s->uid;
        m_state.slides.insert(at++, s);
    }
    m_sel.clear();
    m_spot = {};
    changedAll();
}

void Deck::removeSlides()
{
    const QVector<int> p = picks();
    mark({});
    // The last one cannot go; it becomes an empty one.
    if (p.size() == count())
        m_state.slides.append(fromLayout(m_state, slide().master, slide().layout));
    for (int i = p.size() - 1; i >= 0; --i)
        m_state.slides.remove(p[i]);
    m_now = qBound(0, p.first(), count() - 1);
    m_picks = {m_state.slides.at(m_now)->uid};
    m_sel.clear();
    m_spot = {};
    changedAll();
}

void Deck::moveSlides(int to)
{
    const QVector<int> p = picks();
    QVector<SlideP> moved, rest;
    const quint64 now = slide().uid;
    int before = 0;
    for (int i = 0; i < count(); ++i)
        (p.contains(i) ? moved : rest) << m_state.slides.at(i);
    for (int i : p)
        before += i < to;
    to = qBound(0, to - before, int(rest.size()));
    QVector<SlideP> all = rest.mid(0, to) + moved + rest.mid(to);
    bool same = true;
    for (int i = 0; i < all.size(); ++i)
        same &= all.at(i).constData() == m_state.slides.at(i).constData();
    if (same)
        return;
    mark({});
    m_state.slides = all;
    for (int i = 0; i < count(); ++i)
        if (m_state.slides.at(i)->uid == now)
            m_now = i;
    changedAll();
}

void Deck::hideSlides(bool on)
{
    mark({});
    for (int i : picks())
        m_state.slides[i]->hidden = on;
    changedAll();
}

void Deck::setLayout(int layout)
{
    mark({});
    for (int i : picks())
        if (Slide &s = *m_state.slides[i]; layout >= 0 && layout < m_state.masters.at(s.master)->layouts.size())
            relayout(m_state, s, s.master, layout);
    m_sel.clear();
    m_spot = {};
    changedAll();
}

void Deck::setTheme(const QString &key)
{
    mark({});
    const MasterP m = makeTheme(key, m_state.size);
    const State was = m_state;
    m_state.masters = {m};
    m_themeKey = key;
    // Slides go to the layout that is meant for the same.
    for (int i = 0; i < count(); ++i) {
        Slide &s = *m_state.slides[i];
        const Layout &l = was.layoutOf(*was.slides.at(i));
        int to = layoutLike(*m, l.type);
        for (int k = 0; k < m->layouts.size(); ++k)
            if (m->layouts.at(k).name == l.name)
                to = k;
        relayout(m_state, s, 0, to);
        // Cells have their own colours: letters must still be seen on them.
        const Scene in(m_state, i);
        eachElement(s.elements, [&](Element &e) {
            if (e.kind != Element::Grid || !e.table)
                return;
            for (int k = 0; k < e.table->cells.size(); ++k) {
                Cell &c = e.table->cells[k];
                const Fill &g = c.fill.kind == Fill::Solid ? c.fill : in.ground();
                if (g.kind != Fill::Solid || (c.fill.kind == Fill::Solid && c.fill.ink.alpha() < .5f))
                    continue;
                const int under = qGray(in.colour(g.ink).rgb());
                Levels l = c.words.levels.size() == LEVELS ? c.words.levels : Levels(LEVELS);
                for (Level &v : l)
                    if (qAbs(qGray(in.colour(v.r.set & Look::Colour ? v.r.ink : Ink::of(Tx1)).rgb()) - under) < 90) {
                        v.r.set |= Look::Colour;
                        v.r.ink = Ink::of((under > 127) == m->dark() ? Bg1 : Tx1);
                        c.words.levels = l;
                    }
                if (c.words.levels.size() == LEVELS)
                    c.words.levels = l;
            }
        });
    }
    m_sel.clear();
    m_spot = {};
    changedAll();
}

void Deck::setFonts(const QString &head, const QString &body)
{
    if (!count())
        return;
    mark(QStringLiteral("fonts"));
    for (MasterP &m : m_state.masters) {
        m->stamp = newStamp();                          // that is how the small slides know
        if (!head.isEmpty())
            m->headFont = head.left(100);
        if (!body.isEmpty())
            m->bodyFont = body.left(100);
    }
    changedAll();
}

void Deck::setSlideSize(double w, double h)
{
    const QSizeF to(qBound(72., w, 4032.), qBound(72., h, 4032.)), from = m_state.size;
    if (to == from)
        return;
    mark({});
    // All of it as large as fits, and in the middle.
    const double k = qMin(to.width() / from.width(), to.height() / from.height());
    const QPointF off((to.width() - from.width() * k) / 2, (to.height() - from.height() * k) / 2);
    const auto all = [&](QVector<Element> &v) {
        for (Element &e : v)
            refit(e, QRectF(e.box.topLeft() * k + off, e.box.size() * k), true);
    };
    m_state.size = to;
    for (MasterP &m : m_state.masters) {
        if (!m->key.isEmpty()) {
            m = makeTheme(m->key, to);
            continue;
        }
        const double wide = to.width() / from.width(), high = to.height() / from.height();
        const auto stretch = [&](QVector<Element> &v) { for (Element &e : v) refit(e, QRectF(e.box.x() * wide, e.box.y() * high, e.box.width() * wide, e.box.height() * high)); };
        stretch(m->elements);
        for (Layout &l : m->layouts)
            stretch(l.elements);
        m->stamp = newStamp();
    }
    for (SlideP &s : m_state.slides) {
        all(s->elements);
        settle(m_state, *s);
        s->stamp = newStamp();
    }
    changedAll();
}

void Deck::setNotes(const QString &t)
{
    if (t == notes())
        return;
    mark(QStringLiteral("notes%1").arg(m_now));
    here().notes = t.left(200000);
    m_strip.follow(m_state, picks());
    touch();
    emit changed();
}

void Deck::setSlide(const QString &what, const QVariant &v, bool all)
{
    mark(QStringLiteral("slide-") + what);
    QVector<int> p = picks();
    if (all) {
        p.clear();
        for (int i = 0; i < count(); ++i)
            p << i;
    }
    for (int i : p) {
        Slide &s = *m_state.slides[i];
        if (what == QLatin1String("ground")) {
            s.grounded = !v.toString().isEmpty();
            s.ground = groundFrom(v);
            s.grounded &= s.ground.kind != Fill::None;
        } else if (what == QLatin1String("ground2")) {
            const Ink a = s.grounded && s.ground.kind == Fill::Gradient ? s.ground.stops.value(0).ink : s.grounded && s.ground.kind == Fill::Solid ? s.ground.ink : Ink::of(Bg1), b = inkFrom(v.toString());
            s.grounded = true;
            s.ground = Fill::of(a);
            if (b.kind != Ink::None) {
                s.ground.kind = Fill::Gradient;
                s.ground.stops = {{0, a}, {1, b}};
            }
        } else if (what == QLatin1String("transition")) {
            const QString k = v.toString();
            s.transition.kind = k == QLatin1String("fade") ? Transition::Fade : k == QLatin1String("push") ? Transition::Push : k == QLatin1String("morph") ? Transition::Morph : Transition::Cut;
            s.transition.ms = s.transition.kind == Transition::Morph ? 700 : 400;
        } else if (what == QLatin1String("ms")) {
            s.transition.ms = int(num(v, 0, 10000));
        } else if (what == QLatin1String("from")) {
            s.transition.from = quint8(v.toInt() & 3);
        } else if (what == QLatin1String("after")) {
            s.transition.after = v.toDouble() > 0 ? int(num(v, 0, 86400) * 1000) : -1;
        } else if (what == QLatin1String("master")) {
            s.masterShown = v.toBool();
        }
        s.stamp = newStamp();
    }
    changedAll();
}

void Deck::groundPicture(const QString &path)
{
    QFile f(path);
    if (f.size() > 200 * 1024 * 1024 || !f.open(QIODevice::ReadOnly))
        return;
    const MediaP m = Media::of(f.readAll());
    if (!m || m->size.isEmpty())
        return;
    edit({}, [&](Slide &s) {
        s.grounded = true;
        s.ground = Fill();
        s.ground.kind = Fill::Picture;
        s.ground.media = m;
        const double a = double(m->size.width()) / m->size.height(), b = ratio();
        s.ground.crop = a > b ? QRectF((1 - b / a) / 2, 0, b / a, 1) : QRectF(0, (1 - a / b) / 2, 1, a / b);
    });
}

QVariantList Deck::themeList() const
{
    QVariantList l;
    for (const ThemeInfo &t : themes())
        l << QVariantMap{{QStringLiteral("key"), t.key}, {QStringLiteral("name"), t.name}, {QStringLiteral("about"), t.about}};
    return l;
}
QVariantList Deck::layoutList() const
{
    QVariantList l;
    if (count())
        for (const Layout &k : m_state.masterOf(slide()).layouts)
            l << k.name;
    return l;
}
QString Deck::notesOf(int i) const { return i >= 0 && i < count() ? m_state.slides.at(i)->notes : QString(); }
QString Deck::titleOf(int i) const
{
    if (i < 0 || i >= count())
        return {};
    for (const Element &e : m_state.slides.at(i)->elements)
        if (roleKind(e.role) == QLatin1String("title") && !e.words.empty())
            return e.words.plain().simplified();
    for (const Element &e : m_state.slides.at(i)->elements)
        if (e.hasText())
            return e.words.plain().simplified().left(80);
    return {};
}

int Deck::beyond(int i, int by) const
{
    for (i += by; i >= 0 && i < count(); i += by)
        if (!m_state.slides.at(i)->hidden)
            return i;
    return -1;
}

QVariantMap Deck::passing(int i) const
{
    if (i < 0 || i >= count())
        return {};
    static const char *kinds[] = {"cut", "fade", "push", "morph"};
    const Transition &t = m_state.slides.at(i)->transition;
    return {{QStringLiteral("kind"), QString::fromLatin1(kinds[t.kind])}, {QStringLiteral("from"), t.from}, {QStringLiteral("ms"), t.kind == Transition::Cut ? 0 : t.ms}, {QStringLiteral("after"), t.after}, {QStringLiteral("click"), t.click}};
}

QString Deck::linkAt(int i, double x, double y) const
{
    if (i < 0 || i >= count())
        return {};
    const Scene in(m_state, i);
    QString url;
    std::function<void(const QVector<Element> &, const QTransform &)> look = [&](const QVector<Element> &all, const QTransform &outer) {
        for (int k = all.size() - 1; k >= 0 && url.isEmpty(); --k) {
            const Element &e = all[k];
            const QTransform t = e.turn() * outer;
            const QPointF p = t.inverted().map(QPointF(x, y));
            if (e.hidden || !e.box.contains(p))
                continue;
            if (e.kind == Element::Group)
                look(e.parts, t);
            else if (e.hasText())
                url = lay(in, e)->linkAt(p - e.box.topLeft());
            if (url.isEmpty())
                url = e.link;
        }
    };
    look(in.slide->elements, {});
    if (!url.startsWith(QLatin1String("slide:")))
        return safeLink(url) ? url : QString();
    const QString to = url.mid(6);
    int n = to == QLatin1String("next") ? beyond(i, 1) : to == QLatin1String("prev") ? beyond(i, -1) : to == QLatin1String("first") ? beyond(-1, 1) : to == QLatin1String("last") ? beyond(count(), -1) : -1;
    for (int k = 0; k < count() && n < 0; ++k)
        if (m_state.slides.at(k)->uid == to.toULongLong())
            n = k;
    return n < 0 ? QString() : QStringLiteral("slide:%1").arg(n);
}

// ── selecting ──────────────────────────────────────────────────────────────

void Deck::select(const QVector<int> &ids)
{
    if (ids == m_sel && !m_spot.id)
        return;
    stop();
    m_sel = ids;
    m_far = {-1, -1};
    m_key.clear();
    emit selChanged();
}

void Deck::selectAll()
{
    if (const Words *w = words()) {
        m_anchor = 0;
        m_caret = w->size();
        emit selChanged();
        return;
    }
    QVector<int> all;
    for (const Element &e : slide().elements)
        if (!e.locked && !e.hidden && e.role != QLatin1String("sldNum") && e.role != QLatin1String("ftr") && e.role != QLatin1String("dt"))
            all << e.id;
    select(all);
}

Level Deck::lookOf(const Element &e, const Words &w, int at, int row, int *level) const
{
    const Scene in = scene();
    int p = 0, o = 0;
    w.find(at, &p, &o);
    const Para q = w.paras.value(p);
    if (level)
        *level = q.level;
    const int l = qBound(0, q.level, LEVELS - 1);
    Level v = (e.kind == Element::Grid && e.table ? in.levels(*e.table, row) : in.levels(e)).value(l);
    if (w.levels.size() == LEVELS) {
        v.p.over(w.levels[l].p);
        v.r.over(w.levels[l].r);
    }
    v.p.over(q.stance);
    v.r.over(w.lookAt(at));
    return v;
}

QVariantMap Deck::sel() const
{
    QVariantMap m;
    const Scene in = scene();
    m[QStringLiteral("n")] = m_sel.size();
    m[QStringLiteral("writing")] = writing();
    if (m_sel.isEmpty() || !count())
        return m;
    const auto colour = [&](const Fill &f) {
        return f.kind == Fill::None ? QString() : in.colour(f.kind == Fill::Solid ? f.ink : f.kind == Fill::Gradient ? f.stops.value(0).ink : Ink::of(Bg2)).name();
    };
    static const char *kinds[] = {"shape", "picture", "table", "chart", "group"};
    QRectF all;
    bool locked = false, group = false, texts = false, shapes = false;
    QString kind;
    const Element *first = nullptr;
    for (int id : m_sel) {
        QTransform t;
        const Element *e = find(id, &t);
        if (!e)
            continue;
        if (!first)
            first = e;
        all |= t.mapRect(e->seen());
        locked |= e->locked;
        group |= e->kind == Element::Group;
        texts |= e->kind == Element::Shape && !e->isLine();
        shapes |= e->kind == Element::Shape || e->kind == Element::Picture;
        const QString k = e->isLine() ? QStringLiteral("line") : QString::fromLatin1(kinds[e->kind]);
        kind = kind.isEmpty() || kind == k ? k : QStringLiteral("mixed");
    }
    if (!first)
        return m;
    const Element &e = *first;
    const QRectF box = m_sel.size() == 1 ? e.box : all;
    m[QStringLiteral("kind")] = kind;
    m[QStringLiteral("x")] = box.x();
    m[QStringLiteral("y")] = box.y();
    m[QStringLiteral("w")] = box.width();
    m[QStringLiteral("h")] = box.height();
    m[QStringLiteral("angle")] = e.angle;
    m[QStringLiteral("locked")] = locked;
    m[QStringLiteral("group")] = group;
    m[QStringLiteral("opacity")] = e.opacity;
    m[QStringLiteral("alt")] = e.alt;
    m[QStringLiteral("name")] = e.name;
    m[QStringLiteral("link")] = e.link;
    m[QStringLiteral("shadow")] = e.shadow.on;
    m[QStringLiteral("shadowBlur")] = e.shadow.blur;
    m[QStringLiteral("shadowDist")] = e.shadow.dist;
    m[QStringLiteral("styled")] = shapes || group;
    m[QStringLiteral("geom")] = e.geom;
    const Element *k = &e;                      // of a group, its first shape speaks for it
    while (k->kind == Element::Group && !k->parts.isEmpty())
        k = &k->parts.first();
    const Fill f = in.fill(*k);
    const Line l = in.line(*k);
    m[QStringLiteral("fill")] = colour(f);
    m[QStringLiteral("fillInk")] = f.kind == Fill::Solid ? inkText(f.ink) : f.kind == Fill::Gradient ? inkText(f.stops.value(0).ink) : QString();
    m[QStringLiteral("fill2")] = f.kind == Fill::Gradient ? in.colour(f.stops.last().ink).name() : QString();
    m[QStringLiteral("fillAngle")] = f.angle;
    m[QStringLiteral("line")] = colour(l.fill);
    m[QStringLiteral("lineInk")] = l.fill.kind == Fill::Solid ? inkText(l.fill.ink) : QString();
    m[QStringLiteral("lineWidth")] = l.width;
    m[QStringLiteral("dash")] = l.dash;
    m[QStringLiteral("head")] = int(l.head);
    m[QStringLiteral("tail")] = int(l.tail);
    const bool round = e.geom == QLatin1String("roundRect");
    m[QStringLiteral("canRound")] = round || e.geom == QLatin1String("rect");
    m[QStringLiteral("radius")] = round ? e.knob("adj", 16667) / 100000 * qMin(e.box.width(), e.box.height()) : 0;
    if (e.kind == Element::Picture && e.media) {
        m[QStringLiteral("cropped")] = e.crop != QRectF(0, 0, 1, 1);
        m[QStringLiteral("pixels")] = QStringLiteral("%1 × %2").arg(e.media->size.width()).arg(e.media->size.height());
    }
    const Words *w = nullptr;
    int row = 0, at = 0;
    if (e.kind == Element::Grid && e.table) {
        const QRect c = cells();
        row = c.y();
        const Cell &cell = e.table->at(c.y(), c.x());
        w = &cell.words;
        m[QStringLiteral("rows")] = e.table->rows.size();
        m[QStringLiteral("cols")] = e.table->cols.size();
        m[QStringLiteral("head")] = e.table->head;
        m[QStringLiteral("oneCell")] = c.width() * c.height() == 1;
        m[QStringLiteral("merged")] = cell.across > 1 || cell.down > 1;
        m[QStringLiteral("fill")] = colour(cell.fill);
        m[QStringLiteral("fillInk")] = cell.fill.kind == Fill::Solid ? inkText(cell.fill.ink) : QString();
        m[QStringLiteral("anchor")] = cell.words.anchor;
        texts = true;
    } else if (k->kind == Element::Shape) {
        w = &k->words;
        const Words frame = in.frame(*k);
        m[QStringLiteral("anchor")] = frame.anchor;
        m[QStringLiteral("fit")] = int(frame.fit);
        m[QStringLiteral("inset")] = frame.l;
        m[QStringLiteral("columns")] = frame.columns;
    }
    if (e.kind == Element::Graph && e.chart) {
        static const char *charts[] = {"columns", "bars", "lines", "area", "pie", "ring", "scatter"};
        const Chart &c = *e.chart;
        m[QStringLiteral("chart")] = QString::fromLatin1(charts[c.kind]);
        m[QStringLiteral("stack")] = int(c.stack);
        m[QStringLiteral("legend")] = c.legend;
        m[QStringLiteral("labels")] = c.labels;
        m[QStringLiteral("grid")] = c.grid;
        m[QStringLiteral("smooth")] = c.smooth;
        m[QStringLiteral("title")] = c.title;
    }
    m[QStringLiteral("text")] = texts && w;
    if (texts && w) {
        if (m_spot.id == e.id) {
            at = qMin(m_caret, m_anchor);
            if (m_caret != m_anchor)
                ++at;                           // the look is that of the letter before
        } else if (!w->paras.isEmpty() && w->paras[0].size()) {
            at = 1;
        }
        int level = 0;
        const Level v = lookOf(k->kind == Element::Shape ? *k : e, *w, at, row, &level);
        Look r = v.r;
        if (m_spot.id == e.id && m_caret == m_anchor)
            r.over(m_next);
        m[QStringLiteral("font")] = in.font(r.font.isEmpty() ? QStringLiteral("+mn-lt") : r.font);
        m[QStringLiteral("fontIs")] = r.font;
        m[QStringLiteral("size")] = r.size;
        m[QStringLiteral("bold")] = r.bold;
        m[QStringLiteral("italic")] = r.italic;
        m[QStringLiteral("under")] = r.under;
        m[QStringLiteral("strike")] = r.strike;
        m[QStringLiteral("caps")] = r.caps == 2;
        m[QStringLiteral("letters")] = r.spacing;
        m[QStringLiteral("ink")] = in.colour(r.ink).name();
        m[QStringLiteral("inkIs")] = inkText(r.ink);
        m[QStringLiteral("url")] = r.link;
        m[QStringLiteral("align")] = int(v.p.align);
        m[QStringLiteral("marks")] = int(v.p.marks);
        m[QStringLiteral("level")] = level;
        m[QStringLiteral("spacing")] = v.p.spacing;
        m[QStringLiteral("before")] = v.p.before;
        m[QStringLiteral("after")] = v.p.after;
        m[QStringLiteral("marked")] = m_caret != m_anchor && writing();
    }
    return m;
}

QVariantMap Deck::slideInfo() const
{
    QVariantMap m;
    if (!count())
        return m;
    const Slide &s = slide();
    const Master &t = m_state.masterOf(s);
    m[QStringLiteral("layout")] = s.layout;
    m[QStringLiteral("hidden")] = s.hidden;
    m[QStringLiteral("master")] = s.masterShown;
    m[QStringLiteral("theme")] = t.key.isEmpty() ? t.name : t.key;
    m[QStringLiteral("picks")] = picks().size();
    const Scene in = scene();
    const Fill &g = in.ground();
    m[QStringLiteral("grounded")] = s.grounded;
    m[QStringLiteral("ground")] = in.colour(g.kind == Fill::Gradient ? g.stops.value(0).ink : g.ink).name();
    m[QStringLiteral("groundInk")] = s.grounded ? inkText(g.kind == Fill::Gradient ? g.stops.value(0).ink : g.ink) : QString();
    QString all = m[QStringLiteral("groundInk")].toString();
    if (s.grounded && g.kind == Fill::Gradient) {
        all = QStringLiteral("blend:%1").arg(double(g.angle));
        for (const Fill::Stop &q : g.stops)
            all += u':' + in.colour(q.ink).name();
    }
    m[QStringLiteral("groundIs")] = all;
    m[QStringLiteral("ground2")] = g.kind == Fill::Gradient ? in.colour(g.stops.last().ink).name() : QString();
    QVariantList c;
    for (QRgb rgb : t.colours)
        c << QColor(rgb).name();
    m[QStringLiteral("colours")] = c;
    m[QStringLiteral("headFont")] = t.headFont;
    m[QStringLiteral("bodyFont")] = t.bodyFont;
    QVariantMap p = passing(m_now);
    for (auto it = p.constBegin(); it != p.constEnd(); ++it)
        m[QStringLiteral("pass_") + it.key()] = it.value();
    return m;
}

// ── changing what is selected ──────────────────────────────────────────────

/** Its box follows its text, if it is one of that kind. */
void Deck::fitText(Slide &s, int id) const
{
    Element *e = findElement(s.elements, id);
    if (!e)
        return;
    const Scene in = scene();
    if (e->kind == Element::Grid && e->table) {
        const Spread sp = spread(in, *e);
        for (int r = 0; r < e->table->rows.size() && r + 1 < sp.y.size(); ++r)
            if (std::fabs(sp.y[r + 1] - sp.y[r] - e->table->rows[r]) > .01)
                e->table->rows[r] = float(sp.y[r + 1] - sp.y[r]);
        e->box.setSize({sp.x.last(), sp.y.last()});
        return;
    }
    if (e->kind != Element::Shape || e->isHolder())
        return;
    const Words f = in.frame(*e);
    if (f.fit != Words::Grow)
        return;
    const LaidP l = lay(in, *e, true);
    QRectF b = e->box;
    const bool side = !f.turn.isEmpty();
    const double h = (side ? l->wide : l->tall) + f.t + f.b;
    if (f.anchor == 1) b.setTop(b.center().y() - h / 2);
    else if (f.anchor == 2) b.setTop(b.bottom() - h);
    b.setHeight(h);
    if (!f.wrap && !side) {
        const double w = l->wide + f.l + f.r;
        const int a = lookOf(*e, e->words, 0, 0).p.align;
        if (a == Stance::Centre) b.setLeft(b.center().x() - w / 2);
        else if (a == Stance::ToRight) b.setLeft(b.right() - w);
        b.setWidth(w);
    }
    // Turned things stay where their first line is.
    const QPointF was = e->turn().map(e->box.topLeft());
    e->box = b;
    if (e->angle != 0)
        e->box.translate(was - e->turn().map(b.topLeft()));
}

QRect Deck::cells() const
{
    const Element *e = m_sel.size() == 1 ? find(m_sel[0]) : nullptr;
    if (!e || e->kind != Element::Grid || !e->table)
        return {};
    const int R = e->table->rows.size(), C = e->table->cols.size();
    if (m_spot.id != e->id)
        return {0, 0, C, R};
    QRect a(m_spot.c, m_spot.r, 1, 1);
    if (m_far.x() >= 0)
        a |= QRect(m_far, QSize(1, 1));
    return a & QRect(0, 0, C, R);
}

void Deck::eachWords(Slide &s, const std::function<void(Words &, int, int)> &f) const
{
    if (m_spot.id && m_far.x() < 0) {
        if (Words *w = wordsIn(s))
            f(*w, qMin(m_caret, m_anchor), qMax(m_caret, m_anchor));
        return;
    }
    const QRect some = cells();
    const std::function<void(Element &)> one = [&](Element &e) {
        if (e.kind == Element::Shape && !e.isLine()) {
            if (e.words.paras.isEmpty())
                e.words.paras << Para();
            f(e.words, 0, e.words.size());
        } else if (e.kind == Element::Grid && e.table) {
            for (int r = 0; r < e.table->rows.size(); ++r)
                for (int c = 0; c < e.table->cols.size(); ++c)
                    if (some.isNull() || some.contains(c, r)) {
                        Words &w = e.table->at(r, c).words;
                        f(w, 0, w.size());
                    }
        }
        for (Element &p : e.parts)
            one(p);
    };
    for (int id : m_sel)
        if (Element *e = findElement(s.elements, id))
            one(*e);
}

void Deck::set(const QString &what, const QVariant &v)
{
    if (m_sel.isEmpty())
        return;
    static const QSet<QString> letters = {"font", "size", "bold", "italic", "under", "strike", "ink", "mark", "caps", "letters", "url", "bigger", "smaller", "raise", "plain"},
                               stances = {"align", "marks", "level", "spacing", "before", "after"}, frames = {"anchor", "fit", "inset", "columns"};
    const QString t = v.toString();
    if (letters.contains(what)) {
        Look l;                                 // where a switch goes to is decided once
        const auto apply = [&](Look &k) {
            const auto give = [&](Look::Bit b) { k.set |= b; };
            if (what == QLatin1String("font")) { give(Look::Font); k.font = t.left(100); }
            else if (what == QLatin1String("size")) { give(Look::Size); k.size = float(num(v, 1, 4000)); }
            else if (what == QLatin1String("bold")) { give(Look::Bold); k.bold = v.toBool(); }
            else if (what == QLatin1String("italic")) { give(Look::Italic); k.italic = v.toBool(); }
            else if (what == QLatin1String("under")) { give(Look::Under); k.under = v.toBool(); }
            else if (what == QLatin1String("strike")) { give(Look::Strike); k.strike = v.toBool(); }
            else if (what == QLatin1String("caps")) { give(Look::Caps); k.caps = v.toBool() ? 2 : 0; }
            else if (what == QLatin1String("letters")) { give(Look::Spacing); k.spacing = float(num(v, -100, 100)); }
            else if (what == QLatin1String("raise")) { give(Look::Base); k.base = float(num(v, -1, 1)); }
            else if (what == QLatin1String("ink")) { give(Look::Colour); k.ink = inkFrom(t).kind == Ink::None ? Ink::of(Tx1) : inkFrom(t); }
            else if (what == QLatin1String("mark")) { give(Look::Mark); k.mark = inkFrom(t); }
            else if (what == QLatin1String("url")) k.link = safeLink(t) || t.startsWith(QLatin1String("slide:")) ? t : QString();
            else if (what == QLatin1String("plain")) k = Look();
        };
        if (m_spot.id && m_far.x() < 0 && m_caret == m_anchor && words() && words()->size()) {
            if (what == QLatin1String("bigger") || what == QLatin1String("smaller")) {
                const double s = sel().value(QStringLiteral("size")).toDouble();
                m_next.set |= Look::Size;
                m_next.size = float(qBound(1., s + (what == QLatin1String("bigger") ? 1 : -1) * (s >= 24 ? 4 : s >= 12 ? 2 : 1), 4000.));
            } else {
                apply(m_next);
            }
            emit selChanged();
            return;
        }
        edit(QStringLiteral("text-") + what, [&](Slide &s) {
            const double now = sel().value(QStringLiteral("size")).toDouble();
            eachWords(s, [&](Words &w, int a, int b) {
                if (what == QLatin1String("bigger") || what == QLatin1String("smaller")) {
                    const float step = float((what == QLatin1String("bigger") ? 1 : -1) * (now >= 24 ? 4 : now >= 12 ? 2 : 1));
                    w.restyle(a, b, [&](Look &k) { k.size = qMax(1.f, (k.set & Look::Size ? k.size : float(now)) + step); k.set |= Look::Size; });
                } else {
                    w.restyle(a, b, apply);
                }
            });
            for (int id : m_sel)
                fitText(s, id);
        });
        return;
    }
    if (stances.contains(what)) {
        const double size = qMax(1., sel().value(QStringLiteral("size")).toDouble());
        edit(QStringLiteral("para-") + what, [&](Slide &s) {
            eachWords(s, [&](Words &w, int a, int b) {
                int p1, p2, o;
                w.find(a, &p1, &o);
                w.find(b, &p2, &o);
                for (int i = p1; i <= p2 && i < w.paras.size(); ++i) {
                    Stance &k = w.paras[i].stance;
                    if (what == QLatin1String("align")) { k.set |= Stance::Align; k.align = Stance::Side(qBound(0, v.toInt(), 3)); }
                    else if (what == QLatin1String("spacing")) { k.set |= Stance::Spacing; k.spacing = float(num(v, .3, 10)); }
                    else if (what == QLatin1String("before")) { k.set |= Stance::Before; k.before = -float(num(v, 0, 500)); }
                    else if (what == QLatin1String("after")) { k.set |= Stance::After; k.after = -float(num(v, 0, 500)); }
                    else if (what == QLatin1String("level")) { w.paras[i].level = qBound(0, w.paras[i].level + v.toInt(), LEVELS - 1); }
                    else if (what == QLatin1String("marks")) {
                        k.set |= Stance::Bullet | Stance::Left | Stance::Indent;
                        k.marks = Stance::Marks(qBound(0, v.toInt(), 2));
                        k.sign = QStringLiteral("•");
                        const float step = float(size * (k.marks == Stance::Number ? 1.5 : 1.1));
                        k.left = k.marks == Stance::NoMark ? 0 : step * float(1 + w.paras[i].level);
                        k.indent = k.marks == Stance::NoMark ? 0 : -step;
                    }
                }
            });
            for (int id : m_sel)
                fitText(s, id);
        });
        return;
    }
    if (what == QLatin1String("crop") && m_sel.size() == 1) {
        edit({}, [&](Slide &s) {
            Element *e = findElement(s.elements, m_sel[0]);
            if (!e || e->kind != Element::Picture || e->crop.isEmpty())
                return;
            // Back to all of it, at the size it has now.
            const QRectF c = e->crop, b = e->box;
            const double w = b.width() / c.width(), h = b.height() / c.height();
            e->box = QRectF(b.x() - c.x() * w, b.y() - c.y() * h, w, h);
            e->crop = QRectF(0, 0, 1, 1);
        });
        return;
    }
    edit(QStringLiteral("set-") + what, [&](Slide &s) {
        const QRect some = cells();
        const Scene in = scene();
        const std::function<void(Element &, bool)> one = [&](Element &e, bool top) {
            const bool shape = e.kind == Element::Shape || e.kind == Element::Picture;
            if (e.isHolder() && shape) {        // from now on it says these itself
                if (what.startsWith(QLatin1String("fill")) && !e.filled) { e.fill = in.fill(e); e.filled = true; }
                if ((what.startsWith(QLatin1String("line")) || what == QLatin1String("dash")) && !e.lined) { e.line = in.line(e); e.lined = true; }
            }
            if (what == QLatin1String("x") || what == QLatin1String("y") || what == QLatin1String("w") || what == QLatin1String("h")) {
                if (!top)
                    return;
                QRectF b = e.box;
                const double d = num(v, -20000, 20000);
                if (what == QLatin1String("x")) b.moveLeft(d);
                else if (what == QLatin1String("y")) b.moveTop(d);
                else if (what == QLatin1String("w")) { if (e.kind == Element::Picture && b.width() > 0) b.setHeight(b.height() * qMax(1., d) / b.width()); b.setWidth(qMax(1., d)); }
                else { if (e.kind == Element::Picture && b.height() > 0) b.setWidth(b.width() * qMax(1., d) / b.height()); b.setHeight(qMax(1., d)); }
                refit(e, b);
                return;
            }
            if (what == QLatin1String("angle")) { if (top) e.angle = float(std::fmod(num(v, -3600, 3600) + 3600, 360)); }
            else if (what == QLatin1String("opacity")) { if (top || e.kind != Element::Group) e.opacity = float(num(v, 0, 1)); }
            else if (what == QLatin1String("alt")) { if (top) e.alt = t.left(4000); }
            else if (what == QLatin1String("name")) { if (top) e.name = t.left(300); }
            else if (what == QLatin1String("link")) { if (top) e.link = safeLink(t) || t.startsWith(QLatin1String("slide:")) ? t : QString(); }
            else if (what == QLatin1String("flipH")) { if (top) e.flipH = !e.flipH; }
            else if (what == QLatin1String("flipV")) { if (top) e.flipV = !e.flipV; }
            else if (frames.contains(what)) {
                const auto give = [&](Words &w) {
                    if (what == QLatin1String("anchor")) { w.set |= Words::Anchor; w.anchor = quint8(qBound(0, v.toInt(), 2)); }
                    else if (what == QLatin1String("fit")) { w.set |= Words::FitS; w.fit = Words::Fit(qBound(0, v.toInt(), 2)); }
                    else if (what == QLatin1String("inset")) { w.set |= Words::Inset; w.l = w.r = float(num(v, 0, 500)); w.t = w.b = w.l / 2; }
                    else { w.set |= Words::Columns; w.columns = qBound(1, v.toInt(), 9); w.gutter = 18; }
                };
                if (e.kind == Element::Shape)
                    give(e.words);
                else if (e.kind == Element::Grid && e.table)
                    for (int r = some.top(); r <= some.bottom(); ++r)
                        for (int c = some.left(); c <= some.right(); ++c)
                            give(e.table->at(r, c).words);
                fitText(s, e.id);
            } else if (e.kind == Element::Grid && e.table && what == QLatin1String("fill")) {
                for (int r = some.top(); r <= some.bottom(); ++r)
                    for (int c = some.left(); c <= some.right(); ++c)
                        e.table->at(r, c).fill = Fill::of(inkFrom(t));
            } else if (e.kind == Element::Grid && e.table && (what == QLatin1String("line") || what == QLatin1String("lineWidth"))) {
                for (int r = some.top(); r <= some.bottom(); ++r)
                    for (int c = some.left(); c <= some.right(); ++c)
                        for (Line &l : e.table->at(r, c).side) {
                            if (what == QLatin1String("line")) l.fill = Fill::of(inkFrom(t));
                            else l.width = float(num(v, 0, 60));
                        }
            } else if (shape) {
                if (what == QLatin1String("fill")) {
                    if (!e.isLine()) e.fill = Fill::of(inkFrom(t));
                    e.filled = true;
                } else if (what == QLatin1String("fill2")) {
                    const Ink a = e.fill.kind == Fill::Solid ? e.fill.ink : e.fill.stops.value(0).ink, b = inkFrom(t);
                    if (b.kind == Ink::None) {
                        e.fill = Fill::of(a);
                    } else {
                        const float angle = e.fill.kind == Fill::Gradient ? e.fill.angle : 90;
                        e.fill = Fill();
                        e.fill.kind = Fill::Gradient;
                        e.fill.angle = angle;
                        e.fill.stops = {{0, a.kind == Ink::None ? Ink::of(Accent1) : a}, {1, b}};
                    }
                } else if (what == QLatin1String("fillAngle")) { e.fill.angle = float(num(v, 0, 360)); }
                else if (what == QLatin1String("line")) { e.line.fill = Fill::of(inkFrom(t)); if (e.line.width <= 0) e.line.width = 1; e.lined = true; }
                else if (what == QLatin1String("lineWidth")) { e.line.width = float(num(v, 0, 200)); if (e.line.fill.kind == Fill::None && e.line.width > 0) e.line.fill = Fill::of(Ink::of(Tx1)); e.lined = true; }
                else if (what == QLatin1String("dash")) { e.line.dash = t.left(20); }
                else if (what == QLatin1String("head")) { e.line.head = Line::End(qBound(0, v.toInt(), 5)); }
                else if (what == QLatin1String("tail")) { e.line.tail = Line::End(qBound(0, v.toInt(), 5)); }
                else if (what == QLatin1String("shadow")) {
                    const Shadow plain;
                    e.shadow.on = v.toBool();
                    if (e.shadow.ink.kind == Ink::None) { e.shadow = plain; e.shadow.on = v.toBool(); e.shadow.ink = Ink::of(QColor(Qt::black)).withAlpha(.32f); e.shadow.blur = 18; e.shadow.dist = 6; }
                } else if (what == QLatin1String("shadowBlur")) { e.shadow.blur = float(num(v, 0, 200)); }
                else if (what == QLatin1String("shadowDist")) { e.shadow.dist = float(num(v, 0, 200)); }
                else if (what == QLatin1String("radius") && (e.geom == QLatin1String("rect") || e.geom == QLatin1String("roundRect"))) {
                    const double side = qMax(1e-6, qMin(e.box.width(), e.box.height())), r = num(v, 0, side / 2);
                    e.geom = r > 0 ? QStringLiteral("roundRect") : QStringLiteral("rect");
                    e.adj.clear();
                    if (r > 0)
                        e.setKnob("adj", r / side * 100000);
                } else if (what == QLatin1String("geom") && knownShape(t) && !e.isLine()) {
                    e.geom = t;
                    e.adj.clear();
                    e.strokes.clear();
                }
            }
            if (e.kind == Element::Group && what != QLatin1String("angle"))
                for (Element &p : e.parts)
                    one(p, false);
        };
        for (int id : std::as_const(m_sel))
            if (Element *e = findElement(s.elements, id))
                one(*e, true);
    });
}

void Deck::put(Element e, bool wr)
{
    int id = 0;
    edit({}, [&](Slide &s) {
        if (s.elements.size() >= MAX_ELEMENTS)
            return;
        renumber(s, e);
        id = e.id;
        s.elements << e;
        fitText(s, id);
    });
    if (!id)
        return;
    select({id});
    if (wr)
        write(id);
}

void Deck::dress(Element &e) const
{
    const Scene in = scene();
    if (e.isLine()) {
        e.line.fill = Fill::of(Ink::of(Tx1));
        e.line.width = 1.5f;
        return;
    }
    e.fill = Fill::of(Ink::of(Accent1));
    Levels l(LEVELS);
    for (Level &k : l) {
        k.p.set = Stance::Align;
        k.p.align = Stance::Centre;
        k.r.set = Look::Colour | Look::Size;
        k.r.ink = Ink::of(qGray(in.colour(Ink::of(Accent1)).rgb()) > 150 ? (in.master->dark() ? Bg1 : Tx1) : in.master->dark() ? Tx1 : Bg1);
        k.r.size = 18;
    }
    e.words.levels = l;
    e.words.set = Words::Anchor;
    e.words.anchor = 1;
}

void Deck::addText()
{
    const QSizeF z = m_state.size;
    Element e = textBox(QRectF(z.width() / 2 - 160, z.height() / 2 - 16, 320, 32));
    put(e, true);
}

void Deck::addShape(const QString &geom)
{
    if (!knownShape(geom))
        return;
    const QSizeF z = m_state.size;
    Element e;
    e.geom = geom;
    const double off = 12 * (slide().elements.size() % 6);
    e.box = QRectF(z.width() / 2 - 80 + off, z.height() / 2 - 60 + off, 160, 120);
    if (e.isLine())
        e.box = QRectF(z.width() / 2 - 120, z.height() / 2 + off, 240, 0);
    e.name = QStringLiteral("Shape");
    dress(e);
    put(e);
}

void Deck::putStroke(const QVector<QPointF> &points)
{
    if (points.size() < 2)
        return;
    Element e;
    e.name = QStringLiteral("Drawing");
    e.geom.clear();
    Stroke s = smooth(points, &e.box);
    s.filled = false;
    e.strokes << s;
    e.line.fill = Fill::of(Ink::of(Tx1));
    e.line.width = 2.5f;
    e.line.roundCap = true;
    put(e);
}

int Deck::freeHolder(bool picture) const
{
    for (const Element &e : slide().elements) {
        const QString k = e.role;
        if (e.isHolder() && e.kind == Element::Shape && e.words.empty() && (k == QLatin1String("pic") || (k == QLatin1String("obj") && (!picture || m_sel.contains(e.id))) || (!picture && (k == QLatin1String("tbl") || k == QLatin1String("chart")))))
            return e.id;
    }
    return 0;
}

QString Deck::putPicture(const QByteArray &bytes, const QPointF &at, const QString &name, int into)
{
    const MediaP m = Media::of(bytes);
    if (!m || m->size.isEmpty())
        return QStringLiteral("That is not a picture that can be shown here");
    const Scene in = scene();
    Element e;
    e.kind = Element::Picture;
    e.name = name.isEmpty() ? QStringLiteral("Picture") : name.left(200);
    e.media = m;
    e.fill = Fill();
    const double a = double(m->size.width()) / m->size.height();
    const Element *hole = find(into ? into : freeHolder(true));
    if (hole && hole->isHolder() && (at.x() < 0 || in.place(*hole).contains(at))) {
        // Fills the place that was kept for it, cut where it does not fit.
        const QRectF b = in.place(*hole);
        const double k = b.width() / qMax(1., b.height());
        e.box = b;
        e.crop = a > k ? QRectF((1 - k / a) / 2, 0, k / a, 1) : QRectF(0, (1 - a / k) / 2, 1, a / k);
        e.geom = hole->geom.isEmpty() ? QStringLiteral("rect") : hole->geom;
        const int id = hole->id;
        edit({}, [&](Slide &s) {
            for (Element &k2 : s.elements)
                if (k2.id == id) {
                    e.id = id;
                    k2 = e;
                }
        });
        select({id});
        return {};
    }
    const QSizeF z = m_state.size;
    QSizeF size(m->size.width() * .75, m->size.height() * .75);
    const QSizeF most(z.width() * .7, z.height() * .75);
    if (size.width() > most.width() || size.height() > most.height())
        size.scale(most, Qt::KeepAspectRatio);
    const QPointF c = at.x() >= 0 ? at : QPointF(z.width() / 2, z.height() / 2);
    e.box = QRectF(c - QPointF(size.width() / 2, size.height() / 2), size);
    put(e);
    return {};
}

QString Deck::addPicture(const QString &path, double x, double y)
{
    QFile f(path);
    if (f.size() > 200 * 1024 * 1024)
        return QStringLiteral("That picture is too large");
    if (!f.open(QIODevice::ReadOnly))
        return f.errorString();
    return putPicture(f.readAll(), {x, y}, QFileInfo(path).completeBaseName());
}

void Deck::putText(const QString &text, const QPointF &at)
{
    QString t = text.left(500000);
    t.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(u'\r', u'\n');
    while (t.endsWith(u'\n'))
        t.chop(1);
    if (t.isEmpty())
        return;
    const QSizeF z = m_state.size;
    const double w = qMin(z.width() * .7, 40. + 9 * [&] { int n = 0; for (const QString &l : t.split(u'\n')) n = qMax(n, int(l.size())); return n; }());
    const QPointF c = at.x() >= 0 ? at : QPointF((z.width() - w) / 2, z.height() * .3);
    Element e = textBox(QRectF(c, QSizeF(w, 30)));
    e.words.insert(0, t);
    put(e);
}

void Deck::removeSelected()
{
    if (m_sel.isEmpty())
        return;
    const QVector<int> ids = m_sel;
    stop();
    edit({}, [&](Slide &s) {
        const Scene in = scene();
        std::function<void(QVector<Element> &, bool)> from = [&](QVector<Element> &all, bool top) {
            for (int i = all.size() - 1; i >= 0; --i) {
                Element &e = all[i];
                if (ids.contains(e.id) && !e.locked) {
                    // A place with something in it is emptied first.
                    if (top && e.isHolder() && !e.words.empty() && in.holder(e)) {
                        e.words = Words();
                        e.words.paras << Para();
                        continue;
                    }
                    all.remove(i);
                } else if (e.kind == Element::Group) {
                    from(e.parts, false);
                    if (e.parts.isEmpty())
                        all.remove(i);
                    else
                        e.box = around(e.parts);
                }
            }
        };
        from(s.elements, true);
    });
    select({});
}

/** By itself, with nothing left that it had from its place in the layout. */
Element Deck::baked(const Element &e) const
{
    if (!e.isHolder())
        return e;
    const Scene in = scene();
    Element n = e;
    n.box = in.place(e);
    n.fill = in.fill(e);
    n.line = in.line(e);
    const Words f = in.frame(e);
    Levels l = in.levels(e);
    if (e.words.levels.size() == LEVELS)
        for (int i = 0; i < LEVELS; ++i) {
            l[i].p.over(e.words.levels[i].p);
            l[i].r.over(e.words.levels[i].r);
        }
    const QVector<Para> p = e.words.paras;
    n.words = f;
    n.words.paras = p;
    n.words.levels = l;
    n.words.set = Words::Inset | Words::Anchor | Words::Wrap | Words::FitS | Words::Turn | Words::Columns;
    n.role.clear();
    n.index = 0;
    n.placed = n.filled = n.lined = true;
    return n;
}

void Deck::duplicate()
{
    if (m_sel.isEmpty())
        return;
    QVector<int> made;
    const QVector<int> ids = m_sel;
    stop();
    edit({}, [&](Slide &s) {
        QVector<Element> add;
        for (const Element &e : std::as_const(s.elements))
            if (ids.contains(e.id))
                add << baked(e);
        for (Element &e : add) {
            refit(e, e.box.translated(14, 14));
            e.locked = false;
            renumber(s, e);
            made << e.id;
            s.elements << e;
        }
    });
    if (!made.isEmpty())
        select(made);
}

void Deck::order(int how)
{
    edit({}, [&](Slide &s) {
        QVector<Element> &a = s.elements;
        const auto in = [&](const Element &e) { return m_sel.contains(e.id); };
        if (how == 2 || how == -2) {
            std::stable_partition(a.begin(), a.end(), [&](const Element &e) { return how == 2 ? !in(e) : in(e); });
        } else if (how == 1) {
            for (int i = a.size() - 2; i >= 0; --i)
                if (in(a[i]) && !in(a[i + 1]))
                    a.swapItemsAt(i, i + 1);
        } else {
            for (int i = 1; i < a.size(); ++i)
                if (in(a[i]) && !in(a[i - 1]))
                    a.swapItemsAt(i, i - 1);
        }
    });
}

void Deck::align(const QString &how)
{
    edit({}, [&](Slide &s) {
        QVector<Element *> all;
        QRectF in;
        for (Element &e : s.elements)
            if (m_sel.contains(e.id) && !e.locked) {
                all << &e;
                in |= e.seen();
            }
        // One thing alone is aligned to the slide.
        if (all.size() == 1)
            in = QRectF({}, m_state.size);
        const bool across = how == QLatin1String("across"), down = how == QLatin1String("down");
        if (across || down) {
            if (all.size() < 3)
                return;
            std::sort(all.begin(), all.end(), [&](Element *a, Element *b) { return across ? a->seen().center().x() < b->seen().center().x() : a->seen().center().y() < b->seen().center().y(); });
            double sum = 0;
            for (Element *e : all)
                sum += across ? e->seen().width() : e->seen().height();
            const double gap = ((across ? in.width() : in.height()) - sum) / (all.size() - 1);
            double at = across ? in.left() : in.top();
            for (Element *e : all) {
                const QRectF r = e->seen();
                refit(*e, e->box.translated(across ? at - r.left() : 0, across ? 0 : at - r.top()));
                at += (across ? r.width() : r.height()) + gap;
            }
            return;
        }
        for (Element *e : all) {
            const QRectF r = e->seen();
            double dx = 0, dy = 0;
            if (how == QLatin1String("left")) dx = in.left() - r.left();
            else if (how == QLatin1String("centre")) dx = in.center().x() - r.center().x();
            else if (how == QLatin1String("right")) dx = in.right() - r.right();
            else if (how == QLatin1String("top")) dy = in.top() - r.top();
            else if (how == QLatin1String("middle")) dy = in.center().y() - r.center().y();
            else if (how == QLatin1String("bottom")) dy = in.bottom() - r.bottom();
            refit(*e, e->box.translated(dx, dy));
        }
    });
}

void Deck::group()
{
    int id = 0;
    const QVector<int> ids = m_sel;
    int n = 0;
    for (const Element &e : slide().elements)
        n += ids.contains(e.id);
    if (n < 2)
        return;
    stop();
    edit({}, [&](Slide &s) {
        Element g;
        g.kind = Element::Group;
        g.name = QStringLiteral("Group");
        g.id = id = newId(s);
        int at = 0;
        for (int i = 0; i < s.elements.size();)
            if (ids.contains(s.elements[i].id)) {
                g.parts << baked(s.elements[i]);
                g.parts.last().locked = false;
                s.elements.remove(i);
                at = i;
            } else {
                ++i;
            }
        g.box = around(g.parts);
        s.elements.insert(qMin(at, int(s.elements.size())), g);
    });
    select({id});
}

void Deck::ungroup()
{
    QVector<int> out;
    const QVector<int> ids = m_sel;
    stop();
    edit({}, [&](Slide &s) {
        for (int i = 0; i < s.elements.size(); ++i) {
            const Element g = s.elements[i];
            if (g.kind != Element::Group || !ids.contains(g.id))
                continue;
            s.elements.remove(i);
            for (Element p : g.parts) {
                // Where it is seen is where it stays: its middle, turned with the group.
                const QPointF c = g.turn().map(p.box.center());
                const bool mirrored = g.flipH != g.flipV;
                p.angle = float(std::fmod((mirrored ? -p.angle : p.angle) + g.angle + 720, 360));
                p.flipH ^= g.flipH;
                p.flipV ^= g.flipV;
                p.opacity *= g.opacity;
                refit(p, p.box.translated(c - p.box.center()));
                out << p.id;
                s.elements.insert(i++, p);
            }
            --i;
        }
    });
    select(out);
}

void Deck::lock(bool on)
{
    edit({}, [&](Slide &s) {
        for (int id : std::as_const(m_sel))
            if (Element *e = findElement(s.elements, id))
                e->locked = on;
    });
}

void Deck::nudge(double dx, double dy)
{
    edit(QStringLiteral("nudge"), [&](Slide &s) {
        for (int id : std::as_const(m_sel)) {
            QTransform t;
            find(id, &t);
            Element *e = findElement(s.elements, id);
            if (e && !e->locked)
                refit(*e, e->box.translated(t.inverted().map(QPointF(dx, dy)) - t.inverted().map(QPointF())));
        }
    });
}

// ── writing ────────────────────────────────────────────────────────────────

Words *Deck::wordsIn(Slide &s) const
{
    Element *e = findElement(s.elements, m_spot.id);
    if (!e)
        return nullptr;
    if (e->kind == Element::Grid && e->table)
        return m_spot.r >= 0 && m_spot.c >= 0 && m_spot.r < e->table->rows.size() && m_spot.c < e->table->cols.size() ? &e->table->at(m_spot.r, m_spot.c).words : nullptr;
    return e->kind == Element::Shape ? &e->words : nullptr;
}

const Words *Deck::words() const
{
    const Element *e = find(m_spot.id);
    if (!e)
        return nullptr;
    if (e->kind == Element::Grid)
        return e->table && m_spot.r >= 0 && m_spot.c >= 0 && m_spot.r < e->table->rows.size() && m_spot.c < e->table->cols.size() ? &std::as_const(*e->table).at(m_spot.r, m_spot.c).words : nullptr;
    return e->kind == Element::Shape ? &e->words : nullptr;
}

LaidP Deck::laid() const
{
    const Element *e = find(m_spot.id);
    if (!e || !words())
        return nullptr;
    const Scene in = scene();
    if (e->kind != Element::Grid)
        return lay(in, *e, true);
    const Spread sp = spread(in, *e, true);
    LaidP l = sp.text[size_t(m_spot.r * e->table->cols.size() + m_spot.c)];
    if (l)
        return l;
    const Cell &c = std::as_const(*e->table).at(m_spot.r, m_spot.c);
    return lay(in, c.words, in.levels(*e->table, m_spot.r), c.words, sp.cell(*e->table, m_spot.r, m_spot.c), true);
}

void Deck::write(int id, int r, int c, int at)
{
    const Element *e = find(id);
    if (!e || e->locked)
        return;
    if (!m_sel.contains(id) || m_sel.size() != 1)
        select({id});
    if (m_spot.id && (m_spot.id != id || m_spot.r != r || m_spot.c != c))
        stop();
    m_spot = {id, r, c};
    if (!words()) {
        m_spot = {};
        return;
    }
    m_sel = {id};
    m_far = {-1, -1};
    m_caret = m_anchor = at < 0 ? words()->size() : qMin(at, words()->size());
    m_next = {};
    m_key.clear();
    emit selChanged();
}

void Deck::stop()
{
    if (!m_spot.id)
        return;
    const int id = m_spot.id;
    m_spot = {};
    m_far = {-1, -1};
    m_next = {};
    m_key.clear();
    // A box nothing was written into is not worth keeping, nor worth a step back.
    const Element *e = find(id);
    if (e && e->isText && !e->isHolder() && e->words.empty() && e->fill.kind == Fill::None && e->line.fill.kind == Fill::None) {
        const int now = m_now;
        for (int i = 0; i < here().elements.size(); ++i)
            if (here().elements[i].id == id)
                here().elements.remove(i--);
        here().stamp = newStamp();
        m_sel.removeAll(id);
        if (!m_undo.isEmpty() && m_undo.last().now == now && m_undo.last().state.slides.at(now)->elements.size() == slide().elements.size())
            m_undo.removeLast();
        emit changed();
    }
    emit selChanged();
}

void Deck::setCaret(int at, bool keep)
{
    const Words *w = words();
    if (!w)
        return;
    m_caret = qBound(0, at, w->size());
    if (!keep)
        m_anchor = m_caret;
    m_far = {-1, -1};
    m_next = {};
    m_key.clear();
    emit selChanged();
}

void Deck::editWords(const QString &key, const std::function<void(Words &)> &f)
{
    if (!words())
        return;
    const int id = m_spot.id;
    edit(key, [&](Slide &s) {
        if (Words *w = wordsIn(s)) {
            if (w->paras.isEmpty())
                w->paras << Para();
            f(*w);
            w->tidy();
        }
        fitText(s, id);
    });
}

void Deck::type(const QString &text)
{
    QString t = text;
    t.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(u'\r', u'\n');
    t.remove(QChar(0));
    const Words *now = words();
    if (t.isEmpty() || !now || now->size() + t.size() > 1000000)
        return;
    // "- " and "1. " at the beginning are the beginning of a list.
    if (t == QLatin1String(" ") && m_caret == m_anchor) {
        int p, o;
        now->find(m_caret, &p, &o);
        const QString before = now->paras.value(p).text().left(o);
        const bool sign = before == QLatin1String("-") || before == QLatin1String("*"), number = before == QLatin1String("1.") || before == QLatin1String("1)");
        if (sign || number) {
            editWords({}, [&](Words &w) { w.remove(m_caret - o, m_caret); });
            m_caret = m_anchor = m_caret - o;
            set(QStringLiteral("marks"), sign ? 1 : 2);
            return;
        }
    }
    const int a = qMin(m_caret, m_anchor), b = qMax(m_caret, m_anchor);
    const Look next = m_next;
    editWords(a == b ? QStringLiteral("type") : QString(), [&](Words &w) {
        Look l = w.lookAt(a == b ? a : a + 1);
        if (a != b)
            w.remove(a, b);
        l.over(next);
        w.insert(a, t, next.set || a != b ? &l : nullptr);
    });
    m_key = QStringLiteral("type");
    m_next = {};
    m_caret = m_anchor = a + t.size();
    emit selChanged();
}

void Deck::newline(bool soft)
{
    const Words *w = words();
    if (!w)
        return;
    int p, o;
    w->find(m_caret, &p, &o);
    // Return on an empty point ends the list.
    if (!soft && m_caret == m_anchor && w->paras.value(p).size() == 0 && sel().value(QStringLiteral("marks")).toInt()) {
        if (w->paras.value(p).level)
            set(QStringLiteral("level"), -1);
        else
            set(QStringLiteral("marks"), 0);
        return;
    }
    type(soft ? QString(QChar(0x2028)) : QStringLiteral("\n"));
}

void Deck::erase(bool back, bool word)
{
    const Words *w = words();
    if (!w)
        return;
    int a = m_caret, b = m_anchor;
    if (a == b) {
        int p, o;
        w->find(a, &p, &o);
        if (back && !o) {
            const Para q = w->paras.value(p);
            if (sel().value(QStringLiteral("marks")).toInt()) {
                set(QStringLiteral("marks"), 0);
                return;
            }
            if (q.level) {
                set(QStringLiteral("level"), -1);
                return;
            }
        }
        const LaidP l = laid();
        b = l ? l->next(a, back, word) : a + (back ? -1 : 1);
        if (b < 0 || a == b)
            return;
    }
    if (a > b)
        std::swap(a, b);
    editWords(QStringLiteral("erase"), [&](Words &k) { k.remove(a, b); });
    m_caret = m_anchor = a;
    emit selChanged();
}

void Deck::indent(int by) { set(QStringLiteral("level"), by); }

QString Deck::marked() const
{
    const Words *w = words();
    return w && m_caret != m_anchor ? w->mid(qMin(m_caret, m_anchor), qMax(m_caret, m_anchor)).plain() : QString();
}

// ── to other programs and back ─────────────────────────────────────────────

QMimeData *Deck::pack(const State &s, bool slides) const
{
    auto *m = new QMimeData;
    QString why;
    m->setData(slides ? SLIDES : PARTS, writePptx(s, QStringLiteral("pptx"), &why));
    return m;
}

void Deck::copy()
{
    if (const Words *w = words(); w && m_caret != m_anchor && m_far.x() < 0) {
        State s = m_state;
        s.slides = {SlideP(new Slide)};
        Element e = textBox(QRectF(0, 0, 400, 40));
        e.id = 2;
        e.words.paras = w->mid(qMin(m_caret, m_anchor), qMax(m_caret, m_anchor)).paras;
        s.slides[0]->elements << e;
        s.slides[0]->layout = qMax(0, layoutLike(*s.masters.at(0), QStringLiteral("blank")));
        QMimeData *m = pack(s, false);
        m->setText(marked().replace(QChar(0x2028), u'\n'));
        QGuiApplication::clipboard()->setMimeData(m);
        return;
    }
    if (m_sel.isEmpty())
        return copySlides();
    State s = m_state;
    SlideP one(new Slide);
    one->master = slide().master;
    one->layout = slide().layout;
    QStringList text;
    for (int id : std::as_const(m_sel)) {
        QTransform t;
        const Element *e = find(id, &t);
        if (!e)
            continue;
        Element n = baked(*e);
        n.box.translate(t.map(n.box.center()) - n.box.center());
        one->elements << n;
        eachElement(QVector<Element>{n}, [&](const Element &k) {
            if (k.hasText())
                text << k.words.plain();
            if (k.kind == Element::Grid && k.table)
                for (int r = 0; r < k.table->rows.size(); ++r) {
                    QStringList row;
                    for (int c = 0; c < k.table->cols.size(); ++c)
                        row << std::as_const(*k.table).at(r, c).words.plain().replace(u'\n', u' ');
                    text << row.join(u'\t');
                }
        });
    }
    s.slides = {one};
    QMimeData *m = pack(s, false);
    if (!text.isEmpty())
        m->setText(text.join(u'\n').replace(QChar(0x2028), u'\n'));
    // And as it looks, for programs that take pictures.
    const Scene in(s, 0);
    QRectF r;
    for (const Element &e : one->elements)
        r |= e.seen().adjusted(-spill(in, e), -spill(in, e), spill(in, e), spill(in, e));
    const double k = qMin(2., 2400 / qMax(1., qMax(r.width(), r.height())));
    if (!r.isEmpty()) {
        QImage im(qCeil(r.width() * k), qCeil(r.height() * k), QImage::Format_ARGB32_Premultiplied);
        im.fill(Qt::transparent);
        QPainter p(&im);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.scale(k, k);
        p.translate(-r.topLeft());
        for (const Element &e : one->elements)
            paintElement(p, in, e);
        p.end();
        m->setImageData(im);
    }
    QGuiApplication::clipboard()->setMimeData(m);
}

void Deck::cut()
{
    copy();
    if (words() && m_caret != m_anchor)
        erase(true, false);
    else if (!words() && !m_sel.isEmpty())
        removeSelected();
    else if (m_sel.isEmpty())
        removeSlides();
}

void Deck::copySlides()
{
    State s = m_state;
    s.slides.clear();
    QStringList text;
    for (int i : picks()) {
        s.slides << m_state.slides.at(i);
        text << titleOf(i);
    }
    QMimeData *m = pack(s, true);
    m->setText(text.join(u'\n'));
    QGuiApplication::clipboard()->setMimeData(m);
}

QString Deck::paste()
{
    const QMimeData *m = QGuiApplication::clipboard()->mimeData();
    if (!m)
        return {};
    if (words()) {
        State s;
        if (m->hasFormat(PARTS) && readPptx(m->data(PARTS), &s).isEmpty() && s.slides.size() == 1 && s.slides.at(0)->elements.size() == 1 && s.slides.at(0)->elements.at(0).isText) {
            const Words w = s.slides.at(0)->elements.at(0).words;
            const int a = qMin(m_caret, m_anchor), b = qMax(m_caret, m_anchor);
            editWords({}, [&](Words &k) { k.remove(a, b); k.insert(a, w); });
            m_caret = m_anchor = a + w.size();
            emit selChanged();
        } else if (m->hasText()) {
            m_key.clear();
            type(m->text().left(500000));
            m_key.clear();
        }
        return {};
    }
    if (m->hasFormat(PARTS)) {
        State s;
        const QString why = readPptx(m->data(PARTS), &s);
        if (!why.isEmpty() || s.slides.isEmpty())
            return why;
        QVector<int> made;
        edit({}, [&](Slide &k) {
            // On top of the thing it was copied from, it could not be seen.
            QVector<Element> add = s.slides.at(0)->elements;
            bool same = true;
            for (int guard = 0; same && guard < 30; ++guard) {
                same = false;
                for (const Element &e : std::as_const(add))
                    for (const Element &o : std::as_const(k.elements))
                        same |= (e.box.topLeft() - o.box.topLeft()).manhattanLength() < 1 && (e.box.bottomRight() - o.box.bottomRight()).manhattanLength() < 1;
                if (same)
                    for (Element &e : add)
                        refit(e, e.box.translated(14, 14));
            }
            for (Element &e : add) {
                if (k.elements.size() >= MAX_ELEMENTS)
                    break;
                e.locked = false;
                renumber(k, e);
                made << e.id;
                k.elements << e;
            }
        });
        select(made);
        return {};
    }
    if (m->hasFormat(SLIDES)) {
        State s;
        const QString why = readPptx(m->data(SLIDES), &s);
        if (!why.isEmpty() || count() + s.slides.size() > MAX_SLIDES)
            return why;
        mark({});
        m_picks.clear();
        const int first = m_now + 1, own = slide().master;
        int at = first;
        for (const SlideP &k : std::as_const(s.slides)) {
            SlideP n = k;
            n->uid = newStamp();
            // They put on what is worn here.
            const Layout &l = s.layoutOf(*k);
            const Master &here = *m_state.masters.at(own);
            int to = layoutLike(here, l.type);
            for (int i = 0; i < here.layouts.size(); ++i)
                if (here.layouts.at(i).name == l.name)
                    to = i;
            relayout(m_state, *n, own, to);
            m_picks << n->uid;
            m_state.slides.insert(at++, n);
        }
        m_now = first;
        m_sel.clear();
        changedAll();
        return {};
    }
    if (m->hasImage() && !(m->hasText() && !m->hasUrls() && !m->text().trimmed().isEmpty() && m->hasHtml() && !m->html().contains(QLatin1String("<img")))) {
        for (const char *f : {"image/png", "image/jpeg", "image/svg+xml", "image/gif", "image/webp"})
            if (m->hasFormat(QLatin1String(f)) && Media::of(m->data(QLatin1String(f))))
                return putPicture(m->data(QLatin1String(f)), {-1, -1}, {});
        QByteArray b;
        QBuffer o(&b);
        o.open(QIODevice::WriteOnly);
        qvariant_cast<QImage>(m->imageData()).save(&o, "PNG");
        return putPicture(b, {-1, -1}, {});
    }
    bool any = false;
    const auto urls = m->urls();
    for (const QUrl &u : urls.mid(0, 50))
        if (u.isLocalFile())
            any |= addPicture(u.toLocalFile()).isEmpty();
    if (!any && m->hasText())
        putText(m->text(), {-1, -1});
    return {};
}

// ── tables and charts ──────────────────────────────────────────────────────

namespace {

/** Fine lines and nothing else, "bands", "grid" or "bare". */
void lookTable(Table &t, const QString &look)
{
    const int R = t.rows.size(), C = t.cols.size();
    const auto rule = [](float w, float a) { Line l; l.fill = Fill::of(Ink::of(Tx1).withAlpha(a)); l.width = w; return l; };
    t.bands = look == QLatin1String("bands");
    for (int r = 0; r < R; ++r)
        for (int c = 0; c < C; ++c) {
            Cell &k = t.at(r, c);
            const bool head = t.head && !r;
            for (Line &l : k.side)
                l = Line();
            k.fill = Fill();
            const bool strong = head && look == QLatin1String("bands");
            if (look == QLatin1String("grid")) {
                for (Line &l : k.side)
                    l = rule(.75f, .35f);
            } else if (look == QLatin1String("bands")) {
                if (head) k.fill = Fill::of(Ink::of(Tx1));
                else if ((r - (t.head ? 1 : 0)) % 2 == 0) k.fill = Fill::of(Ink::of(Tx1).withAlpha(.06f));
            } else if (look != QLatin1String("bare")) {
                if (r) k.side[1] = rule(t.head && r == 1 ? 1.5f : .5f, t.head && r == 1 ? 1 : .3f);
                k.side[3] = head ? rule(1.5f, 1) : rule(r == R - 1 ? 1.5f : .5f, r == R - 1 ? 1 : .3f);
            }
            Levels l(LEVELS);
            for (Level &v : l) {
                v.r.set = Look::Size | Look::Bold | Look::Colour;
                v.r.size = 14;
                v.r.bold = head;
                v.r.ink = Ink::of(strong ? Bg1 : Tx1);
            }
            k.words.levels = l;
        }
}

Cell likeCell(const Cell &c)
{
    Cell n = c;
    n.across = n.down = 1;
    n.covered = false;
    const Para p = c.words.paras.value(0);
    Para q;
    q.stance = p.stance;
    q.end = p.runs.isEmpty() ? p.end : p.runs[0].look;
    q.end.link.clear();
    n.words.paras = {q};
    return n;
}

} // namespace

void Deck::addTable(int rows, int cols)
{
    rows = qBound(1, rows, 100);
    cols = qBound(1, cols, 50);
    const Scene in = scene();
    const QSizeF z = m_state.size;
    const Element *hole = find(freeHolder(false));
    QRectF b = hole ? in.place(*hole) : QRectF(z.width() * .1, z.height() * .3, z.width() * .8, 32. * rows);
    Element e;
    e.kind = Element::Grid;
    e.name = QStringLiteral("Table");
    e.fill = Fill();
    QSharedDataPointer<Table> t(new Table);
    t->cols = QVector<float>(cols, float(b.width() / cols));
    t->rows = QVector<float>(rows, 32);
    t->cells = QVector<Cell>(rows * cols);
    for (Cell &c : t->cells) {
        if (c.words.paras.isEmpty())
            c.words.paras << Para();
        c.words.set |= Words::Anchor;
        c.words.anchor = 1;
    }
    lookTable(*t, QStringLiteral("lines"));
    e.table = t;
    e.box = QRectF(b.topLeft(), QSizeF(b.width(), 32. * rows));
    const int id = hole ? hole->id : 0;
    put(e);
    if (id)
        edit(QString(), [&](Slide &s) { for (int i = 0; i < s.elements.size(); ++i) if (s.elements[i].id == id) s.elements.remove(i--); });
    if (id && m_undo.size() > 1)
        m_undo.removeLast();
    write(m_sel.value(0), 0, 0);
}

void Deck::table(const QString &what)
{
    const QRect at = cells();
    if (at.isNull())
        return;
    const int id = m_sel[0];
    const Spot was = m_spot;
    edit({}, [&](Slide &s) {
        Element *e = findElement(s.elements, id);
        Table &t = *e->table;
        const int R = t.rows.size(), C = t.cols.size();
        // What a cell covers, taken apart, so that rows and columns can come and go.
        const auto apart = [&](const QRect &in) {
            for (int r = 0; r < R; ++r)
                for (int c = 0; c < C; ++c)
                    if (Cell &k = t.at(r, c); (k.across > 1 || k.down > 1) && QRect(c, r, k.across, k.down).intersects(in)) {
                        for (int i = r; i < qMin(R, r + k.down); ++i)
                            for (int j = c; j < qMin(C, c + k.across); ++j)
                                if (i != r || j != c)
                                    t.at(i, j) = likeCell(k);
                        k.across = k.down = 1;
                    }
        };
        if (what == QLatin1String("rowAbove") || what == QLatin1String("rowBelow")) {
            if (R >= 1000 || (R + 1) * C > 40000)
                return;
            const int from = what == QLatin1String("rowAbove") ? at.top() : at.bottom(), to = what == QLatin1String("rowAbove") ? at.top() : at.bottom() + 1;
            apart(QRect(0, qMax(0, to - 1), C, 2));
            QVector<Cell> row;
            for (int c = 0; c < C; ++c)
                row << likeCell(t.at(from, c));
            for (int c = 0; c < C; ++c)
                t.cells.insert(to * C + c, row[c]);
            t.rows.insert(to, t.rows[from]);
            e->box.setHeight(e->box.height() + t.rows[from]);
        } else if (what == QLatin1String("colLeft") || what == QLatin1String("colRight")) {
            if (C >= 200 || (C + 1) * R > 40000)
                return;
            const int from = what == QLatin1String("colLeft") ? at.left() : at.right(), to = what == QLatin1String("colLeft") ? at.left() : at.right() + 1;
            apart(QRect(qMax(0, to - 1), 0, 2, R));
            QVector<Cell> all;
            for (int r = 0; r < R; ++r)
                for (int c = 0; c <= C; ++c)
                    all << (c < to ? t.at(r, c) : c == to ? likeCell(t.at(r, from)) : t.at(r, c - 1));
            const double wide = e->box.width();
            t.cols.insert(to, t.cols[from]);
            double sum = 0;
            for (float w : std::as_const(t.cols)) sum += w;
            for (float &w : t.cols) w = float(w * wide / sum);      // as wide as it was
            t.cells = all;
        } else if (what == QLatin1String("dropRow") || what == QLatin1String("dropCol")) {
            const bool row = what == QLatin1String("dropRow");
            if ((row ? at.height() : at.width()) >= (row ? R : C))
                return;
            apart(row ? QRect(0, at.top(), C, at.height()) : QRect(at.left(), 0, at.width(), R));
            QVector<Cell> all;
            for (int r = 0; r < R; ++r)
                for (int c = 0; c < C; ++c)
                    if (row ? r < at.top() || r > at.bottom() : c < at.left() || c > at.right())
                        all << t.at(r, c);
            const double wide = e->box.width();
            if (row)
                t.rows.remove(at.top(), at.height());
            else
                t.cols.remove(at.left(), at.width());
            t.cells = all;
            double sum = 0;
            for (float w : std::as_const(t.cols)) sum += w;
            for (float &w : t.cols) w = float(w * wide / sum);
        } else if (what == QLatin1String("merge")) {
            apart(at);
            Cell &k = t.at(at.top(), at.left());
            for (int r = at.top(); r <= at.bottom(); ++r)
                for (int c = at.left(); c <= at.right(); ++c)
                    if (r != at.top() || c != at.left()) {
                        Cell &o = t.at(r, c);
                        if (!o.words.empty()) {
                            if (k.words.empty()) k.words.paras = o.words.paras;
                            else k.words.paras += o.words.paras;
                        }
                        o = likeCell(o);
                        o.covered = true;
                    }
            k.across = at.width();
            k.down = at.height();
        } else if (what == QLatin1String("split")) {
            apart(at);
        } else if (what == QLatin1String("head")) {
            t.head = !t.head;
            lookTable(t, t.bands ? QStringLiteral("bands") : QStringLiteral("lines"));
        } else if (what.startsWith(QLatin1String("look:"))) {
            lookTable(t, what.mid(5));
        } else if (what == QLatin1String("evenCols")) {
            for (float &w : t.cols) w = float(e->box.width() / C);
        }
        fitText(s, id);
    });
    const Element *e = find(id);
    if (e && was.id) {
        m_spot = {id, qMin(was.r, int(e->table->rows.size()) - 1), qMin(was.c, int(e->table->cols.size()) - 1)};
        m_caret = m_anchor = 0;
        m_far = {-1, -1};
        emit selChanged();
    }
}

void Deck::addChart(const QString &kind)
{
    const Scene in = scene();
    const QSizeF z = m_state.size;
    const Element *hole = find(freeHolder(false));
    Element e;
    e.kind = Element::Graph;
    e.name = QStringLiteral("Chart");
    e.fill = Fill();
    e.box = hole ? in.place(*hole) : QRectF(z.width() * .18, z.height() * .24, z.width() * .64, z.height() * .6);
    QSharedDataPointer<Chart> c(new Chart);
    c->cats = QStringList{QStringLiteral("One"), QStringLiteral("Two"), QStringLiteral("Three"), QStringLiteral("Four")};
    Chart::Series a, b;
    a.name = QStringLiteral("First");
    a.values = {12, 19, 9, 24};
    b.name = QStringLiteral("Second");
    b.values = {8, 14, 15, 18};
    c->series = {a, b};
    if (kind == QLatin1String("pie") || kind == QLatin1String("ring"))
        c->series = {a};
    e.chart = c;
    const int id = hole ? hole->id : 0;
    put(e);
    if (id) {
        edit({}, [&](Slide &s) { for (int i = 0; i < s.elements.size(); ++i) if (s.elements[i].id == id) s.elements.remove(i--); });
        m_undo.removeLast();
    }
    if (!m_undo.isEmpty()) {                    // made and given its kind in one step
        chart(QStringLiteral("kind"), kind);
        m_undo.removeLast();
        m_key.clear();
    }
}

void Deck::chart(const QString &what, const QVariant &v)
{
    if (m_sel.size() != 1 || !find(m_sel[0]) || find(m_sel[0])->kind != Element::Graph)
        return;
    edit(QStringLiteral("chart-") + what, [&](Slide &s) {
        Chart &c = *findElement(s.elements, m_sel[0])->chart;
        static const QStringList kinds = {QStringLiteral("columns"), QStringLiteral("bars"), QStringLiteral("lines"), QStringLiteral("area"), QStringLiteral("pie"), QStringLiteral("ring"), QStringLiteral("scatter")};
        const int n = [&] { int k = c.cats.size(); for (const auto &x : std::as_const(c.series)) k = qMax(k, int(x.values.size())); return k; }();
        if (what == QLatin1String("kind")) {
            c.kind = Chart::Kind(qMax(0, int(kinds.indexOf(v.toString()))));
            if (c.kind == Chart::Pie || c.kind == Chart::Ring || c.kind == Chart::Scatter)
                c.stack = Chart::Beside;
        }
        else if (what == QLatin1String("stack")) c.stack = Chart::Stack(qBound(0, v.toInt(), 2));
        else if (what == QLatin1String("legend")) c.legend = v.toBool();
        else if (what == QLatin1String("labels")) c.labels = v.toBool();
        else if (what == QLatin1String("grid")) c.grid = v.toBool();
        else if (what == QLatin1String("smooth")) c.smooth = v.toBool();
        else if (what == QLatin1String("title")) c.title = v.toString().left(500);
        else if (what == QLatin1String("addRow") && n < 500) {
            while (c.cats.size() < n) c.cats << QString();
            c.cats << QString();
            for (auto &x : c.series) { while (x.values.size() < n) x.values << NAN; x.values << NAN; }
        } else if (what == QLatin1String("addCol") && c.series.size() < 50) {
            Chart::Series x;
            x.name = QStringLiteral("Series %1").arg(c.series.size() + 1);
            x.values = QVector<double>(n, NAN);
            c.series << x;
        } else if (what == QLatin1String("dropRow") && n > 1) {
            const int r = qBound(0, v.toInt(), n - 1);
            if (r < c.cats.size()) c.cats.removeAt(r);
            for (auto &x : c.series) {
                if (r < x.values.size()) x.values.remove(r);
                if (r < x.xs.size()) x.xs.remove(r);
            }
        } else if (what == QLatin1String("dropCol") && c.series.size() > 1) {
            c.series.remove(qBound(0, v.toInt(), int(c.series.size()) - 1));
        }
    });
}

QVariantList Deck::chartRows() const
{
    QVariantList rows;
    const Element *e = m_sel.size() == 1 ? find(m_sel[0]) : nullptr;
    if (!e || !e->chart)
        return rows;
    const Chart &c = *e->chart;
    int n = c.cats.size();
    QStringList head{QString()};
    for (const auto &x : c.series) {
        n = qMax(n, int(x.values.size()));
        head << x.name;
    }
    rows << QVariant(head);
    for (int i = 0; i < qMin(n, 500); ++i) {
        QStringList r{c.kind == Chart::Scatter ? QString::number(c.series.value(0).xs.value(i, i + 1)) : c.cats.value(i)};
        for (const auto &x : c.series) {
            const double v = x.values.value(i, NAN);
            r << (std::isfinite(v) ? QString::number(v, 'g', 12) : QString());
        }
        rows << QVariant(r);
    }
    return rows;
}

void Deck::setChartCell(int r, int col, const QString &t)
{
    if (r < 0 || col < 0 || r > 500 || chartRows().value(r).toStringList().value(col) == t)
        return;
    edit({}, [&](Slide &s) {
        Element *e = findElement(s.elements, m_sel[0]);
        if (!e || !e->chart || col > e->chart->series.size())
            return;
        Chart &c = *e->chart;
        if (!r) {
            if (col) c.series[col - 1].name = t.left(300);
            return;
        }
        QString plain = t.trimmed();
        if (plain.contains(u',') && !plain.contains(u'.'))
            plain.replace(u',', u'.');
        bool good = false;
        const double v = plain.toDouble(&good);
        if (col) {
            QVector<double> &x = c.series[col - 1].values;
            while (x.size() < r) x << NAN;
            x[r - 1] = good && std::isfinite(v) ? v : NAN;
        } else if (c.kind == Chart::Scatter) {
            for (auto &x : c.series) {
                while (x.xs.size() < qMax(r, int(x.values.size()))) x.xs << x.xs.size() + 1;
                x.xs[r - 1] = good && std::isfinite(v) ? v : r;
            }
        } else {
            while (c.cats.size() < r) c.cats << QString();
            c.cats[r - 1] = t.left(300);
        }
    });
}

// ── all of it ──────────────────────────────────────────────────────────────

QString Deck::exportPictures(const QString &folder, int width)
{
    const QDir d(folder);
    if (!d.exists())
        return QStringLiteral("That folder is not there");
    const QString base = QFileInfo(name()).completeBaseName();
    const int digits = QString::number(count()).size();
    for (int i = 0; i < count(); ++i) {
        // Never over a picture that is there already.
        const QString want = QStringLiteral("%1 %2").arg(base.isEmpty() ? QStringLiteral("Slide") : base).arg(i + 1, qMax(2, digits), 10, QLatin1Char('0'));
        QString file = d.filePath(want + QStringLiteral(".png"));
        for (int n = 2; QFile::exists(file) && n < 1000; ++n)
            file = d.filePath(QStringLiteral("%1 (%2).png").arg(want).arg(n));
        QSaveFile f(file);
        if (!f.open(QIODevice::WriteOnly) || !paintImage(m_state, i, qBound(320, width, 7680)).convertToFormat(QImage::Format_RGB32).save(&f, "PNG", 60) || !f.commit())
            return f.errorString().isEmpty() ? QStringLiteral("It could not be written") : f.errorString();
    }
    return {};
}

int Deck::findNext(const QString &text, bool back)
{
    if (text.isEmpty())
        return 0;
    struct Hit { int slide; Spot at; int pos; };
    QVector<Hit> all;
    for (int i = 0; i < count(); ++i)
        eachElement(m_state.slides.at(i)->elements, [&](const Element &e) {
            const auto in = [&](const Words &w, int r, int c) {
                const QString t = w.plain();
                for (int p = t.indexOf(text, 0, Qt::CaseInsensitive); p >= 0 && all.size() < 100000; p = t.indexOf(text, p + text.size(), Qt::CaseInsensitive))
                    all.append({i, {e.id, r, c}, p});
            };
            if (e.kind == Element::Shape)
                in(e.words, -1, -1);
            else if (e.kind == Element::Grid && e.table)
                for (int k = 0; k < e.table->cells.size(); ++k)
                    in(std::as_const(e.table->cells)[k].words, k / e.table->cols.size(), k % e.table->cols.size());
        });
    if (all.isEmpty())
        return 0;
    int now = -1;
    for (int i = 0; i < all.size(); ++i)
        if (all[i].slide == m_now && all[i].at.id == m_spot.id && all[i].at.r == m_spot.r && all[i].at.c == m_spot.c && all[i].pos == qMin(m_caret, m_anchor))
            now = i;
    if (now < 0) {
        for (int i = 0; i < all.size() && now < 0; ++i)
            if (all[i].slide >= m_now)
                now = back ? i : i - 1;
        if (now < 0)
            now = back ? 0 : -1;
    }
    const Hit h = all[(now + (back ? -1 : 1) + all.size()) % all.size()];
    setCurrent(h.slide);
    write(h.at.id, h.at.r, h.at.c, h.pos);
    setCaret(h.pos + text.size(), true);
    return all.size();
}

int Deck::replaceAll(const QString &text, const QString &with)
{
    if (text.isEmpty())
        return 0;
    stop();
    int n = 0;
    State s = m_state;
    for (SlideP &p : s.slides) {
        int here = 0;
        SlideP k = p;
        eachElement(k->elements, [&](Element &e) {
            const auto in = [&](Words &w) {
                const QString t = w.plain();
                QVector<int> at;
                for (int i = t.indexOf(text, 0, Qt::CaseInsensitive); i >= 0; i = t.indexOf(text, i + text.size(), Qt::CaseInsensitive))
                    at.prepend(i);
                for (int i : at) {
                    const Look l = w.lookAt(i + 1);
                    w.remove(i, i + text.size());
                    if (!with.isEmpty())
                        w.insert(i, with, &l);
                }
                if (!at.isEmpty())
                    w.tidy();
                here += at.size();
            };
            if (e.kind == Element::Shape)
                in(e.words);
            else if (e.kind == Element::Grid && e.table)
                for (Cell &c : e.table->cells)
                    in(c.words);
        });
        if (here) {
            k->stamp = newStamp();
            p = k;
            n += here;
        }
    }
    if (n) {
        mark({});
        m_state = s;
        changedAll();
    }
    return n;
}
