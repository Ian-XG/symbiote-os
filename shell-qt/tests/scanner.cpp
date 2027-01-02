// Scanning: what a scanner says it can do, those of a network, the sheets and
// what is done to them, and a PDF of them.
#include "../src/daily/Scanner.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPainter>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <cmath>

static int bad = 0, tried = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++tried;
    if (got == want) return;
    ++bad;
    qWarning("WRONG %s: \"%s\" and not \"%s\"", what, qPrintable(got), qPrintable(want));
}
static void yes(bool b, const char *what) { ++tried; if (!b) { ++bad; qWarning("WRONG %s", what); } }
template<class F> static bool until(F f, int ms = 20000)
{
    QEventLoop l;
    QTimer t, all;
    QObject::connect(&t, &QTimer::timeout, &l, [&] { if (f()) l.exit(0); });
    QObject::connect(&all, &QTimer::timeout, &l, [&] { l.exit(1); });
    t.start(10), all.start(ms);
    return f() || l.exec() == 0;
}
static QString names(const QVariantMap &can, const char *what)
{
    QStringList l;
    for (const QVariant &v : can.value(QLatin1String(what)).toList()) l << v.toMap().value("v").toString();
    return l.join(u' ');
}

static QImage paper(int w, int h, double lean = 0, bool shade = false)
{
    QImage im(w, h, QImage::Format_RGB32);
    im.fill(QColor(236, 232, 220));
    QPainter p(&im);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(w / 2., h / 2.);
    p.rotate(lean);
    p.translate(-w / 2., -h / 2.);
    for (int y = h / 8; y < h * 7 / 8; y += h / 40)
        for (int x = w / 8; x < w * 7 / 8; x += w / 30) p.fillRect(QRectF(x, y, w / 45., h / 110.), QColor(40, 40, 50));
    p.end();
    if (shade)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) { const QRgb c = im.pixel(x, y); const double k = 1 - 0.5 * x / w; im.setPixel(x, y, qRgb(int(qRed(c) * k), int(qGreen(c) * k), int(qBlue(c) * k))); }
    return im;
}

