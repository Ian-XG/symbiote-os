#include "Tiles.h"

#include <QSet>
#include <QtEndian>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <functional>
#include <zlib.h>

namespace Tiles {

// ── the file ───────────────────────────────────────────────────
bool Header::read(const QByteArray &d)
{
    if (d.size() < 127 || !d.startsWith("PMTiles") || d[7] != 3) return false;
    const auto q = [&](int at) { return qFromLittleEndian<quint64>(d.constData() + at); };
    const auto deg = [&](int at) { return qFromLittleEndian<qint32>(d.constData() + at) / 1e7; };
    root = q(8); rootLength = q(16); meta = q(24); metaLength = q(32); leaves = q(40); leavesLength = q(48);
    data = q(56); dataLength = q(64); addressed = q(72); entries = q(80); contents = q(88);
    inner = d[97]; outer = d[98]; type = d[99]; from = d[100]; to = d[101];
    west = deg(102); south = deg(106); east = deg(110); north = deg(114);
    return type == 1 && inner >= 1 && inner <= 2 && outer >= 1 && outer <= 2 && from >= 0 && from <= to && to <= 22 && rootLength > 0 && rootLength < (1 << 24)
        && west >= -180.1 && west <= east && east <= 180.1 && south >= -90 && south <= north && north <= 90;
}

QByteArray Header::write() const
{
    QByteArray d(127, '\0');
    const auto q = [&](int at, quint64 v) { qToLittleEndian(v, d.data() + at); };
    const auto deg = [&](int at, double v) { qToLittleEndian(qint32(std::lround(v * 1e7)), d.data() + at); };
    d.replace(0, 7, "PMTiles");
    d[7] = 3;
    q(8, root); q(16, rootLength); q(24, meta); q(32, metaLength); q(40, leaves); q(48, leavesLength);
    q(56, data); q(64, dataLength); q(72, addressed); q(80, entries); q(88, contents);
    d[96] = 1; d[97] = char(inner); d[98] = char(outer); d[99] = char(type); d[100] = char(from); d[101] = char(to);
    deg(102, west); deg(106, south); deg(110, east); deg(114, north);
    d[118] = char(std::min(to, from + 8));
    deg(119, (west + east) / 2); deg(123, (south + north) / 2);
    return d;
}

static quint64 before(int z) { return ((quint64(1) << (2 * z)) - 1) / 3; }

quint64 idOf(int z, quint32 x, quint32 y)
{
    quint64 d = 0;
    for (quint32 s = z ? quint32(1) << (z - 1) : 0; s; s >>= 1) {
        const quint32 rx = x & s ? 1 : 0, ry = y & s ? 1 : 0;
        d += quint64(s) * s * ((3 * rx) ^ ry);
        x &= s - 1;
        y &= s - 1;
        if (!ry) {
            if (rx) { x = s - 1 - x; y = s - 1 - y; }
            std::swap(x, y);
        }
    }
    return before(z) + d;
}

void ofId(quint64 id, int &z, quint32 &x, quint32 &y)
{
    for (z = 0; z < 31 && id >= before(z + 1); ++z) { }
    quint64 t = id - before(z);
    x = y = 0;
    for (quint32 s = 1; s < (quint32(1) << z); s <<= 1) {
        const quint32 rx = 1 & quint32(t / 2), ry = 1 & (quint32(t) ^ rx);
        if (!ry) {
            if (rx) { x = s - 1 - x; y = s - 1 - y; }
            std::swap(x, y);
        }
        x += s * rx;
        y += s * ry;
        t /= 4;
    }
}

QByteArray open(const QByteArray &d, int how, qsizetype most)
{
    if (how == 1) return d.size() <= most ? d : QByteArray();
    z_stream s{};
    if (how != 2 || d.isEmpty() || inflateInit2(&s, 15 + 32) != Z_OK) return {};
    QByteArray out(std::min(most, std::max<qsizetype>(4096, d.size() * 4)), Qt::Uninitialized);
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(d.constData()));
    s.avail_in = uInt(d.size());
    int r = Z_OK;
    while (r == Z_OK) {
        if (qsizetype(s.total_out) == out.size()) {
            if (out.size() >= most) break;
            out.resize(std::min(most, out.size() * 2));
        }
        s.next_out = reinterpret_cast<Bytef *>(out.data() + s.total_out);
        s.avail_out = uInt(out.size() - qsizetype(s.total_out));
        r = inflate(&s, Z_NO_FLUSH);
    }
    out.resize(qsizetype(s.total_out));
    inflateEnd(&s);
    return r == Z_STREAM_END ? out : QByteArray();
}

