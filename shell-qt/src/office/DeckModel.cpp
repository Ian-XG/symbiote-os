#include "DeckModel.h"

#include <QBuffer>
#include <QCache>
#include <QCryptographicHash>
#include <QImageReader>
#include <QUrl>

#include <atomic>

namespace deck {

quint64 newStamp()
{
    static std::atomic<quint64> n{1};
    return n++;
}

// ── colours and pictures ───────────────────────────────────────────────────

Ink Ink::of(const QColor &c)
{
    Ink i;
    i.kind = c.isValid() ? Rgb : None;
    i.rgb = c.rgb() | 0xff000000;
    if (c.alphaF() < 0.999)
        i.mods.append({Alpha, float(c.alphaF())});
    return i;
}

Ink Ink::of(Slot s, float mod, float off)
{
    Ink i;
    i.kind = Theme;
    i.slot = s;
    if (mod != 1)
        i.mods.append({LumMod, mod});
    if (off != 0)
        i.mods.append({LumOff, off});
    return i;
}

float Ink::alpha() const
{
    float a = 1;
    for (const auto &m : mods)
        a = m.first == Alpha ? m.second : m.first == AlphaMod ? a * m.second : a;
    return qBound(0.f, a, 1.f);
}

Ink Ink::withAlpha(float a) const
{
    Ink i = *this;
    i.mods.erase(std::remove_if(i.mods.begin(), i.mods.end(), [](const auto &m) { return m.first == Alpha || m.first == AlphaMod; }), i.mods.end());
    if (a < 0.999f)
        i.mods.append({Alpha, qMax(0.f, a)});
    return i;
}

std::shared_ptr<const Media> Media::of(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > 200 * 1024 * 1024)
        return nullptr;
    auto m = std::make_shared<Media>();
    QBuffer b;
    b.setData(bytes);
    b.open(QIODevice::ReadOnly);
    QImageReader r(&b);
    r.setAutoTransform(true);
    QSize s = r.size();
    QString f = QString::fromLatin1(r.format());
    if (f == QLatin1String("jpeg"))
        f = QStringLiteral("jpg");
    // Not every kind says its size before it is read.
    if (!s.isValid()) {
        const QImage i = r.read();
        if (i.isNull())
            return nullptr;
        s = i.size();
    }
    if (s.isEmpty() || qint64(s.width()) * s.height() > 400000000)
        return nullptr;
    if (r.transformation() & QImageIOHandler::TransformationRotate90)
        s.transpose();
    m->bytes = bytes;
    m->hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha1);
    m->ext = f.isEmpty() ? QStringLiteral("png") : f;
    m->size = s;
    return m;
}

std::shared_ptr<const Media> Media::sealed(const QByteArray &bytes, const QString &ext)
{
    auto m = std::make_shared<Media>();
    m->bytes = bytes;
    m->hash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha1);
    for (const QChar c : ext.toLower().left(5))
        if (c.isLetterOrNumber() && c.unicode() < 128)
            m->ext += c;
    if (m->ext.isEmpty())
        m->ext = QStringLiteral("bin");
    return m;
}

/* Unpacked pictures, the ones last used, for all decks together: two hundred
 * slides with a photograph on each would otherwise fill the memory. Never taken
 * down: the themes are kept until the very end, and their pictures still come
 * here to have themselves forgotten. */
static QMutex &shelfLock = *new QMutex;
static QCache<QPair<const Media *, int>, QImage> &shelf()
{
    static auto &c = *new QCache<QPair<const Media *, int>, QImage>(320 * 1024);     // in kB
    return c;
}

Media::~Media()
{
    QMutexLocker hold(&shelfLock);
    for (int i = 0; i < 16; ++i)
        shelf().remove({this, i});
}

