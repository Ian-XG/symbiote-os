#pragma once

#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QtEndian>

/* What the files of Office 97 to 2003 have in common: [MS-CFB], a small disk
 * in a file, and [MS-ODRAW] for their pictures. Everything in them is a length
 * or a place that somebody else wrote down, and is taken through At, which
 * never goes past the end. */

/** Bytes, and how far they were read. Past the end there are zeros. */
struct At
{
    const uchar *d = nullptr;
    qsizetype n = 0, i = 0;
    At() = default;
    QByteArray whose;                           // so that they stay for as long as they are looked at
    At(const QByteArray &b) : d(reinterpret_cast<const uchar *>(b.constData())), n(b.size()), whose(b) {}
    At(const uchar *p, qsizetype k) : d(p), n(k) {}
    bool has(qsizetype k) const { return k >= 0 && i <= n - k; }
    quint8 u8() { return has(1) ? d[i++] : (i = n + 1, 0); }
    quint16 u16() { if (!has(2)) return i = n + 1, 0; const quint16 v = qFromLittleEndian<quint16>(d + i); i += 2; return v; }
    quint32 u32() { if (!has(4)) return i = n + 1, 0; const quint32 v = qFromLittleEndian<quint32>(d + i); i += 4; return v; }
    double f64() { if (!has(8)) return i = n + 1, 0; const double v = qFromLittleEndian<double>(d + i); i += 8; return v; }
    qint16 i16() { return qint16(u16()); }
    qint32 i32() { return qint32(u32()); }
    void skip(qsizetype k) { i = has(k) ? i + k : n + 1; }
    bool ok() const { return i <= n; }
    bool end() const { return i >= n; }
    QByteArray bytes(qsizetype k) { const At p = part(k); return QByteArray(reinterpret_cast<const char *>(p.d), p.n); }
    At part(qsizetype k) { At p; if (has(k)) p = At(d + i, k), p.whose = whose; skip(k); return p; }
    QString chars(int count, bool wide)
    {
        const qsizetype k = wide ? 2 * qsizetype(count) : count;
        if (!has(k)) { i = n + 1; return {}; }
        QString s;
        if (wide) { s.resize(count); for (int c = 0; c < count; ++c) s[c] = QChar(qFromLittleEndian<quint16>(d + i + 2 * c)); }
        else s = QString::fromLatin1(reinterpret_cast<const char *>(d + i), count);
        i += k;
        return s;
    }
    /** With one or two bytes of length, and one that says how wide the letters are. */
    QString string(bool shortOne) { const int k = shortOne ? u8() : u16(); return chars(k, u8() & 1); }
};

/** The first stream there is of these, out of a file that is a small disk. */
QByteArray oleStream(const QByteArray &all, const QStringList &names, QString *why);
/** The pictures in these records, by where the record of each begins: as files. */
QHash<qsizetype, QByteArray> officePictures(const QByteArray &records, bool *old = nullptr);