QByteArray close(const QByteArray &d)
{
    z_stream s{};
    if (deflateInit2(&s, 9, Z_DEFLATED, 15 + 16, 9, Z_DEFAULT_STRATEGY) != Z_OK) return {};
    QByteArray out(qsizetype(deflateBound(&s, uLong(d.size()))), Qt::Uninitialized);
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(d.constData()));
    s.avail_in = uInt(d.size());
    s.next_out = reinterpret_cast<Bytef *>(out.data());
    s.avail_out = uInt(out.size());
    const int r = deflate(&s, Z_FINISH);
    out.resize(qsizetype(s.total_out));
    deflateEnd(&s);
    return r == Z_STREAM_END ? out : QByteArray();
}

/** Numbers as long as they need. Past the end it stays at the end and says so. */
struct Reader {
    const uchar *p, *end;
    bool bad = false;
    explicit Reader(const QByteArray &d) : p(reinterpret_cast<const uchar *>(d.constData())), end(p + d.size()) { }
    Reader(const uchar *a, const uchar *b) : p(a), end(b) { }
    bool more() const { return p < end && !bad; }
    quint64 number()
    {
        quint64 r = 0;
        for (int s = 0; s < 64; s += 7) {
            if (p >= end) break;
            const uchar c = *p++;
            r |= quint64(c & 127) << s;
            if (c < 128) return r;
        }
        bad = true;
        p = end;
        return 0;
    }
    Reader part()
    {
        const quint64 n = number();
        if (bad || n > quint64(end - p)) { bad = true; p = end; return {end, end}; }
        const Reader r(p, p + n);
        p += n;
        return r;
    }
    void pass(int kind)
    {
        if (kind == 0) number();
        else if (kind == 2) part();
        else if (const int n = kind == 1 ? 8 : kind == 5 ? 4 : 0; n && end - p >= n) p += n;
        else { bad = true; p = end; }
    }
    QByteArray text() const { return {reinterpret_cast<const char *>(p), end - p}; }
};
static qint64 both(quint64 v) { return qint64(v >> 1) ^ -qint64(v & 1); }
static void add(QByteArray &o, quint64 v) { for (; v > 127; v >>= 7) o += char(v | 128); o += char(v); }

bool directory(const QByteArray &d, int how, QList<Entry> &out)
{
    out.clear();
    const QByteArray plain = open(d, how);
    Reader r(plain);
    const quint64 n = r.number();
    if (r.bad || !n || n > quint64(plain.size())) return false;
    out.resize(qsizetype(n));
    quint64 id = 0;
    for (Entry &e : out) { id += r.number(); e.id = id; }
    for (Entry &e : out) e.run = quint32(r.number());
    for (Entry &e : out) e.length = quint32(r.number());
    for (qsizetype i = 0; i < out.size(); ++i) { const quint64 v = r.number(); out[i].offset = v ? v - 1 : i ? out[i - 1].offset + out[i - 1].length : 0; }
    for (qsizetype i = 1; i < out.size() && !r.bad; ++i) if (out[i].id <= out[i - 1].id) r.bad = true;
    if (r.bad) out.clear();
    return !r.bad;
}

QByteArray directory(const QList<Entry> &e)
{
    QByteArray o;
    o.reserve(e.size() * 6);
    add(o, quint64(e.size()));
    quint64 id = 0;
    for (const Entry &x : e) { add(o, x.id - id); id = x.id; }
    for (const Entry &x : e) add(o, x.run);
    for (const Entry &x : e) add(o, x.length);
    for (qsizetype i = 0; i < e.size(); ++i) add(o, i && e[i].offset == e[i - 1].offset + e[i - 1].length ? 0 : e[i].offset + 1);
    return close(o);
}

const Entry *find(const QList<Entry> &e, quint64 id)
{
    auto it = std::upper_bound(e.cbegin(), e.cend(), id, [](quint64 v, const Entry &x) { return v < x.id; });
    if (it == e.cbegin()) return nullptr;
    --it;
    return !it->run || id - it->id < it->run ? &*it : nullptr;
}

void directories(const QList<Entry> &all, QByteArray &root, QByteArray &leaves)
{
    leaves.clear();
    root = directory(all);
    // All of the root has to be in the first 16 KB, with the header.
    for (qsizetype size = 4096; root.size() > 16384 - 127; size *= 2) {
        leaves.clear();
        QList<Entry> up;
        for (qsizetype i = 0; i < all.size(); i += size) {
            const QByteArray l = directory(all.mid(i, size));
            up << Entry{all[i].id, 0, quint32(l.size()), quint64(leaves.size())};
            leaves += l;
        }
        root = directory(up);
    }
}

