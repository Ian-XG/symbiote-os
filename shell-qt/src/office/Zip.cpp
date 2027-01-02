#include "Zip.h"

#include <QFile>
#include <QXmlStreamReader>
#include <QtEndian>

#include <zlib.h>

static constexpr quint32 LARGEST = 400u * 1024 * 1024;

static quint16 u16(const char *p) { return qFromLittleEndian<quint16>(p); }
static quint32 u32(const char *p) { return qFromLittleEndian<quint32>(p); }

QString Zip::open(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return f.errorString();
    if (f.size() > qint64(LARGEST))
        return QStringLiteral("The file is too large to open here");
    return take(f.readAll());
}

QString Zip::take(const QByteArray &all)
{
    m_at.clear();
    m_all = all;
    const char *d = m_all.constData();
    const qsizetype n = m_all.size();
    if (m_all.startsWith("\xD0\xCF\x11\xE0"))
        return QStringLiteral("It is in the old format, or locked with a password, and neither can be read here");
    // The directory is at the end, behind a comment of up to 64 kB.
    qsizetype end = -1;
    for (qsizetype i = n - 22; i >= 0 && i > n - 22 - 65536; --i)
        if (u32(d + i) == 0x06054b50) {
            end = i;
            break;
        }
    if (end < 0)
        return QStringLiteral("The file is damaged, or not what its name says");
    const int count = u16(d + end + 10);
    qsizetype p = u32(d + end + 16);
    quint64 whole = 0;
    for (int i = 0; i < count; ++i) {
        if (p < 0 || p + 46 > n || u32(d + p) != 0x02014b50)
            return QStringLiteral("The file is damaged");
        const Entry e{u32(d + p + 42), u32(d + p + 20), u32(d + p + 24), u32(d + p + 16), u16(d + p + 10)};
        const int name = u16(d + p + 28), extra = u16(d + p + 30), note = u16(d + p + 32);
        if (p + 46 + name > n)
            return QStringLiteral("The file is damaged");
        whole += e.size;
        if (whole > LARGEST)
            return QStringLiteral("Unpacked, the file is too large to open here");
        QString called = QString::fromUtf8(d + p + 46, name).replace(u'\\', u'/').toLower();
        while (called.startsWith(u'/'))
            called.remove(0, 1);
        m_at.insert(called, e);
        p += 46 + name + extra + note;
    }
    return {};
}

QByteArray Zip::file(const QString &name) const
{
    const auto it = m_at.constFind(name.toLower());
    if (it == m_at.constEnd())
        return {};
    const char *d = m_all.constData();
    const qsizetype n = m_all.size();
    const Entry e = *it;
    if (qsizetype(e.at) + 30 > n || u32(d + e.at) != 0x04034b50)
        return {};
    const qsizetype at = qsizetype(e.at) + 30 + u16(d + e.at + 26) + u16(d + e.at + 28);
    if (at + qsizetype(e.packed) > n)
        return {};
    if (e.method == 0)
        return m_all.mid(at, e.packed);
    if (e.method != 8)
        return {};
    QByteArray out(e.size, Qt::Uninitialized);
    z_stream z{};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
        return {};
    z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(d + at));
    z.avail_in = e.packed;
    z.next_out = reinterpret_cast<Bytef *>(out.data());
    z.avail_out = e.size;
    // Never more than the directory said there would be.
    const int r = inflate(&z, Z_FINISH);
    const bool good = r == Z_STREAM_END && z.total_out == e.size;
    inflateEnd(&z);
    if (!good || crc32(0, reinterpret_cast<const Bytef *>(out.constData()), e.size) != e.crc)
        return {};
    return out;
}

QByteArray Zip::pack(const QList<Part> &parts)
{
    QByteArray out, dir;
    const auto put16 = [](QByteArray &b, quint16 v) { v = qToLittleEndian(v); b.append(reinterpret_cast<char *>(&v), 2); };
    const auto put32 = [](QByteArray &b, quint32 v) { v = qToLittleEndian(v); b.append(reinterpret_cast<char *>(&v), 4); };
    for (const Part &p : parts) {
        const QByteArray name = p.name.toUtf8();
        const quint32 crc = crc32(0, reinterpret_cast<const Bytef *>(p.bytes.constData()), uInt(p.bytes.size()));
        QByteArray packed;
        quint16 method = 0;
        // Pictures are packed already.
        if (!p.name.endsWith(QLatin1String(".png")) && !p.name.endsWith(QLatin1String(".jpg"))
            && !p.name.endsWith(QLatin1String(".jpeg"))) {
            z_stream z{};
            deflateInit2(&z, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
            packed.resize(deflateBound(&z, uLong(p.bytes.size())));
            z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(p.bytes.constData()));
            z.avail_in = uInt(p.bytes.size());
            z.next_out = reinterpret_cast<Bytef *>(packed.data());
            z.avail_out = uInt(packed.size());
            deflate(&z, Z_FINISH);
            packed.resize(z.total_out);
            deflateEnd(&z);
            method = 8;
        } else {
            packed = p.bytes;
        }
        const quint32 at = quint32(out.size());
        const auto common = [&](QByteArray &b) {
            put16(b, 20);
            put16(b, 0x0800);           // the name is UTF-8
            put16(b, method);
            put16(b, 0);
            put16(b, 0x21);             // 1980: nobody needs to know when
            put32(b, crc);
            put32(b, quint32(packed.size()));
            put32(b, quint32(p.bytes.size()));
            put16(b, quint16(name.size()));
            put16(b, 0);
        };
        put32(out, 0x04034b50);
        common(out);
        out += name + packed;
        put32(dir, 0x02014b50);
        put16(dir, 20);
        common(dir);
        put16(dir, 0);
        put16(dir, 0);
        put16(dir, 0);
        put32(dir, 0);
        put32(dir, at);
        dir += name;
    }
    const quint32 at = quint32(out.size());
    out += dir;
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, quint16(parts.size()));
    put16(out, quint16(parts.size()));
    put32(out, quint32(dir.size()));
    put32(out, at);
    put16(out, 0);
    return out;
}

QString joinPart(const QString &from, const QString &target)
{
    if (target.startsWith(u'/'))
        return target.mid(1);
    QStringList at = from.split(u'/');
    at.removeLast();
    for (const QString &s : target.split(u'/')) {
        if (s == QLatin1String("..")) {
            if (!at.isEmpty())
                at.removeLast();
        } else if (s != QLatin1String(".") && !s.isEmpty()) {
            at << s;
        }
    }
    return at.join(u'/');
}

QHash<QString, Rel> relsOf(const Zip &zip, const QString &part)
{
    const int slash = part.lastIndexOf(u'/');
    const QString at = part.left(slash + 1) + QStringLiteral("_rels/") + part.mid(slash + 1) + QStringLiteral(".rels");
    QHash<QString, Rel> out;
    QXmlStreamReader x(zip.file(at));
    while (!x.atEnd())
        if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("Relationship")) {
            const auto a = x.attributes();
            Rel r;
            r.outside = a.value(QLatin1String("TargetMode")) == QLatin1String("External");
            r.target = a.value(QLatin1String("Target")).toString();
            if (!r.outside)
                r.target = joinPart(part, r.target);
            r.type = a.value(QLatin1String("Type")).toString().section(u'/', -1);
            out.insert(a.value(QLatin1String("Id")).toString(), r);
        }
    return out;
}
