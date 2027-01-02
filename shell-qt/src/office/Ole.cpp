#include "Ole.h"

QByteArray oleStream(const QByteArray &all, const QStringList &names, QString *why)
{
    *why = QStringLiteral("The file is damaged");
    At h(all);
    if (all.size() < 512) return {};
    const auto u16 = [&](int at) { h.i = at; return h.u16(); };
    const auto u32 = [&](qsizetype at) { h.i = at; return h.u32(); };
    const int shift = u16(30), little = u16(32);
    if ((shift != 9 && shift != 12) || little != 6) return {};
    const qsizetype size = qsizetype(1) << shift, sectors = all.size() / size + 1;
    const auto place = [&](quint32 s) { return (qsizetype(s) + 1) << shift; };
    QList<quint32> tables, fat;
    for (int i = 0; i < 109; ++i) tables << u32(76 + 4 * i);
    for (quint32 s = u32(68), turn = 0; s < 0xfffffffa && qsizetype(s) < sectors && turn < sectors; ++turn) {
        for (int i = 0; i < size / 4 - 1; ++i) tables << u32(place(s) + 4 * i);
        s = u32(place(s) + size - 4);
    }
    for (const quint32 t : tables) {
        if (t >= 0xfffffffa) continue;
        if (qsizetype(t) >= sectors || fat.size() > sectors + size) break;
        for (int i = 0; i < size / 4; ++i) fat << u32(place(t) + 4 * i);
    }
    const auto chain = [&](quint32 s, qint64 most) {
        QByteArray out;
        for (qsizetype turn = 0; s < 0xfffffffa && qsizetype(s) < fat.size() && turn <= sectors && out.size() < most; ++turn, s = fat[s]) out += all.mid(place(s), size);
        return out;
    };
    const QByteArray dir = chain(u32(48), 64 << 20);
    QByteArray root, smallFat;
    for (const QString &want : names)
        for (qsizetype i = 0; i + 128 <= dir.size(); i += 128) {
            At e(reinterpret_cast<const uchar *>(dir.constData()) + i, 128);
            e.i = 64;
            const int len = e.u16(), type = e.u8();
            e.i = 0;
            const QString name = e.chars(qBound(0, len / 2 - 1, 31), true);
            e.i = 116;
            const quint32 first = e.u32(), bytes = e.u32();
            if (type == 5 && root.isEmpty()) root = chain(first, all.size() + size);
            if (type != 2 || name.compare(want, Qt::CaseInsensitive)) continue;
            why->clear();
            if (bytes >= u32(56)) return chain(first, qint64(bytes) + size).left(bytes);
            smallFat = chain(u32(60), all.size() + size);
            QByteArray out;
            At f(smallFat);
            for (quint32 s = first, turn = 0; s < 0xfffffffa && turn < 100000 && out.size() < qsizetype(bytes); ++turn) {
                out += root.mid(qsizetype(s) * 64, 64);
                f.i = qsizetype(s) * 4;
                if (!f.has(4)) break;
                s = f.u32();
            }
            return out.left(bytes);
        }
    *why = QStringLiteral("There is no workbook in this file");
    return {};
}

static void pictures(At a, qsizetype from, int deep, QHash<qsizetype, QByteArray> *to, bool *old)
{
    while (a.has(8) && to->size() < 20000) {
        const qsizetype here = from + a.i;
        const int head = a.u16(), type = a.u16();
        const quint32 len = a.u32();
        if (qsizetype(len) > a.n - a.i) return;
        At p = a.part(len);
        const int inst = head >> 4;
        if (type == 0xf007) {
            p.skip(33);
            p.skip(p.u8() + 2);
            if (p.ok()) pictures(p.part(p.n - p.i), 0, deep + 1, to, old);
        } else if ((head & 15) == 15 && deep < 12) pictures(p, here + 8, deep + 1, to, old);
        else if (type == 0xf01d || type == 0xf02a || type == 0xf01e || type == 0xf01f || type == 0xf029) {
            // One or two fingerprints of it, and a byte, before the picture itself.
            const bool two = type == 0xf01e ? inst == 0x6e1 : type == 0xf01f ? inst == 0x7a9 : type == 0xf029 ? inst == 0x6e5 : inst == 0x46b || inst == 0x6e3;
            p.skip(two ? 33 : 17);
            QByteArray b = p.ok() ? p.bytes(p.n - p.i) : QByteArray();
            if (type == 0xf01f && b.size() > 40) {
                // Without the beginning that makes a file of it.
                At d(b);
                const quint32 size = d.u32();
                d.i = 14;
                const int bits = d.u16();
                const quint32 pack = d.u32();
                d.i = 32;
                const quint32 used = d.u32();
                const quint32 at = 14 + size + (bits <= 8 ? 4 * (used && used <= 256 ? used : 1u << bits) : pack == 3 && size == 40 ? 12 : 0);
                QByteArray f("BM");
                for (const quint32 v : {quint32(b.size() + 14), 0u, at}) { uchar le[4]; qToLittleEndian(v, le); f.append(reinterpret_cast<const char *>(le), 4); }
                b.prepend(f);
            }
            if (!b.isEmpty()) to->insert(here, b);
        } else if (type >= 0xf01a && type <= 0xf01c && old) *old = true;
    }
}

QHash<qsizetype, QByteArray> officePictures(const QByteArray &records, bool *old)
{
    QHash<qsizetype, QByteArray> out;
    pictures(At(records), 0, 0, &out, old);
    return out;
}