static void tryOptions()
{
    const auto c = ScannerCan::read(R"(
All options specific to device `airscan:e0:Paper machine':
  Standard:
    --resolution 100|300|2400dpi [300]
        Sets the resolution of the scanned image.
    --mode Color|Gray [Color]
    --source Flatbed|ADF|ADF Duplex [Flatbed]
  Geometry:
    -l 0..215.9mm [0]
    -t 0..297.011mm [0]
    -x 0..215.9mm [215.9]
    -y 0..297.011mm [297.011]
)");
    is(c.colour + '|' + c.grey + '|' + c.glass + '|' + c.feeder + '|' + c.both, "Color|Gray|Flatbed|ADF|ADF Duplex", "what a scanner of a network can do");
    is(QString("%1 %2 %3 %4").arg(c.fine.size()).arg(c.fine.value(0)).arg(c.wide).arg(c.high), "2 100 215.9 297.011", "how fine, and how large");
    const auto e = ScannerCan::read(R"(
    --mode Binary|Gray|Color [Binary]
    --depth 8 [8]
    --resolution 50..1200dpi (in steps of 1) [75]
    --source Flatbed|Automatic Document Feeder [Flatbed]
    --adf-mode Simplex|Duplex [inactive]
    --duplex[=(yes|no)] [no]
    --mode-of-nothing x [y]
    -x 0..215.9mm (in steps of 0.1) [215.9]
    -y 0..1e99mm [297.18]
)");
    is(e.feeder + '|' + e.both + '|' + e.twoOption + '|' + e.twoOn, "Automatic Document Feeder||--duplex|yes", "both sides, asked apart");
    is(QString::number(e.fine.size()) + ' ' + QString::number(e.fine.value(0)), "8 75", "a range");
    const auto h = ScannerCan::read("    --mode Black & White|Gray[Error Diffusion]|True Gray|24bit Color[Fast] [24bit Color[Fast]]\n    --source FlatBed|Automatic Document Feeder(left aligned) [Automatic Document Feeder(left aligned)]\n");
    is(h.glass, "FlatBed", "names of another maker");
    is(Scanner::plainly("scanimage: open of device x failed: Invalid argument\n", false), "The scanner does not answer. See that it is on and awake", "what went wrong, in plain words");
    is(Scanner::plainly("scanimage: sane_start: Document feeder out of documents\n", true), "There is no paper in the feeder", "nothing to scan");
}

// ── the network ────────────────────────────────────────────────

static QByteArray b16(int v) { return QByteArray(1, char(v >> 8)) + char(v); }
static QByteArray label(const QByteArray &t) { return char(t.size()) + t; }
static QByteArray record(const QByteArray &name, int type, const QByteArray &data) { return name + b16(type) + b16(0x8001) + QByteArray(4, '\0') + b16(int(data.size())) + data; }
static QByteArray answer()
{
    QByteArray p = QByteArray::fromHex("000084000000000400000000");
    const QByteArray kind = label("_uscan") + label("_tcp") + label("local") + '\0';
    // 12: the kind; the rest points back at it.
    p += record(kind, 12, label("HP LaserJet (AB12)") + QByteArray::fromHex("c00c"));
    const QByteArray who = b16(0xc000 | int(12 + kind.size() + 10));
    p += record(who, 33, QByteArray(4, '\0') + b16(8080) + label("hp") + QByteArray::fromHex("c017"));
    p += record(who, 16, label("txtvers=1") + label("rs=/eSCL/") + label("ty=HP LaserJet \"MFP\" = 1 | #"));
    p += record(label("hp") + QByteArray::fromHex("c017"), 1, QByteArray::fromHex("c0a80114"));
    return p;
}
static void tryNetwork()
{
    const auto l = Scanner::heard(answer(), "192.168.1.20");
    is(QString::number(l.size()), "1", "one answered");
    if (l.size() == 1) is(l[0].name + " at " + l[0].url, "HP LaserJet MFP 1 at http://192.168.1.20:8080/eSCL/", "who, and where");
    yes(Scanner::heard(QByteArray::fromHex("0000840000000001000000000c00c000c00001"), "10.0.0.1").isEmpty(), "a name that points at itself");
    QRandomGenerator any(7);
    const QByteArray good = answer();
    for (int i = 0; i < 60000; ++i) {
        QByteArray b = good;
        for (int k = 0; k <= i % 5; ++k) b[any.bounded(int(b.size()))] = char(any.bounded(256));
        if (i % 3 == 0) b.truncate(any.bounded(int(b.size())));
        for (const FarScanner &f : Scanner::heard(b, "192.168.1.20"))
            if (!f.url.startsWith("http") || f.name.contains('"') || f.name.isEmpty()) { yes(false, "a broken answer"); return; }
    }
}

// ── the sheets ─────────────────────────────────────────────────

static void tryPictures()
{
    for (const double a : {-3.4, 0.0, 1.7, 5.0}) yes(std::abs(Scanner::leaning(paper(900, 1200, a)) - a) < 0.25, qPrintable(QString("leaning %1, and it says %2").arg(a).arg(Scanner::leaning(paper(900, 1200, a)))));
    yes(Scanner::leaning(QImage()) == 0, "nothing does not lean");
    const QImage shaded = paper(900, 1200, 0, true), white = Scanner::cleaned(shaded, false), two = Scanner::cleaned(shaded, true);
    yes(qGray(white.pixel(20, 600)) > 245 && qGray(white.pixel(880, 600)) > 245, "paper is white from side to side");
    const int x = 900 / 8 + 900 / 30 * 20 + 8, y = 1200 / 8 + 30 * 10 + 4;
    yes(qGray(white.pixel(x, y)) < 110 && two.pixelColor(x, y).lightness() == 0, "and writing is dark, in the shade too");
    yes(two.pixelColor(880, 600).lightness() == 255, "black on white");
}

static void trySheets()
{
    QTemporaryDir d;
    const QString a = d.filePath("a.png"), b = d.filePath("b.png");
    QImage im = paper(600, 800);
    { QPainter p(&im); p.fillRect(0, 0, 60, 80, Qt::red); }
    im.setDotsPerMeterX(qRound(200 / 0.0254)), im.setDotsPerMeterY(qRound(200 / 0.0254));
    im.save(a);
    paper(1654, 2339, 2).save(b);
    Scanner s;
    const auto save = [&](const QString &to, bool small = false) {
        QString why = "nothing was said";
        bool done = false;
        const auto c = QObject::connect(&s, &Scanner::saved, [&](const QString &, const QString &w) { why = w; done = true; });
        s.save(to, small);
        until([&] { return done; });
        QObject::disconnect(c);
        return why;
    };
    is(QString::number(s.bring({a, b, d.filePath("none.png")})), "2", "pictures come in");
    const auto shown = [&](int i) { QSize z; return SheetProvider().requestImage(s.pages()[i].toMap()["key"].toString(), &z, {}); };
    is(s.pages()[0].toMap()["mm"].toString(), "76 × 102 mm", "how large it is");
    s.turn(0, 1);
    yes(shown(0).size() == QSize(800, 600) && qRed(shown(0).pixel(780, 10)) > 200 && qBlue(shown(0).pixel(780, 10)) < 60, "turned");
    // The red corner is now at the right: to keep only that.
    s.cut(0, 0.9, 0, 0.1, 0.1);
    yes(shown(0).size() == QSize(80, 60) && qBlue(shown(0).pixel(40, 30)) < 60, "what is cut is what was seen");
    s.uncut(0);
    s.undo();
    yes(shown(0).size() == QSize(80, 60), "back a step");
    s.undo(), s.undo();
    yes(shown(0).size() == QSize(600, 800) && s.canRedo(), "and to how it came");
    s.straighten(1);
    yes(std::abs(s.pages()[1].toMap()["tilt"].toDouble() + 2) < 0.3, "straight");
    s.move(1, 0);
    s.wear(-1, "black");
    yes(s.unsaved(), "it is not saved yet");
    is(save(d.filePath("x.doc")), "It can be a .pdf, a .jpg or a .png", "what it can be");
    is(save(d.filePath("x.pdf")), "", "a PDF");
    yes(!s.unsaved(), "and now it is");
    QFile f(d.filePath("x.pdf"));
    yes(f.open(QIODevice::ReadOnly), "there");
    const QByteArray pdf = f.readAll();
    yes(pdf.startsWith("%PDF-1.5") && pdf.contains("/Count 2") && pdf.contains("/BitsPerComponent 1") && pdf.contains("MediaBox[0 0 216.00 288.00]") && pdf.size() < 200000, "with what it has to have");
    if (const QString keep = qEnvironmentVariable("SYMBIOTE_KEEP"); !keep.isEmpty()) { QFile::copy(f.fileName(), keep + "/black.pdf"); s.wear(-1, "clean"); save(keep + "/clean.pdf", true); s.wear(-1, "as"); save(keep + "/as.pdf"); }
    is(save(d.filePath("p.jpg")), "", "pictures");
    yes(QFileInfo::exists(d.filePath("p.jpg")) && QFileInfo::exists(d.filePath("p 2.jpg")), "one each");
    for (const char *k : {"../../x.jpg_300_0_0_0_0_1_1_as", "1.jpg_300_0_0_0_0_9_9_as", "", "1.jpg", "1.jpg_x_9_nan_nan_nan_nan_nan_zz"}) { QSize z; SheetProvider().requestImage(k, &z, {100, 0}); }
    yes(SheetProvider::sheet("../../x.jpg_300_0_0_0_0_1_1_as").file.isEmpty(), "nothing outside its folder");
}

static void tryAgain()
{
    // What was left is there the next time, and two windows do not mix.
    Scanner s;
    is(QString::number(s.pages().size()), "2", "the sheets of the last time");
    Scanner other;
    is(QString::number(other.pages().size()), "0", "another window has its own");
    SheetProvider::folder = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/symbiote/scans/1";
    s.clear();
    is(QString::number(QDir(SheetProvider::folder).entryList({"*.jpg"}).size()), "0", "and nothing stays when they go");
}

// ── one of a network, from end to end ──────────────────────────

static void tryCable()
{
    QTemporaryDir d;
    const QString usb = d.filePath("bus/usb/devices/");
    const auto put = [&](const QString &at, const QByteArray &t) { QDir().mkpath(QFileInfo(usb + at).path()); QFile f(usb + at); f.open(QIODevice::WriteOnly); f.write(t); };
    is(Scanner::speaksAsPrinter(d.path()), "", "nothing on the cable");
    put("1-2/manufacturer", "HP\n"), put("1-2/product", "HP DeskJet 2700 series\n");
    put("1-2:1.0/bInterfaceClass", "ff\n"), put("1-2:1.0/bInterfaceProtocol", "04\n");
    put("1-3:1.0/bInterfaceClass", "07\n"), put("1-3:1.0/bInterfaceProtocol", "02\n");
    is(Scanner::speaksAsPrinter(d.path()), "", "an old printer, and something else");
    put("1-2:1.1/bInterfaceClass", "07\n"), put("1-2:1.1/bInterfaceProtocol", "04\n");
    is(Scanner::speaksAsPrinter(d.path()), "HP DeskJet 2700 series", "one that speaks as a printer");
}

static void tryScan()
{
    if (QStandardPaths::findExecutable("scanimage").isEmpty() || QStandardPaths::findExecutable("python3").isEmpty()
        || !QFileInfo::exists(qEnvironmentVariable("SYMBIOTE_ESCL")) || QStandardPaths::findExecutable("curl").isEmpty()) { qInfo("Without scanimage: no scan was tried"); return; }
    QTemporaryDir d;
    const auto page = [&](const char *n, bool grey) {
        QImage im = paper(2480, 3508);
        if (grey) im = im.convertToFormat(QImage::Format_Grayscale8);
        im.setDotsPerMeterX(11811), im.setDotsPerMeterY(11811);
        im.save(d.filePath(n), "JPG", 90);
        return d.filePath(n);
    };
    const QString port = QString::number(20000 + QCoreApplication::applicationPid() % 20000);
    QProcess far;
    far.start("python3", {"-I", qEnvironmentVariable("SYMBIOTE_ESCL"), port, page("c.jpg", false), page("g.jpg", true)});
    yes(far.waitForStarted(), "the scanner starts");
    QProcess::execute("sh", {"-c", "for i in $(seq 50); do curl -sf -o /dev/null http://127.0.0.1:" + port + "/eSCL/ScannerStatus && break; sleep 0.1; done"});
    Scanner s;
    QString said;
    int came = 0;
    bool over = false;
    QObject::connect(&s, &Scanner::failed, [&](const QString &w) { said = w; });
    QObject::connect(&s, &Scanner::came, [&] { ++came; });
    QObject::connect(&s, &Scanner::ended, [&] { over = true; });
    s.add("not an address; rm");
    is(said, "An address looks like 192.168.1.20", "what is not an address");
    s.add("127.0.0.1:" + port);
    yes(until([&] { return !s.can().isEmpty() || !s.why().isEmpty(); }), "it says what it can do");
    is(s.why() + s.device(), "airscan:e0:Paper Machine 3000", "which it is");
    const auto cable = Scanner::onCable(port.toInt());
    is(QString::number(cable.size()) + (cable.isEmpty() ? QString() : cable[0].name + ' ' + cable[0].url), "1Paper Machine 3000 http://127.0.0.1:" + port + "/eSCL/", "one on the cable, through a port of here");
    is(names(s.can(), "inks") + '|' + names(s.can(), "fines") + '|' + names(s.can(), "from"), "colour grey black|100 300|glass feeder both", "what can be chosen");
    yes(names(s.can(), "papers").contains("a4 letter") && !names(s.can(), "papers").contains("a3"), "papers that fit");
    const auto go = [&](const char *from, const char *ink) { s.set("from", from), s.set("ink", ink), s.set("fine", "300"), s.set("paper", "a4"); came = 0, over = false, said.clear(); s.scan(); return until([&] { return over; }, 60000); };
    yes(go("glass", "colour") && came == 1 && said.isEmpty(), qPrintable("one from the glass " + said));
    yes(go("feeder", "grey") && came == 2 && said.isEmpty(), qPrintable("two from the feeder " + said));
    yes(go("both", "black") && came == 4 && said.isEmpty(), qPrintable("four, from both sides " + said));
    is(QString::number(s.pages().size()), "7", "all of them");
    is(s.pages()[0].toMap()["mm"].toString(), "210 × 297 mm", "as large as the paper");
    is(s.pages()[6].toMap()["look"].toString(), "black", "black on white");
    far.terminate(), far.waitForFinished();
    yes(go("glass", "colour") && came == 0, "nothing comes from one that is off");
    is(said, "The scanner does not answer. See that it is on and awake", "and it is said");
    s.forget(s.device());
    yes(until([&] { return !s.looking(); }) && s.device().isEmpty() == s.scanners().isEmpty(), "one is forgotten");
    s.clear();
}

int main(int c, char **v)
{
    qputenv("SYMBIOTE_TESTING", "1");
    QGuiApplication app(c, v);
    tryOptions();
    tryNetwork();
    tryPictures();
    trySheets();
    tryAgain();
    tryCable();
    tryScan();
    yes(Scanner::seek(300).size() < 40, "asking the network");
    qInfo("Scanner: %d of %d right", tried - bad, tried);
    return bad ? 1 : 0;
}
