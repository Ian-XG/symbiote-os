// Small pictures of films and PDFs: asked for once, given up when told to, and
// never of what would have to be fetched from a phone.
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QTimer>

#include "../src/apps/Looks.h"

static int bad = 0, all = 0;
#define CHECK(x) do { ++all; if (!(x)) { ++bad; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static QByteArray slurp(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

static QSize ask(LookProvider &p, const QString &id, int stopAfter = -1)
{
    QQuickImageResponse *r = p.requestImageResponse(id, QSize(40, 30));
    QEventLoop loop;    // told from another thread, so it waits in the queue until this is asked for
    QObject::connect(r, &QQuickImageResponse::finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
    QTimer::singleShot(20000, &loop, &QEventLoop::quit);
    if (stopAfter >= 0) { QTimer::singleShot(stopAfter, r, [r] { r->cancel(); }); }
    loop.exec();
    QQuickTextureFactory *f = r->textureFactory();
    const QSize size = f ? f->textureSize() : QSize();
    delete f;
    QThread::msleep(20);
    delete r;
    return size;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const QString home = QDir::homePath(), log = home + "/log", script = home + "/look";
    QImage im(40, 20, QImage::Format_RGB32);
    im.fill(Qt::red);
    im.save(home + "/one.png");
    QFile f(script);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("#!/bin/sh\necho \"$*\" >> \"$HOME/log\"\ncase \"$2\" in *slow*) exec sleep 30 ;; *none*) exit 1 ;; *junk*) head -c 90000 /dev/zero ;; *) cat \"$HOME/one.png\" ;; esac\n");
    f.close();
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    qputenv("SYMBIOTE_LOOK", script.toUtf8());

    LookProvider p;
    CHECK(ask(p, "film/1/%2Fhome%2Fa%20%23b.mp4") == QSize(40, 20));
    CHECK(slurp(log) == "film /home/a #b.mp4 40 30\n");
    CHECK(ask(p, "film/1/%2Fhome%2Fa%20%23b.mp4") == QSize(40, 20));
    CHECK(slurp(log).count('\n') == 1);                                 // kept
    CHECK(ask(p, "film/2/%2Fhome%2Fa%20%23b.mp4") == QSize(40, 20));
    CHECK(slurp(log).count('\n') == 2);                                 // changed since
    CHECK(ask(p, "pdf/1/%2Fnone.pdf") == QSize(1, 1));
    CHECK(ask(p, "music/1/%2Fjunk.mp3") == QSize(1, 1));
    const int before = slurp(log).count('\n');
    CHECK(ask(p, "film/1/%2Frun%2Fuser%2F1000%2Fgvfs%2Fphone%2Fa.mp4") == QSize(1, 1));
    CHECK(slurp(log).count('\n') == before);
    QElapsedTimer t;
    t.start();
    CHECK(ask(p, "film/1/%2Fslow.mp4", 300) == QSize(1, 1));
    CHECK(t.elapsed() < 5000);
    std::printf("%d checks, %d failed\n", all, bad);
    return bad ? 1 : 0;
}