QList<Span> joined(QList<Span> l)
{
    std::sort(l.begin(), l.end());
    QList<Span> out;
    for (const Span &s : std::as_const(l))
        if (!out.isEmpty() && s.first <= out.last().second) out.last().second = std::max(out.last().second, s.second);
        else out << s;
    return out;
}

QList<Span> inside(const QRectF &area, int z)
{
    const double n = double(quint64(1) << z);
    const auto at = [n](double v) { return qint64(std::clamp(std::floor(v * n), 0.0, n - 1)); };
    const QPointF a = toWorld(area.left(), std::max(area.top(), area.bottom())), b = toWorld(area.right(), std::min(area.top(), area.bottom()));
    const qint64 x0 = at(a.x()), x1 = at(b.x()), y0 = at(a.y()), y1 = at(b.y());
    QList<Span> out;
    // A square of any size is one piece of the curve.
    const std::function<void(int, quint32, quint32)> go = [&](int l, quint32 x, quint32 y) {
        const int up = z - l;
        const qint64 l0 = qint64(x) << up, l1 = ((qint64(x) + 1) << up) - 1, t0 = qint64(y) << up, t1 = ((qint64(y) + 1) << up) - 1;
        if (l0 > x1 || l1 < x0 || t0 > y1 || t1 < y0) return;
        if (l0 >= x0 && l1 <= x1 && t0 >= y0 && t1 <= y1) {
            const quint64 from = before(z) + ((idOf(l, x, y) - before(l)) << (2 * up));
            out << Span{from, from + (quint64(1) << (2 * up))};
            return;
        }
        for (int i = 0; i < 4; ++i) go(l + 1, 2 * x + quint32(i & 1), 2 * y + quint32(i >> 1));
    };
    go(0, 0, 0);
    return joined(out);
}

// ── on the ground ──────────────────────────────────────────────
QPointF toWorld(double lon, double lat)
{
    lat = std::clamp(lat, -85.0511287, 85.0511287);
    return {(lon + 180) / 360, (1 - std::asinh(std::tan(qDegreesToRadians(lat))) / M_PI) / 2};
}
QPointF fromWorld(const QPointF &p) { return {p.x() * 360 - 180, qRadiansToDegrees(std::atan(std::sinh(M_PI * (1 - 2 * p.y()))))}; }

double metres(double lon1, double lat1, double lon2, double lat2)
{
    const double a = qDegreesToRadians(lat1), b = qDegreesToRadians(lat2), s = std::sin((b - a) / 2), t = std::sin(qDegreesToRadians(lon2 - lon1) / 2);
    return 2 * 6371008.8 * std::asin(std::min(1.0, std::sqrt(s * s + std::cos(a) * std::cos(b) * t * t)));
}
double bearing(double lon1, double lat1, double lon2, double lat2)
{
    const double a = qDegreesToRadians(lat1), b = qDegreesToRadians(lat2), d = qDegreesToRadians(lon2 - lon1);
    return std::fmod(qRadiansToDegrees(std::atan2(std::sin(d) * std::cos(b), std::cos(a) * std::sin(b) - std::sin(a) * std::cos(b) * std::cos(d))) + 360, 360);
}

// ── what is in a tile ──────────────────────────────────────────
static Layer layerOf(const QByteArray &n)
{
    static const QHash<QByteArray, Layer> l = {{"earth", Earth}, {"landcover", Cover}, {"landuse", Use}, {"water", Water}, {"buildings", Buildings},
                                               {"roads", Roads}, {"boundaries", Bounds}, {"places", Places}, {"pois", Pois}};
    return l.value(n, Other);
}

struct Value { QByteArray text; double number = 0; bool isText = false; };
static Value value(Reader r)
{
    Value v;
    while (r.more()) {
        const quint64 k = r.number();
        if (k == 10) { v.text = r.part().text(); v.isText = true; }
        else if (k == 21 && r.end - r.p >= 4) { v.number = double(qFromLittleEndian<float>(r.p)); r.p += 4; }
        else if (k == 25 && r.end - r.p >= 8) { v.number = qFromLittleEndian<double>(r.p); r.p += 8; }
        else if (k == 32 || k == 40 || k == 56) v.number = double(r.number());
        else if (k == 48) v.number = double(both(r.number()));
        else r.pass(int(k & 7));
    }
    return v;
}

