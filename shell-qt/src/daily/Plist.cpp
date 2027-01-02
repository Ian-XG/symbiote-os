#include "Plist.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QtEndian>

#include <cstring>

namespace {
struct Plist
{
    explicit Plist(const QByteArray &file) : b(file) {}
    const QByteArray &b;
    int wide = 0, refs = 0;                     // bytes of a place, and of the number of a thing
    quint64 count = 0, table = 0;
    int left = 2000000;                         // things looked at: one may be in many others
    QSet<quint64> open;                         // and none in itself

    quint64 number(quint64 at, int n) const
    {
        quint64 v = 0;
        if (at > quint64(b.size()) || quint64(n) > quint64(b.size()) - at) return ~quint64(0);
        for (int i = 0; i < n; ++i) v = v << 8 | uchar(b[qsizetype(at) + i]);
        return v;
    }
    QVariant thing(quint64 i, int deep)
    {
        if (i >= count || deep > 200 || --left < 0 || open.contains(i)) return {};
        open.insert(i);
        const QVariant v = what(i, deep);
        open.remove(i);
        return v;
    }
    QVariant what(quint64 i, int deep)
    {
        quint64 at = number(table + i * wide, wide);
        if (at >= quint64(b.size())) return {};
        const int head = uchar(b[qsizetype(at++)]), kind = head >> 4;
        quint64 n = head & 15;
        if (kind == 0) return head == 9 ? QVariant(true) : head == 8 ? QVariant(false) : QVariant();
        if (kind == 1) return n <= 3 ? QVariant(qint64(number(at, 1 << n))) : QVariant();
        if (kind == 2 || kind == 3) {
            double v = 0;
            if (n == 2) { const quint32 q = quint32(number(at, 4)); float f; std::memcpy(&f, &q, 4); v = f; }
            else if (n == 3) { const quint64 q = number(at, 8); std::memcpy(&v, &q, 8); }
            return kind == 3 ? v + 978307200 : v;
        }
        if (n == 15) {
            if (at >= quint64(b.size()) || uchar(b[qsizetype(at)]) >> 4 != 1) return {};
            const int k = 1 << (b[qsizetype(at++)] & 3);
            n = number(at, k), at += k;
        }
        const quint64 each = kind == 6 ? 2 : kind == 0xa || kind == 0xc ? refs : kind == 0xd ? 2 * refs : 1;
        if (at > quint64(b.size()) || n > (quint64(b.size()) - at) / each) return {};
        const auto *d = b.constData() + at;
        switch (kind) {
        case 4: return QByteArray(d, qsizetype(n));
        case 5: return QString::fromUtf8(d, qsizetype(n));
        case 6: { QString t(qsizetype(n), Qt::Uninitialized); for (quint64 k = 0; k < n; ++k) t[qsizetype(k)] = QChar(qFromBigEndian<quint16>(d + 2 * k)); return t; }
        case 0xa: case 0xc: { QVariantList l; for (quint64 k = 0; k < n && left > 0; ++k) l << thing(number(at + k * refs, refs), deep + 1); return l; }
        case 0xd: { QVariantMap m; for (quint64 k = 0; k < n && left > 0; ++k) m.insert(thing(number(at + k * refs, refs), deep + 1).toString(), thing(number(at + (n + k) * refs, refs), deep + 1)); return m; }
        }
        return {};
    }
};
}

QVariant readPlist(const QByteArray &file)
{
    if (file.size() < 40 || !file.startsWith("bplist0")) return {};
    Plist p(file);
    const quint64 end = quint64(file.size()) - 32;
    p.wide = uchar(file[qsizetype(end) + 6]), p.refs = uchar(file[qsizetype(end) + 7]);
    p.count = p.number(end + 8, 8), p.table = p.number(end + 24, 8);
    if (p.wide < 1 || p.wide > 8 || p.refs < 1 || p.refs > 8 || p.table >= end || p.count > (end - p.table) / p.wide) return {};
    return p.thing(p.number(end + 16, 8), 0);
}
