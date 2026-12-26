/* The parts of the apps that can be wrong quietly: sums, what may be scanned,
   what nmap said, and a text that has to come back as it was. */
#include "../src/apps/Scan.h"
#include "../src/apps/Sums.h"

#include <QCoreApplication>
#include <cstdio>

static int bad = 0, tried = 0;
static void is(const QString &got, const QString &want, const QString &of)
{
    ++tried;
    if (got == want)
        return;
    ++bad;
    std::printf("FAILED %s: %s, not %s\n", qPrintable(of), qPrintable(got), qPrintable(want));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Sums s;
    const auto d = [&](const char *e, const char *want) {
        const QVariantMap r = s.decimal(QString::fromUtf8(e), "42", true);
        is(r["ok"].toBool() ? r["text"].toString() : "!", want, e);
    };
    d("1+2*3", "7"); d("(1+2)*3", "9"); d("2^3^2", "512"); d("-2^2", "-4"); d("2^-1", "0.5"); d("10-4-3", "3");
    d("0.1+0.2", "0.3"); d("50%", "0.5"); d("200*10%", "20"); d("5!", "120"); d("3!!", "720"); d("7 mod 4", "3");
    d("2pi", "6.28318530718"); d("3(4+1)", "15"); d("sqrt(16)", "4"); d("√9+1", "4"); d("sin(30)", "0.5");
    d("cos 90", "0"); d("sin(180)", "0"); d("tan 90", "!"); d("asin(1)", "90"); d("ln(e)", "1"); d("log 1000", "3");
    d("log2(8)", "3"); d("ans*2", "84"); d("1/0", "!"); d("5 mod 0", "!"); d("sqrt(-1)", "!"); d("1e3+1", "1001");
    d("1e400", "!"); d("2×3÷4−1", "0.5"); d("(1+2", "3"); d("1+", "!"); d(")", "!"); d("1.2.3", "!"); d("foo(1)", "!");
    d("--5", "5"); d("123456789*1000", "123456789000"); d("2**10", "1024"); d("1/3", "0.333333333333"); d("0*5", "0");
    d("171!", "!"); d("(-8)^(1/3)", "!");
    QString deep(5000, '(');
    is(s.decimal(deep + "1", "0", true)["ok"].toString(), "false", "5000 brackets");
    is(s.decimal(QString(5000, '-') + "1", "0", true)["ok"].toString(), "false", "5000 signs");
    is(s.bits(QString(5000, '~') + "1", "0", 32)["ok"].toString(), "false", "5000 nots");

    const auto b = [&](const char *e, int w, const char *key, const char *want) {
        const QVariantMap r = s.bits(QString::fromUtf8(e), "255", w);
        is(r["ok"].toBool() ? r[key].toString() : "!", want, QString("%1 in %2").arg(e).arg(w));
    };
    b("0xff & 0x0f", 32, "text", "15"); b("1 << 31", 32, "signed", "-2147483648"); b("~0", 8, "text", "255");
    b("~0", 64, "text", "18446744073709551615"); b("-1", 16, "hex", "FFFF"); b("255 + 1", 8, "text", "0");
    b("192.168.1.10", 32, "hex", "C0A8 010A"); b("0xC0A8010A", 32, "ip", "192.168.1.10"); b("0b1010 xor 0b0110", 8, "bin", "0000 1100");
    b("0x41424344", 32, "chars", "ABCD"); b("256", 8, "text", "!"); b("1 << 64", 64, "text", "0"); b("1/0", 32, "text", "!");
    b("ans or 0x100", 32, "text", "511"); b("'A'", 8, "text", "65"); b("0o17", 8, "text", "15"); b("ff", 8, "text", "!");
    b("1 | 2 ^ 3 & 1", 8, "text", "3"); b("99999999999999999999", 64, "text", "!"); b("0x", 8, "text", "!");
    b("300.1.1.1", 32, "text", "!"); b("0xffff_0000", 32, "text", "4294901760");

    Scan n;
    const auto ok = [&](const char *t, const char *p, bool good) {
        is(n.wrong(t, p).isEmpty() ? "ok" : "no", good ? "ok" : "no", QString("target \"%1\" \"%2\"").arg(t, p));
    };
    ok("192.168.1.0/24", "", true); ok("scanme.example.org", "22,80,8000-8100", true); ok("10.0.0.1-20 fe80::1", "", true);
    ok("[::1]", "", true); ok("", "", false); ok("-oN /etc/passwd", "", false); ok("10.0.0.1 --script=x", "", false);
    ok("a;reboot", "", false); ok("$(id)", "", false); ok("a|b", "", false); ok("10.0.0.1\n-iL x", "", false);
    ok("1.1.1.1", "22 -oN x", false); ok("1.1.1.1", "70000", false); ok("1.1.1.1", "--", false); ok("'a'", "", false);
    is(n.command("10.0.0.5", "quick", ""), "nmap -F -T4 10.0.0.5", "quick");
    is(n.command("10.0.0.5", "deep", "80"), "nmap -sV -sC -p 80 -T4 10.0.0.5", "deep with ports");
    is(n.command("fe80::1", "find", "80"), "nmap -sn -6 -T4 fe80::1", "find, v6");

    // In pieces, as it comes down a pipe.
    const QByteArray xml = R"(<?xml version="1.0"?><!DOCTYPE nmaprun><nmaprun scanner="nmap">
<taskprogress task="Connect Scan" percent="42.50" remaining="3"/>
<host><status state="up"/><address addr="10.0.0.5" addrtype="ipv4"/><address addr="AA:BB:CC:00:00:01" addrtype="mac" vendor="Acme"/>
<hostnames><hostname name="box.lan" type="PTR"/></hostnames><ports><extraports state="closed" count="98"/>
<port protocol="tcp" portid="22"><state state="open"/><service name="ssh" product="OpenSSH" version="9.2"/><script id="x" output="&lt;b&gt;hi"/></port>
<port protocol="tcp" portid="443"><state state="filtered"/><service name="http" tunnel="ssl"/></port></ports></host>
<host><status state="down"/><address addr="10.0.0.6" addrtype="ipv4"/></host>
<runstats><finished elapsed="1.23"/><hosts up="1" down="1" total="2"/></runstats></nmaprun>)";
    for (int i = 0; i < xml.size(); i += 7)
        n.feed(xml.mid(i, 7));
    const QVariantList hosts = n.property("hosts").toList();
    is(QString::number(hosts.size()), "1", "machines that answered");
    const QVariantMap h = hosts.value(0).toMap();
    const QVariantList ports = h["ports"].toList();
    is(h["address"].toString() + h["name"].toString() + h["vendor"].toString(), "10.0.0.5box.lanAcme", "who");
    is(QString::number(ports.size()) + h["open"].toString(), "21", "ports");
    is(ports.value(0).toMap()["version"].toString(), "OpenSSH 9.2", "version");
    is(ports.value(0).toMap()["notes"].toString(), "x: <b>hi", "note");
    is(ports.value(1).toMap()["service"].toString(), "ssl/http", "tls");
    is(n.property("summary").toString(), "1 of 2 answered. Took 1.23 s", "summary");

    std::printf("%d checks, %d failed\n", tried, bad);
    return bad ? 1 : 0;
}