static bool shape(Reader r, double extent, Feature &f)
{
    qint64 x = 0, y = 0;
    const auto put = [&] { f.points << QPointF(std::clamp(double(x) / extent, -4.0, 5.0), std::clamp(double(y) / extent, -4.0, 5.0)); };
    while (r.more()) {
        const quint64 c = r.number(), n = c >> 3;
        if ((c & 7) == 7) { if (!f.starts.isEmpty() && f.starts.last() < f.points.size()) f.points << f.points[f.starts.last()]; continue; }
        if (((c & 7) != 1 && (c & 7) != 2) || n > quint64(r.end - r.p) || ((c & 7) == 2 && f.starts.isEmpty())) return false;
        for (quint64 i = 0; i < n; ++i) {
            x += std::clamp<qint64>(both(r.number()), -(1 << 24), 1 << 24);
            y += std::clamp<qint64>(both(r.number()), -(1 << 24), 1 << 24);
            if (r.bad) return false;
            if ((c & 7) == 1) f.starts << int(f.points.size());
            put();
        }
    }
    return !r.bad && !f.points.isEmpty();
}

bool wanted(const QByteArray &k)
{
    static const QSet<QByteArray> l = {"hospital", "clinic", "doctors", "pharmacy", "drinking_water", "water_point", "fuel", "police", "fire_station", "shelter", "assembly_point", "toilets", "spring", "defibrillator", "ambulance_station", "phone", "emergency_phone"};
    return l.contains(k);
}

bool decode(const QByteArray &d, Tile &out, bool words)
{
    enum Key : quint8 { None, Kind, Detail, Name, English, Ref, From, Rank, People, Tunnel, Bridge };
    static const QHash<QByteArray, Key> known = {{"kind", Kind}, {"kind_detail", Detail}, {"name", Name}, {"name:en", English}, {"shield_text", Ref}, {"min_zoom", From}, {"sort_rank", Rank},
                                                 {"population_rank", People}, {"is_tunnel", Tunnel}, {"is_bridge", Bridge}};
    Reader r(d);
    while (r.more()) {
        const quint64 k = r.number();
        if (k != 26) { r.pass(int(k & 7)); continue; }
        Reader layer = r.part();
        QByteArray name;
        QList<Key> keys;
        QList<Value> values;
        QList<Reader> features;
        double extent = 4096;
        while (layer.more()) {
            const quint64 f = layer.number();
            if (f == 10) name = layer.part().text();
            else if (f == 18) features << layer.part();
            else if (f == 26) keys << known.value(layer.part().text(), None);
            else if (f == 34) values << value(layer.part());
            else if (f == 40) extent = std::max(1.0, double(layer.number()));
            else layer.pass(int(f & 7));
        }
        const Layer which = layerOf(name);
        if (layer.bad) return false;
        if (which == Other || (words && which != Places && which != Pois && which != Roads && which != Water)) continue;
        for (const Reader &one : std::as_const(features)) {
            Reader f = one;
            Feature x;
            x.layer = which;
            Reader where(f.end, f.end);
            while (f.more()) {
                const quint64 t = f.number();
                if (t == 18) {
                    Reader tags = f.part();
                    while (tags.more()) {
                        const quint64 a = tags.number(), b = tags.number();
                        if (tags.bad || a >= quint64(keys.size()) || b >= quint64(values.size())) return false;
                        const Value &v = values[qsizetype(b)];
                        switch (keys[qsizetype(a)]) {
                        case Kind: x.kind = v.text; break;
                        case Detail: x.detail = v.text; break;
                        case Name: x.name = QString::fromUtf8(v.text).left(120).remove(QChar::ReplacementCharacter); break;
                        case English: x.english = QString::fromUtf8(v.text).left(120); break;
                        case Ref: x.ref = QString::fromUtf8(v.text).left(12); break;
                        case From: x.from = qint8(std::clamp(v.number, 0.0, 30.0)); break;
                        case Rank: x.rank = int(std::clamp(v.number, -1e6, 1e6)); break;
                        case People: x.width = int(std::clamp(v.number, 0.0, 100.0)); break;
                        case Tunnel: x.tunnel = true; break;
                        case Bridge: x.bridge = true; break;
                        case None: break;
                        }
                    }
                } else if (t == 24) x.type = quint8(std::min<quint64>(f.number(), 4));
                else if (t == 34) where = f.part();
                else f.pass(int(t & 7));
            }
            if (f.bad) return false;
            if (which == Buildings && x.type != 3) continue;    // the numbers of the houses
            if (words && x.name.isEmpty() && !(which == Pois && wanted(x.kind))) continue;
            if (x.type < 1 || x.type > 3 || !shape(where, extent, x)) continue;
            double l = 9, t = 9, e = -9, b = -9;
            for (const QPointF &p : std::as_const(x.points)) { l = std::min(l, p.x()); e = std::max(e, p.x()); t = std::min(t, p.y()); b = std::max(b, p.y()); }
            x.box = QRectF(QPointF(l, t), QPointF(e, b));
            out.all << std::move(x);
        }
    }
    return !r.bad;
}

