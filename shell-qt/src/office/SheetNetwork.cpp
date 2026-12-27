#include "SheetCall.h"

#include <QCryptographicHash>
#include <QStringList>
#include <QUrl>

#include <cmath>

/* Addresses, encodings and sums over text: what lists of machines and findings
 * are full of. Other programs do not know these; they show what was last
 * worked out here. */

static bool address(const QString &s, quint32 *out)
{
    const QStringList p = s.trimmed().split(u'.');
    if (p.size() != 4) return false;
    quint32 v = 0;
    for (const QString &x : p) {
        if (x.isEmpty() || x.size() > 3) return false;
        for (const QChar ch : x) if (ch < u'0' || ch > u'9') return false;
        const uint n = x.toUInt();
        if (n > 255) return false;
        v = v << 8 | n;
    }
    *out = v;
    return true;
}
static QString dotted(quint32 v)
{
    return QStringLiteral("%1.%2.%3.%4").arg(v >> 24).arg(v >> 16 & 255).arg(v >> 8 & 255).arg(v & 255);
}
static quint32 maskOf(int bits) { return bits ? 0xffffffffu << (32 - bits) : 0; }

struct Net { quint32 at = 0; int bits = 32; };
/** "10.0.0.0/8" or an address alone, or with its mask written out. */
static bool network(Call &c, int i, Net *n)
{
    const QString s = c.text(i).trimmed();
    if (c.failed) return false;
    const auto slash = s.indexOf(u'/');
    bool ok = address(slash < 0 ? s : s.left(slash), &n->at);
    if (ok && slash >= 0) {
        quint32 m = 0;
        if (address(s.mid(slash + 1), &m)) {
            n->bits = 0;
            while (n->bits < 32 && m & (0x80000000u >> n->bits)) ++n->bits;
            ok = maskOf(n->bits) == m;
        } else {
            n->bits = s.mid(slash + 1).toInt(&ok);
            ok = ok && n->bits >= 0 && n->bits <= 32;
        }
    }
    if (!ok) c.fail("#VALUE!");
    return ok;
}

/** The base score of CVSS 3.0 and 3.1, from the vector. */
static Value cvss(Call &c)
{
    const QString s = c.text(0).trimmed().toUpper();
    if (c.failed) return {};
    if (!s.startsWith(QLatin1String("CVSS:3.0/")) && !s.startsWith(QLatin1String("CVSS:3.1/"))) return Value::error("#VALUE!");
    QHash<QString, QChar> m;
    for (const QString &p : s.mid(9).split(u'/'))
        if (const QString v = p.section(u':', 1); v.size() == 1) m.insert(p.section(u':', 0, 0), v[0]);
    const bool changed = m.value(QStringLiteral("S")) == u'C';
    const auto pick = [&](const char *k, const char *letters, std::initializer_list<double> v) {
        const int at = int(QLatin1String(letters).indexOf(m.value(QLatin1String(k), u'?')));
        if (at < 0) { c.fail("#VALUE!"); return 0.0; }
        return *(v.begin() + at);
    };
    pick("S", "UC", {0, 0});
    const double av = pick("AV", "NALP", {0.85, 0.62, 0.55, 0.2}), ac = pick("AC", "LH", {0.77, 0.44});
    const double pr = changed ? pick("PR", "NLH", {0.85, 0.68, 0.5}) : pick("PR", "NLH", {0.85, 0.62, 0.27});
    const double ui = pick("UI", "NR", {0.85, 0.62});
    const double conf = pick("C", "HLN", {0.56, 0.22, 0}), integ = pick("I", "HLN", {0.56, 0.22, 0}), avail = pick("A", "HLN", {0.56, 0.22, 0});
    if (c.failed) return {};
    const double iss = 1 - (1 - conf) * (1 - integ) * (1 - avail);
    const double impact = changed ? 7.52 * (iss - 0.029) - 3.25 * std::pow(iss - 0.02, 15) : 6.42 * iss;
    if (impact <= 0) return Value::num(0);
    const double raw = qMin(10.0, (impact + 8.22 * av * ac * pr * ui) * (changed ? 1.08 : 1));
    // Up to the next tenth, by whole numbers, as the standard asks.
    const qint64 k = std::llround(raw * 100000);
    return Value::num(k % 10000 ? double(k / 10000 + 1) / 10 : double(k) / 100000);
}