QImage Media::at(const QSize &need) const
{
    /* Halved until it is just larger than what is asked for, and kept that way:
       a photograph is unpacked once and not for every picture of the slide. */
    if (size.isEmpty())
        return {};
    const bool drawn = ext == QLatin1String("svg") || ext == QLatin1String("svgz");
    QSize want = size;
    int step = 0;
    if (drawn) {
        while (step < 12 && (want.width() < need.width() || want.height() < need.height()) && want.width() < 3000 && want.height() < 3000) {
            want *= 2;
            ++step;
        }
    } else {
        while (step < 15 && want.width() / 2 >= need.width() && want.height() / 2 >= need.height() && want.width() > 2 && want.height() > 2) {
            want = QSize((want.width() + 1) / 2, (want.height() + 1) / 2);
            ++step;
        }
    }
    QMutexLocker hold(&lock);
    {
        QMutexLocker look(&shelfLock);
        if (const QImage *i = shelf().object({this, step}))
            return *i;
        // From the one above it, if that is here: quicker than from the file.
        if (!drawn && step > 0)
            if (const QImage *up = shelf().object({this, step - 1})) {
                const QImage big = *up;
                look.unlock();
                QImage i = big.scaled(want, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(big.format());
                look.relock();
                shelf().insert({this, step}, new QImage(i), qMax(1, int(i.sizeInBytes() / 1024)));
                return i;
            }
    }
    QBuffer b;
    b.setData(bytes);
    b.open(QIODevice::ReadOnly);
    QImageReader r(&b);
    r.setAutoTransform(true);
    const bool turned = r.transformation() & QImageIOHandler::TransformationRotate90;
    if (drawn || (want != size && ext == QLatin1String("jpg")))
        r.setScaledSize(turned ? want.transposed() : want);
    QImage i = r.read();
    if (i.isNull())
        return {};
    if (i.width() > want.width() + 1)
        i = i.scaled(want, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    i = i.convertToFormat(i.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    QMutexLocker look(&shelfLock);
    shelf().insert({this, step}, new QImage(i), qMax(1, int(i.sizeInBytes() / 1024)));
    return i;
}

// ── text ───────────────────────────────────────────────────────────────────

void Look::over(const Look &o)
{
    if (o.set & Font) font = o.font;
    if (o.set & Size) size = o.size;
    if (o.set & Bold) bold = o.bold;
    if (o.set & Italic) italic = o.italic;
    if (o.set & Under) under = o.under;
    if (o.set & Strike) strike = o.strike;
    if (o.set & Colour) ink = o.ink;
    if (o.set & Spacing) spacing = o.spacing;
    if (o.set & Base) base = o.base;
    if (o.set & Mark) mark = o.mark;
    if (o.set & Caps) caps = o.caps;
    if (!o.link.isEmpty()) link = o.link;
    set |= o.set;
}

bool Look::operator==(const Look &o) const
{
    return set == o.set && link == o.link && (!(set & Font) || font == o.font) && (!(set & Size) || size == o.size)
        && (!(set & Bold) || bold == o.bold) && (!(set & Italic) || italic == o.italic) && (!(set & Under) || under == o.under)
        && (!(set & Strike) || strike == o.strike) && (!(set & Colour) || ink == o.ink) && (!(set & Spacing) || spacing == o.spacing)
        && (!(set & Base) || base == o.base) && (!(set & Mark) || mark == o.mark) && (!(set & Caps) || caps == o.caps);
}

void Stance::over(const Stance &o)
{
    if (o.set & Align) align = o.align;
    if (o.set & Left) left = o.left;
    if (o.set & Indent) indent = o.indent;
    if (o.set & Bullet) { marks = o.marks; sign = o.sign; numbering = o.numbering; from = o.from; }
    if (o.set & Spacing) spacing = o.spacing;
    if (o.set & Before) before = o.before;
    if (o.set & After) after = o.after;
    if (o.set & Rtl) rtl = o.rtl;
    if (o.set & BulletInk) signInk = o.signInk;
    if (o.set & BulletSize) signSize = o.signSize;
    if (o.set & BulletFont) signFont = o.signFont;
    if (o.set & Tabs) tabs = o.tabs;
    set |= o.set;
}

bool Stance::operator==(const Stance &o) const
{
    return set == o.set && align == o.align && rtl == o.rtl && left == o.left && indent == o.indent && marks == o.marks
        && sign == o.sign && numbering == o.numbering && signFont == o.signFont && from == o.from && signInk == o.signInk
        && signSize == o.signSize && spacing == o.spacing && before == o.before && after == o.after && tabs == o.tabs;
}

QString Words::plain() const
{
    QString t;
    for (int i = 0; i < paras.size(); ++i)
        t += (i ? QStringLiteral("\n") : QString()) + paras[i].text();
    return t;
}

void Words::find(int at, int *para, int *offset) const
{
    at = qMax(0, at);
    for (int i = 0; i < paras.size(); ++i) {
        const int n = paras[i].size();
        if (at <= n || i == paras.size() - 1) {
            *para = i;
            *offset = qMin(at, n);
            return;
        }
        at -= n + 1;
    }
    *para = *offset = 0;
}

/** Split a paragraph's runs so that one begins at `at`; which one. */
static int cut(Para &p, int at)
{
    for (int i = 0; i < p.runs.size(); ++i) {
        const int n = p.runs[i].text.size();
        if (at <= 0)
            return i;
        if (at < n) {
            Run rest = p.runs[i];
            rest.text = rest.text.mid(at);
            p.runs[i].text.truncate(at);
            p.runs.insert(i + 1, rest);
            return i + 1;
        }
        at -= n;
    }
    return p.runs.size();
}

Look Words::lookAt(int at) const
{
    int p, o;
    if (paras.isEmpty())
        return {};
    find(at, &p, &o);
    const Para &q = paras[p];
    if (q.runs.isEmpty())
        return q.end;
    int n = 0;
    for (const Run &r : q.runs) {
        n += r.text.size();
        if (o <= n && !r.text.isEmpty() && (o > n - r.text.size() || o == 0))
            return r.look;
    }
    return q.runs.last().look;
}

void Words::insert(int at, const QString &text, const Look *look)
{
    if (paras.isEmpty())
        paras.append(Para());
    Look l = look ? *look : lookAt(at);
    if (!look && !l.link.isEmpty()) {           // typing on after a link is not the link any more
        int p, o;
        find(at, &p, &o);
        int n = 0;
        bool inside = false;
        for (const Run &r : paras[p].runs) {
            inside |= o > n && o < n + r.text.size();
            n += r.text.size();
        }
        if (!inside)
            l.link.clear();
    }
    QString t = text;
    t.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(u'\r', u'\n').replace(QChar(0x2029), u'\n');
    // Letters no XML file can hold.
    t.erase(std::remove_if(t.begin(), t.end(), [](QChar c) { return c.unicode() < 0x20 && c != u'\n' && c != u'\t'; }), t.end());
    const QStringList lines = t.split(u'\n');
    int p, o;
    find(at, &p, &o);
    for (int i = 0; i < lines.size(); ++i) {
        if (i) {                                // the rest of this one goes down
            const int c = cut(paras[p], o);
            Para next = paras[p];
            next.runs = next.runs.mid(c);
            paras[p].runs.resize(c);
            next.end = l;
            next.end.link.clear();
            paras.insert(++p, next);
            o = 0;
        }
        if (!lines[i].isEmpty()) {
            const int c = cut(paras[p], o);
            Run r;
            r.text = lines[i];
            r.look = l;
            paras[p].runs.insert(c, r);
            o += r.text.size();
        } else if (look && paras[p].runs.isEmpty()) {
            paras[p].end = l;
        }
    }
    tidy();
}

void Words::insert(int at, const Words &w)
{
    if (w.paras.isEmpty())
        return;
    if (paras.isEmpty())
        paras.append(Para());
    int p, o;
    find(at, &p, &o);
    const int c = cut(paras[p], o);
    Para rest = paras[p];
    rest.runs = rest.runs.mid(c);
    paras[p].runs.resize(c);
    if (paras[p].runs.isEmpty()) {
        paras[p].stance = w.paras[0].stance;
        paras[p].level = w.paras[0].level;
    }
    paras[p].runs += w.paras[0].runs;
    for (int i = 1; i < w.paras.size(); ++i)
        paras.insert(p + i, w.paras[i]);
    paras[p + w.paras.size() - 1].runs += rest.runs;
    tidy();
}

void Words::remove(int from, int to)
{
    if (from > to)
        std::swap(from, to);
    if (from == to || paras.isEmpty())
        return;
    int p1, o1, p2, o2;
    find(from, &p1, &o1);
    find(to, &p2, &o2);
    const Look was = paras[p1].runs.isEmpty() ? paras[p1].end : lookAt(from + (o1 == 0 && paras[p1].size() ? 1 : 0));
    const int c2 = cut(paras[p2], o2);
    const QVector<Run> rest = paras[p2].runs.mid(c2);
    const int c1 = cut(paras[p1], o1);
    paras[p1].runs = paras[p1].runs.mid(0, c1) + rest;
    paras.remove(p1 + 1, p2 - p1);
    if (paras[p1].size() == 0) {
        paras[p1].end = was;
        paras[p1].end.link.clear();
    }
    tidy();
}

Words Words::mid(int from, int to) const
{
    Words w = *this;
    w.remove(to, w.size());
    w.remove(0, from);
    return w;
}

void Words::restyle(int from, int to, const std::function<void(Look &)> &f)
{
    if (paras.isEmpty())
        paras.append(Para());
    if (from > to)
        std::swap(from, to);
    int at = 0;
    for (Para &p : paras) {
        const int n = p.size(), a = qMax(from, at) - at, b = qMin(to, at + n) - at;
        if (a < b) {
            const int first = cut(p, a), last = cut(p, b);
            for (int i = first; i < last; ++i)
                f(p.runs[i].look);
        }
        if (from <= at + n && to >= at + n)
            f(p.end);
        at += n + 1;
    }
    tidy();
}

void Words::tidy()
{
    for (Para &p : paras) {
        if (p.runs.isEmpty())
            continue;
        // In one pass: there may be a great many of them.
        int n = 0;
        const Look look = p.runs.last().look;
        for (int i = 0; i < p.runs.size(); ++i) {
            if (p.runs[i].text.isEmpty())
                continue;
            if (n && p.runs[i].field.isEmpty() && p.runs[n - 1].field.isEmpty() && p.runs[i].look == p.runs[n - 1].look) {
                p.runs[n - 1].text += p.runs[i].text;
                continue;
            }
            if (n != i)
                p.runs[n] = p.runs[i];
            ++n;
        }
        if (!n)
            p.end = look;
        p.runs.resize(n);
    }
}

Cell::Cell()
{
    words.paras.append(Para());
    for (Line &l : side)
        l.fill.kind = Fill::None;
}

// ── things ─────────────────────────────────────────────────────────────────

double Element::knob(const char *name, double otherwise) const
{
    for (const auto &a : adj)
        if (a.first == QLatin1String(name))
            return a.second;
    // "adj" and "adj1" are the same knob under two names.
    if (!qstrcmp(name, "adj1"))
        return knob("adj", otherwise);
    return otherwise;
}

void Element::setKnob(const char *name, double v)
{
    for (auto &a : adj)
        if (a.first == QLatin1String(name)) {
            a.second = v;
            return;
        }
    adj.append({QString::fromLatin1(name), v});
}

QTransform Element::turn() const
{
    QTransform t;
    if (angle == 0)
        return t;
    const QPointF c = box.center();
    t.translate(c.x(), c.y());
    t.rotate(angle);
    t.translate(-c.x(), -c.y());
    return t;
}

const Element *findElement(const QVector<Element> &all, int id)
{
    for (const Element &e : all) {
        if (e.id == id)
            return &e;
        if (e.kind == Element::Group)
            if (const Element *f = findElement(e.parts, id))
                return f;
    }
    return nullptr;
}

Element *findElement(QVector<Element> &all, int id)
{
    if (!findElement(const_cast<const QVector<Element> &>(all), id))
        return nullptr;                         // without taking a copy of it all
    for (Element &e : all) {
        if (e.id == id)
            return &e;
        if (e.kind == Element::Group)
            if (Element *f = findElement(e.parts, id))
                return f;
    }
    return nullptr;
}

void eachElement(QVector<Element> &all, const std::function<void(Element &)> &f)
{
    for (Element &e : all) {
        f(e);
        if (!e.parts.isEmpty())
            eachElement(e.parts, f);
    }
}

void eachElement(const QVector<Element> &all, const std::function<void(const Element &)> &f)
{
    for (const Element &e : all) {
        f(e);
        eachElement(e.parts, f);
    }
}

int newId(Slide &s)
{
    if (s.nextId < 2)
        s.nextId = 2;
    return s.nextId++;
}

void renumber(Slide &s, Element &e)
{
    e.id = newId(s);
    for (Element &p : e.parts)
        renumber(s, p);
}

QRectF around(const QVector<Element> &all)
{
    QRectF r;
    for (const Element &e : all)
        r = r.isNull() ? e.seen() : r.united(e.seen());
    return r;
}

void refit(Element &e, const QRectF &to, bool scaleText)
{
    const QRectF from = e.box;
    if (from == to)
        return;
    const double sx = from.width() > 0 ? to.width() / from.width() : 1, sy = from.height() > 0 ? to.height() / from.height() : 1;
    e.box = to;
    e.placed = true;
    for (Element &p : e.parts) {
        // Lying on its side, its width is what the group calls height.
        const double q = std::fabs(std::fmod(std::fabs(p.angle), 180) - 90);
        const bool side = q < 45;
        const QPointF c = p.box.center();
        const QPointF at(to.x() + (c.x() - from.x()) * sx, to.y() + (c.y() - from.y()) * sy);
        const double w = p.box.width() * (side ? sy : sx), h = p.box.height() * (side ? sx : sy);
        refit(p, QRectF(at.x() - w / 2, at.y() - h / 2, w, h), scaleText);
    }
    if (e.kind == Element::Grid && e.table) {
        for (float &w : e.table->cols)
            w *= sx;
        if (sy != 1)
            for (float &h : e.table->rows)
                h *= sy;
    }
    if (scaleText && sx > 0) {
        const auto grow = [sx](Look &l) { if (l.set & Look::Size) l.size *= sx; };
        e.words.restyle(0, e.words.size(), grow);
    }
}

bool safeLink(const QString &url)
{
    if (url.startsWith(QLatin1String("slide:")))
        return true;
    const QString s = QUrl(url).scheme().toLower();
    return s == QLatin1String("http") || s == QLatin1String("https") || s == QLatin1String("mailto") || s == QLatin1String("tel");
}

// ── what stands behind a slide ─────────────────────────────────────────────

const Master &State::masterOf(const Slide &s) const
{
    static const Master none;
    return masters.isEmpty() ? none : *masters.at(qBound(0, s.master, int(masters.size()) - 1));
}

const Layout &State::layoutOf(const Slide &s) const
{
    static const Layout none;
    const Master &m = masterOf(s);
    return m.layouts.isEmpty() ? none : m.layouts.at(qBound(0, s.layout, int(m.layouts.size()) - 1));
}

Scene::Scene(const State &s, int index) : state(&s), number(index + 1)
{
    slide = s.slides.at(index).constData();
    master = &s.masterOf(*slide);
    layout = &s.layoutOf(*slide);
}

Scene::Scene(const State &s, int m, int l) : state(&s)
{
    Slide at;
    at.master = m;
    at.layout = l;
    master = &s.masterOf(at);
    layout = &s.layoutOf(at);
}

static double linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
static double curved(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055; }

QColor Scene::colour(const Ink &i, const QColor &given) const
{
    if (i.kind == Ink::None)
        return QColor(0, 0, 0, 0);
    QColor c = i.kind == Ink::Rgb ? QColor::fromRgb(i.rgb) : i.kind == Ink::Given ? given
             : QColor::fromRgb(master ? master->colours[size_t(qBound<int>(0, i.slot, SLOTS - 1))] : 0xff000000);
    double a = c.alphaF();
    for (const auto &m : i.mods) {
        const double v = m.second;
        double h = c.hslHueF(), s = c.hslSaturationF(), l = c.lightnessF();
        bool hsl = false;
        switch (m.first) {
        case Ink::LumMod: l *= v; hsl = true; break;
        case Ink::LumOff: l += v; hsl = true; break;
        case Ink::Lum: l = v; hsl = true; break;
        case Ink::SatMod: s *= v; hsl = true; break;
        case Ink::SatOff: s += v; hsl = true; break;
        case Ink::Sat: s = v; hsl = true; break;
        case Ink::HueMod: h = std::fmod(qMax(0., h) * v, 1.); hsl = true; break;
        case Ink::HueOff: h = std::fmod(qMax(0., h) + v + 1, 1.); hsl = true; break;
        case Ink::Shade:
            c = QColor::fromRgbF(float(curved(linear(c.redF()) * v)), float(curved(linear(c.greenF()) * v)), float(curved(linear(c.blueF()) * v)));
            break;
        case Ink::Tint:
            c = QColor::fromRgbF(float(curved(1 - (1 - linear(c.redF())) * v)), float(curved(1 - (1 - linear(c.greenF())) * v)),
                                 float(curved(1 - (1 - linear(c.blueF())) * v)));
            break;
        case Ink::Alpha: a = v; break;
        case Ink::AlphaMod: a *= v; break;
        case Ink::Gray: { const int g = qGray(c.rgb()); c = QColor(g, g, g); break; }
        case Ink::Inverse: c = QColor(255 - c.red(), 255 - c.green(), 255 - c.blue()); break;
        }
        if (hsl)
            c = QColor::fromHslF(float(h < 0 ? 0 : h), float(qBound(0., h < 0 ? 0. : s, 1.)), float(qBound(0., l, 1.)));
    }
    c.setAlphaF(float(qBound(0., a, 1.)));
    return c;
}

QString Scene::font(const QString &f) const
{
    if (!f.startsWith(u'+'))
        return f;
    return !master ? QStringLiteral("Inter") : f.startsWith(QLatin1String("+mj")) ? master->headFont : master->bodyFont;
}

QString roleKind(const QString &r)
{
    if (r == QLatin1String("ctrTitle") || r == QLatin1String("title"))
        return QStringLiteral("title");
    if (r == QLatin1String("dt") || r == QLatin1String("ftr") || r == QLatin1String("sldNum") || r == QLatin1String("hdr"))
        return r;
    return r.isEmpty() ? QString() : QStringLiteral("body");
}

const Element *Scene::holder(const Element &e) const
{
    if (e.role.isEmpty() || !layout || !slide)
        return nullptr;
    const Element *near = nullptr, *kin = nullptr;
    for (const Element &h : layout->elements) {
        if (h.role.isEmpty() || &h == &e)
            continue;
        if (h.role == e.role && h.index == e.index)
            return &h;
        const bool same = roleKind(h.role) == roleKind(e.role);
        if (!near && same && (h.index == e.index || roleKind(e.role) != QLatin1String("body")))
            near = &h;
        if (!kin && h.role == e.role && e.role != QLatin1String("obj") && e.role != QLatin1String("body"))
            kin = &h;
    }
    return near ? near : kin;
}

const Element *Scene::masterHolder(const Element &e) const
{
    if (e.role.isEmpty() || !master)
        return nullptr;
    const QString k = roleKind(e.role);
    for (const Element &h : master->elements)
        if (h.isHolder() && &h != &e && roleKind(h.role) == k)
            return &h;
    return nullptr;
}

static void stack(Levels &under, const Levels &over)
{
    for (int i = 0; i < qMin(under.size(), over.size()); ++i) {
        under[i].p.over(over[i].p);
        under[i].r.over(over[i].r);
    }
}

Levels Scene::levels(const Element &e) const
{
    Levels l(LEVELS);
    for (Level &v : l)
        v.r.ink = Ink::of(Tx1);
    if (!master)
        return l;
    stack(l, master->other);
    const QString k = roleKind(e.role);
    if (k == QLatin1String("title"))
        stack(l, master->title);
    else if (k == QLatin1String("body"))
        stack(l, master->body);
    if (const Element *m = masterHolder(e))
        stack(l, m->words.levels);
    if (const Element *h = holder(e))
        stack(l, h->words.levels);
    return l;
}

Levels Scene::levels(const Table &t, int row) const
{
    Levels l(LEVELS);
    for (Level &v : l) {
        v.r.ink = Ink::of(Tx1);
        v.r.size = 18;
    }
    if (master)
        stack(l, master->other);
    Q_UNUSED(t) Q_UNUSED(row)
    return l;
}

Words Scene::frame(const Element &e) const
{
    Words w = e.words;
    w.paras.clear();
    const auto take = [&w](const Words &o) {
        const quint32 n = o.set & ~w.set;
        if (n & Words::Inset) { w.l = o.l; w.t = o.t; w.r = o.r; w.b = o.b; }
        if (n & Words::Anchor) w.anchor = o.anchor;
        if (n & Words::Wrap) w.wrap = o.wrap;
        if (n & Words::FitS) w.fit = o.fit;
        if (n & Words::Turn) w.turn = o.turn;
        if (n & Words::Columns) { w.columns = o.columns; w.gutter = o.gutter; }
        w.set |= n;
    };
    if (const Element *h = holder(e))
        take(h->words);
    if (const Element *m = masterHolder(e))
        take(m->words);
    return w;
}

Fill Scene::fill(const Element &e) const
{
    if (e.filled || e.role.isEmpty())
        return e.fill;
    if (const Element *h = holder(e))
        if (h->filled)
            return h->fill;
    if (const Element *m = masterHolder(e))
        if (m->filled)
            return m->fill;
    return {};
}

Line Scene::line(const Element &e) const
{
    if (e.lined || e.role.isEmpty())
        return e.line;
    if (const Element *h = holder(e))
        if (h->lined)
            return h->line;
    if (const Element *m = masterHolder(e))
        if (m->lined)
            return m->line;
    return {};
}

QRectF Scene::place(const Element &e) const
{
    if (e.placed || e.role.isEmpty())
        return e.box;
    if (const Element *h = holder(e))
        if (h->placed)
            return h->box;
    if (const Element *m = masterHolder(e))
        if (m->placed)
            return m->box;
    return e.box;
}

const Fill &Scene::ground() const
{
    if (slide && slide->grounded)
        return slide->ground;
    if (layout && layout->grounded)
        return layout->ground;
    static const Fill none;
    return master ? master->ground : none;
}

void settle(const State &s, Slide &slide)
{
    Scene in(s, slide.master, slide.layout);
    in.slide = &slide;
    for (Element &e : slide.elements)
        if (!e.placed && e.isHolder())
            e.box = in.place(e);
}

} // namespace deck
