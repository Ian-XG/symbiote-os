// Camera: what cameras write made into pictures, which way of working is
// chosen, and pictures and films that are kept. The camera is made up.
#include "../src/daily/Camera.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>
#include <cstdio>
#include <functional>
#include <linux/videodev2.h>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}
static void yes(bool b, const char *what) { is(b ? "yes" : "no", "yes", what); }
static bool near(QColor a, QColor b, int by) { return qAbs(a.red() - b.red()) <= by && qAbs(a.green() - b.green()) <= by && qAbs(a.blue() - b.blue()) <= by; }

/** Red on the left and blue on the right, written as such a camera would. */
static Shot made(quint32 f, int w, int h, int extra = 0)
{
    const int Y[] = {81, 41}, U[] = {90, 240}, V[] = {240, 110};
    Shot s; s.format = f; s.size = QSize(w, h);
    const auto at = [&](int x) { return x * 2 < w ? 0 : 1; };
    if (f == V4L2_PIX_FMT_MJPEG) { QImage i(w, h, QImage::Format_RGB32); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) i.setPixelColor(x, y, at(x) ? Qt::blue : Qt::red); QBuffer b(&s.data); b.open(QIODevice::WriteOnly); i.save(&b, "JPG", 95); return s; }
    const bool two = f == V4L2_PIX_FMT_YUYV || f == V4L2_PIX_FMT_UYVY, three = f == V4L2_PIX_FMT_RGB24 || f == V4L2_PIX_FMT_BGR24;
    s.stride = (two ? w * 2 : three ? w * 3 : w) + extra;
    const auto pad = [&](int n) { s.data.append(QByteArray(n, char(0x77))); };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int k = at(x), c = x & 1 ? V[k] : U[k];
            if (f == V4L2_PIX_FMT_YUYV) { s.data += char(Y[k]); s.data += char(c); } else if (f == V4L2_PIX_FMT_UYVY) { s.data += char(c); s.data += char(Y[k]); }
            else if (three) { const bool r = f == V4L2_PIX_FMT_RGB24; s.data += char(k == 0 && r ? 255 : k == 1 && !r ? 255 : 0); s.data += char(0); s.data += char(k == 0 && !r ? 255 : k == 1 && r ? 255 : 0); }
            else s.data += char(Y[k]);
        }
        pad(extra);
    }
    if (f == V4L2_PIX_FMT_NV12) for (int y = 0; y < h / 2; ++y) { for (int x = 0; x < w; x += 2) { s.data += char(U[at(x)]); s.data += char(V[at(x)]); } pad(extra); }
    if (f == V4L2_PIX_FMT_YUV420) for (const int *c : {U, V}) for (int y = 0; y < h / 2; ++y) { for (int x = 0; x < w; x += 2) s.data += char(c[at(x)]); pad(extra / 2); }
    return s;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    for (const auto &[f, name] : {std::pair<quint32, const char *>(V4L2_PIX_FMT_YUYV, "YUYV"), {V4L2_PIX_FMT_UYVY, "UYVY"}, {V4L2_PIX_FMT_NV12, "NV12"}, {V4L2_PIX_FMT_YUV420, "YU12"}, {V4L2_PIX_FMT_RGB24, "RGB3"}, {V4L2_PIX_FMT_BGR24, "BGR3"}, {V4L2_PIX_FMT_MJPEG, "MJPG"}})
        for (int extra : {0, 32}) {
            const QImage i = made(f, 64, 48, extra).image();
            yes(i.size() == QSize(64, 48) && near(i.pixelColor(8, 40), Qt::red, 4) && near(i.pixelColor(56, 47), Qt::blue, 4), name);
            Shot s = made(f, 64, 48, extra); s.data.chop(s.data.size() / 2);
            if (f != V4L2_PIX_FMT_MJPEG) yes(s.image().isNull(), "half of one is not read past its end"); else s.image();
        }
    { Shot s = made(V4L2_PIX_FMT_NV12, 64, 48); s.size = QSize(65, 48); s.stride = 65; s.image(); s.size = QSize(64, 49); s.stride = 64; s.image(); s.stride = 3; yes(s.image().isNull(), "a line shorter than the picture"); s.format = 1; yes(s.image().isNull(), "one that nobody knows"); }

    const quint32 M = V4L2_PIX_FMT_MJPEG, Y = V4L2_PIX_FMT_YUYV;
    const auto pick = [](const QList<CameraMode> &l, QSize w = {}) { const CameraMode m = Camera::choose(l, w); return QString("%1 %2x%3 %4").arg(m.format == V4L2_PIX_FMT_MJPEG ? "packed" : m.format ? "plain" : "none").arg(m.size.width()).arg(m.size.height()).arg(m.rate); };
    const QList<CameraMode> usual{{Y, {640, 480}, 30}, {Y, {1280, 720}, 10}, {Y, {1920, 1080}, 5}, {M, {640, 480}, 30}, {M, {1280, 720}, 30}, {M, {1920, 1080}, 30}, {M, {3840, 2160}, 30}};
    is(pick(usual), "packed 1920x1080 30", "the best that moves as it should"); is(pick(usual, {640, 480}), "plain 640x480 30", "as it is when that is as quick"); is(pick(usual, {1280, 720}), "packed 1280x720 30", "a size that was asked for");
    is(pick(usual, {3840, 2160}), "packed 3840x2160 30", "the largest when it is asked for"); is(pick({{Y, {640, 480}, 30}, {Y, {1280, 720}, 10}}), "plain 640x480 30", "an old one"); is(pick({}), "none -1x-1 0", "none at all");

    Camera c;
    QString heard; QObject::connect(&c, &Camera::taken, [&](const QString &p) { heard = "+" + p; }); QObject::connect(&c, &Camera::filmed, [&](const QString &p) { heard = "=" + p; }); QObject::connect(&c, &Camera::failed, [&](const QString &w) { heard += "-" + w; });
    const auto feed = [&](const Shot &s, int ms, const std::function<bool()> &until = [] { return false; }) { QElapsedTimer e; e.start(); while (e.elapsed() < ms && !until()) { c.arrived(s); QElapsedTimer f; f.start(); while (f.elapsed() < 33) app.processEvents(QEventLoop::AllEvents, 10); } };
    Camera::modesOf("/dev/null"); c.look(); is(c.why(), "There is no camera", "where there is none");
    const Shot packed = made(M, 320, 240);
    c.photo(); c.arrived(packed);
    yes(heard.startsWith("+") && heard.endsWith(".jpg") && heard.contains("/Camera/"), "a picture is kept"); { QFile f(heard.mid(1)); yes(f.open(QIODevice::ReadOnly) && f.readAll() == packed.data, "as it came"); }
    const QString first = heard; c.photo(); c.arrived(made(Y, 320, 240)); yes(heard != first && near(QImage(heard.mid(1)).pixelColor(20, 20), Qt::red, 12), "another, in the same second");
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) { printf("  not tried: films, there is no ffmpeg\n"); }
    else {
        // The microphones: none at all, one that says nothing and one that whistles.
        const QString bin = QDir::homePath() + "/bin", mic = bin + "/pw-record", path = qEnvironmentVariable("PATH");
        QDir().mkpath(bin);
        const auto microphone = [&](const char *does) { QFile::remove(mic); if (!*does) return; QFile f(mic); f.open(QIODevice::WriteOnly); f.write("#!/bin/sh\n"); f.write(does); f.close(); f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); };
        qputenv("PATH", (bin + ":" + path).toUtf8());
        const char *whistle = "sleep 1.2; exec ffmpeg -v error -re -f lavfi -i sine=1000:sample_rate=48000 -af volume=10dB -ac 2 -f s16le -\n";
        const auto probe = [&](const QString &film, const QStringList &how) { QProcess p; p.setProcessChannelMode(QProcess::MergedChannels); p.start("ffmpeg", QStringList{"-hide_banner", "-i", film} + how); p.waitForFinished(20000); return QString::fromUtf8(p.readAll()); };
        struct Try { Shot shot; const char *mic; bool sound; };
        for (const Try &t : {Try{packed, "", false}, Try{made(Y, 320, 240), "", true}, Try{made(V4L2_PIX_FMT_NV12, 320, 240, 64), "sleep 60\n", true}, Try{packed, whistle, true}, Try{made(V4L2_PIX_FMT_YUV420, 320, 240), "", false}, Try{made(V4L2_PIX_FMT_UYVY, 320, 240, 32), "", false},
                             Try{made(V4L2_PIX_FMT_RGB24, 320, 240), "", false}, Try{made(V4L2_PIX_FMT_BGR24, 320, 240, 16), "", false}}) {
            const Shot &s = t.shot;
            microphone(t.mic);
            heard.clear(); c.arrived(s); c.film(t.sound);
            feed(s, t.sound ? 3500 : 1000); yes(c.filming(), "filming"); is(heard, t.sound && t.mic != whistle ? "-No microphone answers, so the film has no sound" : "", "what is said of the microphone");
            heard.clear(); c.stop(); yes(c.finishing(), "it is being finished"); feed(s, 15000, [&] { return !c.finishing(); });
            yes(heard.startsWith("=") && heard.endsWith(".mp4"), "a film"); const QString film = heard.mid(1); yes(!QFile::exists(film.chopped(4) + ".mkv"), "and only that");
            probe(film, {"-frames:v", "20", "-update", "1", "-y", film + ".png"}); const QImage i(film + ".png");
            yes(i.size() == QSize(320, 240) && near(i.pixelColor(20, 20), Qt::red, 16) && near(i.pixelColor(300, 220), Qt::blue, 16), "with what was seen in it");
            const QString about = probe(film, {"-map", "0:a?", "-af", "silencedetect=n=-40dB:d=0.2,volumedetect", "-f", "null", "-"});
            yes(about.contains("Audio: aac") == t.sound, "sound only when it was asked for");
            const QStringList d = about.section("Duration: ", 1).section(',', 0, 0).split(':'); const double is_ = d.value(2).toDouble(), want = t.sound ? 3.5 : 1;
            yes(is_ > want - 0.3 && is_ < want + 0.4, qPrintable(QString("as long as it took, %1").arg(is_)));
            if (t.mic == whistle) { yes(about.contains("silence_start: 0\n") || about.contains("silence_start: -0") || about.contains("silence_start: 0"), "its first word is late"); const double end = about.section("silence_end: ", 1).section(' ', 0, 0).toDouble(); yes(end > 0.3 && end < 1.7 && about.count("silence_start") == 1, qPrintable(QString("by as much as it was, %1, and then it does not stop").arg(end))); }
        }
        // A computer that takes three times as long as it waits for one that is stuck; and one that is.
        microphone("");
        const QString maker = bin + "/ffmpeg", real = QStandardPaths::findExecutable("ffmpeg", path.split(':'));
        const auto encoder = [&](const QByteArray &does) { QFile::remove(maker); QFile f(maker); f.open(QIODevice::WriteOnly); f.write("#!/bin/bash\ncase \"$*\" in *pipe:0*) ;; *) exec " + real.toUtf8() + " \"$@\";; esac\n" + does); f.close(); f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); };
        Camera::Look = 100; Camera::Patience = 10;
        const Shot s = made(Y, 320, 240);
        encoder("while head -c 250000 > $0.bit; [ -s $0.bit ]; do cat $0.bit; sleep .15; done | " + real.toUtf8() + " \"$@\"\n");
        heard.clear(); c.arrived(s); c.film(false); feed(s, 1000);
        QElapsedTimer took; took.start(); c.stop(); feed(s, 20000, [&] { return !c.finishing(); });
        yes(took.elapsed() > 1500 && heard.startsWith("=") && heard.endsWith(".mp4"), qPrintable(QString("a slow one is waited for, %1 in %2").arg(heard).arg(took.elapsed())));
        encoder("trap '' TERM\nwhile :; do sleep 1; done\n");
        heard.clear(); c.arrived(s); c.film(false); feed(s, 500);
        took.start(); c.stop(); feed(s, 20000, [&] { return !c.finishing(); });
        yes(took.elapsed() < 5000 && heard.startsWith("-"), qPrintable(QString("a stuck one is not, %1 in %2").arg(heard).arg(took.elapsed())));
        QFile::remove(maker);
    }
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