void addNetwork(FnTable &t)
{
    const auto add = [&t](Fn f) { t.push_back(f); };
    add({"IPTONUM", "s", 1, 1, [](Call &c) { quint32 v = 0; return address(c.text(0), &v) ? Value::num(v) : c.fail("#VALUE!"); }, "address", "An IPv4 address as a number, so that it can be sorted"});
    add({"NUMTOIP", "s", 1, 1, [](Call &c) { const double v = c.num(0); return v < 0 || v > 4294967295.0 ? c.fail("#NUM!") : Value::text(dotted(quint32(v))); }, "number", "A number as an IPv4 address"});
    add({"IPADD", "ss", 2, 2, [](Call &c) { Net n; if (!network(c, 0, &n)) return Value(); const double v = double(n.at) + std::floor(c.num(1)); return v < 0 || v > 4294967295.0 ? c.fail("#NUM!") : Value::text(dotted(quint32(v))); }, "address, by", "The address so many further on"});
    add({"IPNETWORK", "s", 1, 1, [](Call &c) { Net n; return network(c, 0, &n) ? Value::text(dotted(n.at & maskOf(n.bits)) + u'/' + QString::number(n.bits)) : Value(); }, "address/bits", "The network an address is in"});
    add({"IPBROADCAST", "s", 1, 1, [](Call &c) { Net n; return network(c, 0, &n) ? Value::text(dotted(n.at | ~maskOf(n.bits))) : Value(); }, "address/bits", "The last address of a network"});
    add({"IPMASK", "s", 1, 1, [](Call &c) { Net n; return network(c, 0, &n) ? Value::text(dotted(maskOf(n.bits))) : Value(); }, "address/bits", "The mask of a network"});
    add({"IPHOSTS", "s", 1, 1, [](Call &c) { Net n; if (!network(c, 0, &n)) return Value(); const double all = std::pow(2.0, 32 - n.bits); return Value::num(n.bits < 31 ? all - 2 : all); }, "address/bits", "How many machines fit into a network"});
    add({"IPIN", "ss", 2, 2, [](Call &c) { Net a, n; if (!network(c, 0, &a) || !network(c, 1, &n)) return Value(); return Value::boolean((a.at & maskOf(n.bits)) == (n.at & maskOf(n.bits))); }, "address, network/bits", "Whether an address is in a network"});
    add({"IPLIST", "s", 1, 1, [](Call &c) {
             Net n;
             if (!network(c, 0, &n)) return Value();
             if (n.bits < 12) return c.fail("#NUM!");
             const quint32 from = n.at & maskOf(n.bits), skip = n.bits < 31 ? 1 : 0;
             Value out = blockOf((qint64(1) << (32 - n.bits)) - 2 * skip, 1);
             if (out.isError()) return out;
             for (int r = 0; r < out.rows; ++r) out.at(r, 0) = Value::text(dotted(from + skip + quint32(r)));
             return out;
         }, "network/bits", "Every machine's address in a network", NoLift});
    add({"ISIP", "s", 1, 1, [](Call &c) { quint32 v = 0; const Value x = c.one(0); return Value::boolean(x.kind == Value::Text && address(x.s, &v)); }, "text", "Whether it is an IPv4 address", TakesErrors});
    add({"CVSS", "s", 1, 1, cvss, "vector", "The base score of a CVSS 3.1 vector"});
    add({"CVSSWORD", "s", 1, 1, [](Call &c) { const double v = c.num(0); if (v < 0 || v > 10) return c.fail("#NUM!"); return Value::text(QString::fromLatin1(v == 0 ? "None" : v < 4 ? "Low" : v < 7 ? "Medium" : v < 9 ? "High" : "Critical")); }, "score", "Low, Medium, High or Critical"});
    add({"HASH", "ss", 1, 2, [](Call &c) {
             const QString how = c.text(1, QStringLiteral("sha256")).toLower().remove(u'-');
             const QByteArray b = c.text(0).toUtf8();
             if (c.failed) return Value();
             QCryptographicHash::Algorithm a = QCryptographicHash::Sha256;
             if (how == QLatin1String("md5")) a = QCryptographicHash::Md5;
             else if (how == QLatin1String("sha1")) a = QCryptographicHash::Sha1;
             else if (how == QLatin1String("sha512")) a = QCryptographicHash::Sha512;
             else if (how != QLatin1String("sha256")) return c.fail("#VALUE!");
             return Value::text(QString::fromLatin1(QCryptographicHash::hash(b, a).toHex()));
         }, "text, \"sha256\" \"sha1\" \"md5\"", "The checksum of a text"});
    add({"ENTROPY", "s", 1, 1, [](Call &c) {
             const QString s = c.text(0);
             QHash<QChar, int> n;
             for (const QChar ch : s) ++n[ch];
             double e = 0;
             for (const int k : n) e -= double(k) / double(s.size()) * std::log2(double(k) / double(s.size()));
             return Value::num(e);
         }, "text", "Bits per letter: how random a text looks"});
    add({"TOBASE64", "s", 1, 1, [](Call &c) { return Value::text(QString::fromLatin1(c.text(0).toUtf8().toBase64())); }, "text", "Written in base 64"});
    add({"FROMBASE64", "s", 1, 1, [](Call &c) { const auto r = QByteArray::fromBase64Encoding(c.text(0).trimmed().toLatin1(), QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors); return r ? Value::text(QString::fromUtf8(*r)) : c.fail("#VALUE!"); }, "text", "Base 64 back to text"});
    add({"TOHEX", "s", 1, 1, [](Call &c) { return Value::text(QString::fromLatin1(c.text(0).toUtf8().toHex())); }, "text", "The bytes of a text in hexadecimal"});
    add({"FROMHEX", "s", 1, 1, [](Call &c) { const QByteArray b = c.text(0).toLatin1(); return Value::text(QString::fromUtf8(QByteArray::fromHex(b))); }, "text", "Hexadecimal bytes back to text"});
    add({"ENCODEURL", "s", 1, 1, [](Call &c) { return Value::text(QString::fromLatin1(QUrl::toPercentEncoding(c.text(0)))); }, "text", "As it is written in a web address"});
    add({"DECODEURL", "s", 1, 1, [](Call &c) { return Value::text(QUrl::fromPercentEncoding(c.text(0).toUtf8())); }, "text", "Back from a web address"});
}