// ── a file ─────────────────────────────────────────────────────
File::File(const QString &path) : m_file(path)
{
    if (!m_file.open(QIODevice::ReadOnly)) return;
    m_good = m_h.read(m_file.read(127)) && directory(bytes(m_h.root, m_h.rootLength), m_h.inner, m_root);
}

QByteArray File::bytes(quint64 from, quint64 length)
{
    if (length > (48u << 20) || from > quint64(m_file.size()) || length > quint64(m_file.size()) - from) return {};
    QByteArray d(qsizetype(length), Qt::Uninitialized);
    return m_file.seek(qint64(from)) && m_file.read(d.data(), d.size()) == d.size() ? d : QByteArray();
}

std::shared_ptr<QList<Entry>> File::leaf(const Entry &e)
{
    if (auto *had = m_leaves.object(e.offset)) return *had;
    auto l = std::make_shared<QList<Entry>>();
    directory(bytes(m_h.leaves + e.offset, e.length), m_h.inner, *l);
    m_leaves.insert(e.offset, new std::shared_ptr<QList<Entry>>(l));
    return l;
}

QByteArray File::raw(quint64 id, bool *has)
{
    const QMutexLocker g(&m_lock);
    if (has) *has = false;
    const QList<Entry> *l = &m_root;
    std::shared_ptr<QList<Entry>> hold;
    for (int deep = 0; deep < 4; ++deep) {
        const Entry *e = find(*l, id);
        if (!e) return {};
        if (e->run) { if (has) *has = true; return bytes(m_h.data + e->offset, e->length); }
        hold = leaf(Entry(*e));
        l = hold.get();
    }
    return {};
}

QByteArray File::at(const Entry &e) { const QMutexLocker g(&m_lock); return bytes(m_h.data + e.offset, e.length); }
QByteArray File::meta() { const QMutexLocker g(&m_lock); return open(bytes(m_h.meta, m_h.metaLength), m_h.inner); }

bool File::walk(const std::function<bool(const Entry &)> &each)
{
    const std::function<bool(const QList<Entry> &, int)> go = [&](const QList<Entry> &l, int deep) {
        for (const Entry &e : l) {
            if (e.run) { if (!each(e)) return false; continue; }
            if (deep > 2) return false;
            QList<Entry> down;
            { const QMutexLocker g(&m_lock); if (!directory(bytes(m_h.leaves + e.offset, e.length), m_h.inner, down)) return false; }
            if (!go(down, deep + 1)) return false;
        }
        return true;
    };
    return m_good && go(m_root, 0);
}

// ── all of them ────────────────────────────────────────────────
Atlas::Atlas(const QStringList &files, const QString &live) : m_live(live)
{
    for (const QString &f : files) if (auto m = std::make_shared<File>(f); m->good()) m_files << m;
    // The one with more in it first.
    std::stable_sort(m_files.begin(), m_files.end(), [](const auto &a, const auto &b) { return a->header().to > b->header().to; });
}

std::shared_ptr<const Tile> Atlas::get(int &z, quint32 &x, quint32 &y, bool *exact)
{
    const int asked = z;
    for (; z >= 0; --z, x >>= 1, y >>= 1) {
        const quint64 id = idOf(z, x, y);
        {
            const QMutexLocker g(&m_lock);
            if (auto *had = m_cache.object(id)) { if (exact) *exact = z == asked; return *had; }
        }
        bool has = false;
        QByteArray d;
        int how = 2;
        for (const auto &f : std::as_const(m_files)) {
            if (z > f->header().to || z < f->header().from) continue;
            d = f->raw(id, &has);
            how = f->header().outer;
            if (has) break;
        }
        if (!has && !m_live.isEmpty())
            if (QFile f(m_live + liveName(z, x, y)); f.open(QIODevice::ReadOnly)) { d = f.readAll(); how = 2; has = true; }
        if (!has) continue;
        auto t = std::make_shared<Tile>();
        if (!d.isEmpty()) decode(open(d, how), *t);
        const QMutexLocker g(&m_lock);
        m_cache.insert(id, new std::shared_ptr<const Tile>(t));
        if (exact) *exact = z == asked;
        return t;
    }
    if (exact) *exact = false;
    return {};
}

}
