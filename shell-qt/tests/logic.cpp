/* The parts that can be wrong quietly: sums, what may be scanned, what nmap
   said, which version is newer, and why a password was refused. */
#include "../src/AccountService.h"
#include "../src/UpdateService.h"
#include "../src/Printers.h"
#include "../src/Defaults.h"
#include "../src/Authority.h"
#include "../src/Hardware.h"
#include "../src/Sound.h"
#include "../src/daily/Diary.h"
#include "../src/daily/Hours.h"
#include "../src/daily/Notes.h"
#include "../src/daily/Player.h"
#include "../src/daily/Tones.h"
#include "../src/apps/Scan.h"
#include "../src/apps/Sums.h"

#include <QFile>
#include <QDir>
#include <QTemporaryDir>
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
    d("2pi", "6.2831853071795864769"); d("3(4+1)", "15"); d("sqrt(16)", "4"); d("√9+1", "4"); d("sin(30)", "0.5");
    d("cos 90", "0"); d("sin(180)", "0"); d("tan 90", "!"); d("asin(1)", "90"); d("ln(e)", "1"); d("log 1000", "3");
    d("log2(8)", "3"); d("ans*2", "84"); d("1/0", "!"); d("5 mod 0", "!"); d("sqrt(-1)", "!"); d("1e3+1", "1001");
    d("1e5000", "1e5000"); d("9^9^9^9^9", "!"); d("sin(1e5000)", "!"); is(s.decimal("sin(1e1200)", "0", false)["ok"].toString(), "false", "too large in radians"); d("2×3÷4−1", "0.5"); d("(1+2", "3"); d("1+", "!"); d(")", "!"); d("1.2.3", "!"); d("foo(1)", "!");
    d("--5", "5"); d("123456789*1000", "123456789000"); d("2**10", "1024"); d("1/3", "0.33333333333333333333"); d("0*5", "0");
    d("200000!", "!"); d("25!", "15511210043330985984000000"); d("(-8)^(1/3)", "-2"); d("(-4)^0.5", "!"); d("0^-1", "!"); d("2^200", "1606938044258990275541962092341162602522202993782792835301376"); d("sqrt(2)^2", "2"); d("floor(1/3*3)", "1"); d("0.1*30 mod 3", "0"); d("(1e200+1)-1e200", "1");
    d("100+10%", "110"); d("100-10%", "90"); d("200+5%*2", "200.1"); d("50+(10%)", "50.1"); d("80+50%+50%", "180"); d("10%+5", "5.1");
    d("1-0.9-0.1", "0"); d("0.1*3", "0.3"); d("1,234.5+1", "1235.5"); d("1,5", "!"); d("1,234,56", "!"); d("3²+2³", "17");
    d("0.00001", "0.00001"); d("0.0000000001", "1e-10"); d("12345678901.25*1", "12345678901.25"); d("9007199254740993", "9007199254740993");
    d("sin(1e-9)", "1.7453292519943295769e-11"); d("sin 3600000030", "0.5"); d("cos 60", "0.5"); d("cbrt 27", "3"); d("tanh 0", "0"); d("asinh(sinh(2))", "2"); d("atanh 2", "!"); d("27^(1/3)", "3");
    is(s.decimal("ans*3", s.decimal("1/3", "0", true)["exact"].toString(), true)["text"].toString(), "1", "a third three times");
    is(s.decimal("1234567.891", "0", true)["grouped"].toString() + s.decimal("-123", "0", true)["grouped"].toString()
       + s.decimal("-1234", "0", true)["grouped"].toString(), "1,234,567.891-123-1,234", "thousands");
    const auto c = [&](const char *v, const char *kind, const char *from, const char *to, const char *want) {
        const QVariantMap r = s.convert(v, kind, from, to);
        is(r["ok"].toBool() ? r["text"].toString() : "!", want, QString("%1 %2 in %3").arg(v, from, to));
    };
    c("1", "length", "mi", "km", "1.609344"); c("1", "length", "m", "mi", "0.00062137119223733396962"); c("100", "heat", "C", "F", "212");
    c("-40", "heat", "F", "C", "-40"); c("0", "heat", "K", "C", "-273.15"); c("-1", "heat", "K", "C", "!"); c("32", "heat", "F", "C", "0");
    c("1", "data", "GiB", "MB", "1073.741824"); c("100", "rate", "Mbps", "MBps", "12.5"); c("180", "angle", "deg", "rad", "3.1415926535897932385");
    c("1", "length", "m", "kg", "!"); c("x", "length", "m", "km", "!"); c("1", "energy", "kWh", "kJ", "3600");
    is(s.flipped("5", 63, 16) + " " + s.flipped("5", 0, 2) + " " + s.inBase("255", 8), "8000000000000005 100 377", "bits turned over");
    for (const QVariant &k : s.kinds())
        for (const QVariant &u : s.units(k.toMap()["v"].toString())) {
            const QString kind = k.toMap()["v"].toString(), id = u.toMap()["v"].toString(), first = s.units(kind)[0].toMap()["v"].toString();
            is(s.convert(s.convert("300", kind, id, first)["exact"].toString(), kind, first, id)["text"].toString(), "300", "there and back " + id);
        }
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

    const auto h = [&](const char *e, int base, int w, const char *want) {
        const QVariantMap r = s.bits(e, "0", w, base);
        is(r["ok"].toBool() ? r["text"].toString() : "!", want, QString("%1 in base %2").arg(e).arg(base));
    };
    h("ff", 16, 32, "255"); h("0b1", 16, 32, "177"); h("ff and 0f", 16, 32, "15"); h("101", 2, 8, "5"); h("12", 2, 8, "!"); h("17", 8, 8, "15");
    h("10.0.0.1", 16, 32, "167772161"); h("0x81 rol 1", 10, 8, "3"); h("3 ror 1", 10, 8, "129"); h("1 rol 64", 10, 64, "1");
    h("swap 1234", 16, 16, "13330"); h("swap 1", 10, 32, "16777216"); h("swap 5", 10, 8, "5"); h("0xff", 2, 8, "255");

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
    const QVariantMap host = hosts.value(0).toMap();
    const QVariantList ports = host["ports"].toList();
    is(host["address"].toString() + host["name"].toString() + host["vendor"].toString(), "10.0.0.5box.lanAcme", "who");
    is(QString::number(ports.size()) + host["open"].toString(), "21", "ports");
    is(ports.value(0).toMap()["version"].toString(), "OpenSSH 9.2", "version");
    is(ports.value(0).toMap()["notes"].toString(), "x: <b>hi", "note");
    is(ports.value(1).toMap()["service"].toString(), "ssl/http", "tls");
    is(n.property("summary").toString(), "1 of 2 answered. Took 1.23 s", "summary");

    const auto newer = [&](const char *a, const char *b, bool want) {
        is(UpdateService::newer(a, b) ? "yes" : "no", want ? "yes" : "no", QString("%1 after %2").arg(a, b));
    };
    newer("2.10", "2.9", true); newer("2.8", "2.7", true); newer("2.7", "2.7", false); newer("2.6", "2.7", false);
    newer("2.7.0", "2.7", false); newer("3", "2.9", true); newer("2.7.1", "2.7", true); newer("", "2.7", false);

    // Printers, as lpstat names them.
    const QVariantList there = Printers::read("Brother_HL network ipps://x/\nHP_M110w permanent ipp://y\n-oevil network z\n", "system default destination: HP_M110w\n");
    is(QString::number(there.size()), "2", "printers, and none with the name of an option");
    is(there.value(0).toMap()["title"].toString() + there.value(0).toMap()["first"].toString() + there.value(1).toMap()["here"].toString(), "HP M110wtruefalse", "the chosen one first");
    is(Printers::read("A network x\n", "no system default destination").value(0).toMap()["first"].toString(), "true", "the only one is the one");
    is(QString::number(Printers::read("", "").size()), "0", "no printers");
    const auto pages = [&](const char *a, const char *want) { is(Printers::pages(a), want, QString("pages %1").arg(a)); };
    pages("1-3, 5", "1-3,5"); pages("2", "2"); pages("1;4", "1,4"); pages("", ""); pages("-o x", ""); pages("3-", ""); pages("a", "");
    is(Printers::options({{"printer", "P"}, {"copies", 2}, {"pages", "1-2"}, {"both", true}, {"grey", true}, {"landscape", true}}).join(' '),
       "-d P -n 2 -o collate=true -P 1-2 -o sides=two-sided-short-edge -o print-color-mode=monochrome", "what lp is given");

    QString now;
    is(Defaults::read("Default application for “x”: b.desktop\nRegistered applications:\n\ta.desktop\n\tb.desktop\nRecommended applications:\n\ta.desktop\n", &now).join(',') + now,
       "b.desktop,a.desktopb.desktop", "what opens it, the one in use first");
    is(Defaults::read("No default applications for “x”\n", &now).join(',') + now, "", "nothing opens it");
    is(Defaults::read("No default applications for “x”\nRegistered applications:\n\ta.desktop\n", &now).join(',') + now, "a.desktop", "one, and none chosen");

    // The sound system, as pw-dump tells it: a laptop with speakers and a socket.
    const QByteArray dump = R"([
      {"id":30,"type":"PipeWire:Interface:Metadata","props":{"metadata.name":"default"},"metadata":[
        {"subject":0,"key":"default.audio.sink","value":{"name":"out"}},{"subject":0,"key":"default.audio.source","value":{"name":"in"}}]},
      {"id":40,"type":"PipeWire:Interface:Device","info":{"props":{"media.class":"Audio/Device","device.description":"Built-in Audio"},"params":{
        "EnumProfile":[{"index":0,"description":"Off","available":"yes"},{"index":1,"description":"Analog","available":"yes"},{"index":2,"description":"HDMI","available":"no"}],
        "Profile":[{"index":1}],
        "EnumRoute":[{"index":0,"direction":"Input","description":"Microphone","available":"unknown","devices":[0]},
                     {"index":1,"direction":"Output","description":"Speakers","available":"unknown","devices":[3]},
                     {"index":2,"direction":"Output","description":"Headphones","available":"no","devices":[3]}],
        "Route":[{"index":1,"direction":"Output","device":3}]}}},
      {"id":41,"type":"PipeWire:Interface:Node","info":{"props":{"media.class":"Audio/Sink","node.name":"out","node.description":"Speakers","device.id":40,"card.profile.device":3},
        "params":{"Props":[{"volume":1.0,"mute":true,"channelVolumes":[0.125,0.064]}]}}},
      {"id":42,"type":"PipeWire:Interface:Node","info":{"props":{"media.class":"Audio/Source","node.name":"in","device.id":"40","card.profile.device":"0"},"params":{}}},
      {"id":43,"type":"PipeWire:Interface:Node","info":{"props":{"media.class":"Audio/Sink","node.name":"auto_null"},"params":{}}},
      {"id":44,"type":"PipeWire:Interface:Node","info":{"props":{"media.class":"Stream/Output/Audio","node.name":"ff","application.name":"Firefox","media.name":"A video"},"params":{}}}])";
    const QVariantMap heard = Sound::read(dump);
    const auto list = [&heard](const char *k) { return heard.value(k).toList(); };
    const QVariantMap spk = list("outputs").value(0).toMap();
    is(QString::number(list("outputs").size()) + QString::number(list("inputs").size()) + QString::number(list("programs").size()) + QString::number(list("cards").size()), "1111", "what plays and listens, without the stand-in");
    is(spk["title"].toString() + spk["volume"].toString() + spk["muted"].toString() + spk["first"].toString(), "Speakers50truetrue", "the speakers, as loud as they sound");
    is(QString::number(spk["ways"].toList().size()) + spk["ways"].toList().value(0).toMap()["on"].toString() + spk["ways"].toList().value(1).toMap()["plugged"].toString(), "2truefalse", "speakers, and headphones that are not in");
    is(list("inputs").value(0).toMap()["ways"].toList().value(0).toMap()["title"].toString() + list("inputs").value(0).toMap()["title"].toString(), "Microphonein", "the microphone, without a name of its own");
    is(QString::number(list("cards").value(0).toMap()["modes"].toList().size()) + list("cards").value(0).toMap()["now"].toString(), "21", "what the card can be used for");
    is(QString::number(Sound::read("nonsense").value("outputs").toList().size()), "0", "nothing understood");

    // The parts, as lspci tells them, and what the kernel missed.
    const QString board = "Slot:\t0000:00:02.0\nClass:\tVGA compatible controller [0300]\nVendor:\tIntel Corporation [8086]\nDevice:\tTigerLake-LP GT2 [Iris Xe Graphics] [9a49]\nDriver:\ti915\n\n"
        "Slot:\t0000:00:1f.3\nClass:\tMultimedia audio controller [0401]\nVendor:\tIntel Corporation [8086]\nDevice:\tTiger Lake-LP Smart Sound Technology Audio Controller [a0c8]\nDriver:\tsof-audio-pci-intel-tgl\n\n"
        "Slot:\t0000:02:00.0\nClass:\tNetwork controller [0280]\nVendor:\tBroadcom Inc. and subsidiaries [14e4]\nDevice:\tBCM43602 802.11ac Wireless LAN SoC [43ba]\n\n"
        "Slot:\t0000:00:00.0\nClass:\tHost bridge [0600]\nVendor:\tIntel Corporation [8086]\nDevice:\tx [1]\n";
    const QVariantList board_ = Hardware::pci(board, "sof-audio-pci-intel-tgl 0000:00:1f.3: Direct firmware load for intel/sof/sof-tgl.ri failed with error -2\ni915 0000:00:02.0: Direct firmware load for i915/x failed\ni915 0000:00:02.0: [drm] Finished loading DMC, Firmware loaded\n");
    QStringList parts;
    for (const QVariant &v : board_)
        parts << v.toMap()["kind"].toString() + '/' + v.toMap()["title"].toString() + '/' + v.toMap()["state"].toString();
    is(parts.join(" | "), "Graphics/Intel Iris Xe Graphics/ok | Sound/Intel Tiger Lake-LP Smart Sound Technology Audio Controller/firmware | Wi-Fi/Broadcom BCM43602 802.11ac Wireless LAN SoC/none", "what each part needs");
    {
        QTemporaryDir t;
        QFile f(t.filePath("readers"));
        f.open(QIODevice::WriteOnly);
        f.write("# Supported by libfprint driver synaptics\nusb:v06CBp00BD*\nusb:v06CBp00C2*\n ID_AUTOSUSPEND=1\n\n# Known unsupported devices\nusb:v06CBp009A*\n");
        f.close();
        QString reads;
        for (const char *id : {"06cb:00bd", "06cb:00c2", "06cb:009a", "27c6:5110"}) reads += Hardware::readsFingers(id, f.fileName()) ? 'y' : 'n';
        is(reads + (Hardware::readsFingers("06cb:00bd", t.filePath("none")) ? "y" : "n"), "yynnn", "fingerprint readers there is a driver for");
    }

    // What polkit's helper says, and whose password is asked for.
    QString kind;
    is(Authority::line("PAM_PROMPT_ECHO_OFF Password: ", &kind) + kind, "Password:PAM_PROMPT_ECHO_OFF", "a prompt");
    is(Authority::line("PAM_TEXT_INFO Contrase\\303\\261a\\n\\\"x\\\"", &kind), "Contrase\u00f1a\n\"x\"", "escaped as C does");
    is(Authority::line("SUCCESS", &kind) + kind, "SUCCESS", "one word");
    const auto user = [](uint uid) { return Authority::Party{"unix-user", {{"uid", uid}}}; };
    is(Authority::whom({user(0), user(65534)}, 1234), "nobody", "somebody before root");
    is(Authority::whom({user(65534), user(0)}, 0), "root", "oneself before anybody");
    is(Authority::whom({{"unix-group", {{"gid", 0u}}}}, 0), "", "a group has no password");

    is(Authority::plain("org.freedesktop.systemd1.manage-units", "theirs", "symbiote-finger@on.service"), "Let a finger stand for the password in a terminal", "in plain words");
    is(Authority::plain("org.freedesktop.systemd1.manage-units", "theirs", "ssh.service"), "theirs", "what is not ours says it itself");

    // Notes, between the page and the file.
    const QString md = "Trip\n- [ ] bags\n  - [x] tent\n- one\n* two\na - b\n";
    is(Notes::fromDisk(md), QString::fromUtf8("Trip\n□ bags\n  ■ tent\n• one\n• two\na - b\n"), "a note, as it is seen");
    is(Notes::toDisk(Notes::fromDisk(md)), "Trip\n- [ ] bags\n  - [x] tent\n- one\n- two\na - b\n", "and back in the file");
    is(Notes::toDisk("x"), "x\n", "the last line ends");
    is(Notes::nameFor("\n# Rent: 3/4?\nx"), "Rent 3 4", "a file's name");
    is(Notes::nameFor("../../etc/passwd"), "etc passwd", "which stays in its folder");
    is(Notes::nameFor(QString::fromUtf8("□ ")), "Note", "of nothing");

    // The calendar: what a file says, and when a thing is.
    qputenv("TZ", "America/Mexico_City");
    const QByteArray ics = "BEGIN:VCALENDAR\r\nBEGIN:VTIMEZONE\r\nTZID:x\r\nEND:VTIMEZONE\r\n"
        "BEGIN:VEVENT\r\nUID:a\r\nDTSTART;TZID=America/New_York:20270301T090000\r\nDURATION:PT1H30M\r\nSUMMARY:Stand\\, up\\nnow\r\n"
        "RRULE:FREQ=WEEKLY;BYDAY=MO,WE;UNTIL=20270331T235959Z\r\nEXDATE;TZID=America/New_York:20270303T090000\r\nATTENDEE;CN=\"A: B\":mailto:a@b.example\r\n"
        "BEGIN:VALARM\r\nTRIGGER:-PT10M\r\nEND:VALARM\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:a\r\nRECURRENCE-ID;TZID=America/New_York:20270308T090000\r\nDTSTART:20270309T150000Z\r\nDTEND:20270309T160000Z\r\nSUMMARY:Mov\r\n ed\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:b\r\nDTSTART;VALUE=DATE:20270131\r\nSUMMARY:Rent\r\nRRULE:FREQ=MONTHLY\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    const auto told = [](const Ics::Event &e, const QDate &a, const QDate &b) {
        QStringList l;
        for (const QDateTime &t : Ics::times(e, a, b)) l << (e.allDay ? t : t.toUTC()).toString("MMdd HHmm");
        return l.join(' ');
    };
    const QDate mar(2027, 3, 1), end(2027, 4, 30);
    for (const auto &all : {Ics::parse(ics), Ics::parse(Ics::write(Ics::parse(ics)))}) {
        is(QString::number(all.size()), "3", "events");
        is(all[0].title + all[0].rest.join("") + QString::number(all[0].alarm), "Stand, up\nnowATTENDEE;CN=\"A: B\":mailto:a@b.example10", "what it says, and what is not ours");
        // New York puts its clocks forward on the 14th: 9:00 there is an hour earlier after it.
        is(told(all[0], mar, end), "0301 1400 0310 1400 0315 1300 0317 1300 0322 1300 0324 1300 0329 1300 0331 1300", "twice a week, by the clock there");
        is(all[2].title + told(all[2], mar, end), "Moved0309 1500", "the one that was moved");
        is(told(all[1], QDate(2027, 2, 1), QDate(2027, 5, 31)), "0331 0000 0531 0000", "on the 31st, where there is one");
    }
    const auto rule = [&](const char *r, const QDate &from, const QDate &to) {
        return told(Ics::parse(QByteArray("BEGIN:VEVENT\nUID:x\nDTSTART;VALUE=DATE:20270105\nRRULE:") + r + "\nEND:VEVENT\n").value(0), from, to).remove(" 0000");
    };
    is(rule("FREQ=DAILY;INTERVAL=3;COUNT=4", QDate(2027, 1, 1), end), "0105 0108 0111 0114", "four times");
    is(rule("FREQ=MONTHLY;BYDAY=2TU", QDate(2027, 1, 1), end), "0112 0209 0309 0413", "the second Tuesday");
    is(rule("FREQ=MONTHLY;BYDAY=-1FR", QDate(2027, 1, 1), end), "0129 0226 0326 0430", "the last Friday");
    is(rule("FREQ=YEARLY", QDate(2030, 1, 1), QDate(2031, 12, 31)), "0105 0105", "every year");
    is(rule("FREQ=WEEKLY;INTERVAL=2", QDate(2027, 3, 1), QDate(2027, 3, 31)), "0302 0316 0330", "every other week, straight to March");
    const auto quick = [](const char *t) {
        const QVariantMap m = Diary::understand(QString::fromUtf8(t), "2027-01-05");
        return m["title"].toString() + '|' + (m["allDay"].toBool() ? QString() : m["from"].toString() + '-' + m["to"].toString());
    };
    is(quick("Lunch with Ana 14:00-15:30"), "Lunch with Ana|840-930", "from and to");
    is(quick("Dentist at 9"), "Dentist|540-600", "at nine");
    is(quick("5pm call mum"), "call mum|1020-1080", "five in the afternoon");
    is(quick("Room 12"), "Room 12|", "not an hour");
    is(quick("Comida a las 15:00"), "Comida|900-960", "as it is said in Spanish");
    is(QString::number(Diary::hour("930")) + QString::number(Diary::hour("25")) + QString::number(Diary::hour("12am")), "570-10", "hours");

    // Alarms. 1 January 2027 is a Friday.
    const QDateTime fri(QDate(2027, 1, 1), QTime(7, 30));
    const auto rings = [&](const QVariantList &days, int h, int m, bool on = true) {
        const qint64 t = Hours::next({{"h", h}, {"m", m}, {"days", days}, {"on", on}, {"at", fri.addSecs(60).toMSecsSinceEpoch()}}, fri);
        return t ? QDateTime::fromMSecsSinceEpoch(t).toString("ddd d HH:mm") : QString("never");
    };
    is(rings({5}, 7, 45), "Fri 1 07:45", "later today");
    is(rings({5}, 7, 30), "Fri 8 07:30", "this very minute has been");
    is(rings({1, 2, 3, 4, 5}, 6, 0), "Mon 4 06:00", "weekdays, past the weekend");
    is(rings({6, 7}, 0, 0), "Sat 2 00:00", "at midnight");
    is(rings({}, 7, 31), "Fri 1 07:31", "once");
    is(rings({5}, 7, 45, false), "never", "off");
    is(QDateTime::fromMSecsSinceEpoch(Hours::once(7, 0, fri)).toString("ddd HH:mm"), "Sat 07:00", "the next seven o'clock");
    for (const QString &tone : Tones::names()) {
        const QByteArray w = Tones::wav(tone);
        int top = 0;
        for (qsizetype i = 44; i + 1 < w.size(); i += 2)
            top = qMax(top, qAbs(int(qFromLittleEndian<qint16>(w.constData() + i))));
        is(w.startsWith("RIFF") && qFromLittleEndian<quint32>(w.constData() + 40) == quint32(w.size() - 44) && top > 8000 && top <= 30000 ? "ok" : QString::number(top), "ok", "a tone: " + tone);
    }

    // As passwd says it, with its last line, which is the same for all of them.
    const auto refused = [&](const char *said, const char *want) {
        is(AccountService::plain(QString::fromUtf8(said) + "passwd: Authentication token manipulation error\npasswd: password unchanged\n"), want, said);
    };
    refused("Current password: ", "The current password is not right.");
    refused("Current password: New password: Retype new password: You must choose a longer password.\n", "That is too short. Six characters is the least.");
    refused("Current password: New password: Retype new password: The password has not been changed.\n", "That is the password you have now.");
    refused("New password: Retype new password: Bad: new password is too simple\n", "That is too easy to guess, or too close to the one you have now.");
    is(AccountService::plain("no idea"), "The password was not changed.", "anything else");

    // The player: times, and what of a folder is played and in which order.
    is(Player::clock(0), "0:00", "the start"); is(Player::clock(65.9), "1:05", "a minute"); is(Player::clock(3725), "1:02:05", "an hour"); is(Player::clock(-3), "0:00", "before the start");
    {
        QTemporaryDir t;
        QDir(t.path()).mkdir("disc 2");
        for (const char *n : {"10 ten.mp3", "2 two.flac", "cover.jpg", "notes.txt", "1 one.OGG", "disc 2/a.mp3"}) { QFile f(t.filePath(n)); f.open(QIODevice::WriteOnly); }
        QStringList got;
        for (const QString &p : Player::playable({t.path()})) got << QDir(t.path()).relativeFilePath(p);
        is(got.join("|"), "1 one.OGG|2 two.flac|10 ten.mp3|disc 2/a.mp3", "a folder is played in its order");
        is(Player::playable({t.filePath("notes.txt")}).size() == 1 ? "1" : "0", "1", "what is chosen is tried");
        is(Player::isSubtitle("x.SRT") && !Player::isVideo("x.srt") ? "1" : "0", "1", "subtitles");
    }

    std::printf("%d checks, %d failed\n", tried, bad);
    return bad ? 1 : 0;
}
