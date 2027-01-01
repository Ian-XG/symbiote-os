// Fonts: what fontconfig says, putting one in, and taking it out.
#include "../src/daily/Fonts.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}
static void yes(bool b, const char *what) { is(b ? "yes" : "no", "yes", what); }

int main(int argc, char **argv)
{
    QTemporaryDir t;
    qputenv("XDG_DATA_HOME", t.path().toUtf8());
    QGuiApplication app(argc, argv);
    const auto l = Fonts::parse("/u/a-Bold.ttf\tAlpha\tBold\t\tFalse\n/u/a.ttf\tAlpha\tRegular\t\tFalse\n/u/a-It.ttf\tAlpha\tItalic\t\tFalse\n/m/z.ttf\tzeta\tBook\t100\tFalse\n"
                                "/u/h.ttf\t.Hidden\tRegular\t\tFalse\n/u/v.ttf\tBeta\t\t\tTrue\n/u/v.ttf\tBeta\tThin\t\tFalse\nnonsense\n", "/m");
    QStringList n; for (const auto &f : l) n << f.family + "(" + f.styles.join(",") + ")" + (f.mono ? "=" : "") + (f.mine ? "*" : "") + QString::number(f.files.size());
    is(n.join(" "), "Alpha(Regular,Italic,Bold)3 Beta(Thin)1 zeta(Book)=*1", "families, with their styles in order");

    QProcess p; p.start("fc-list", {"--format", "%{file}\n"}); p.waitForFinished();
    QString file; for (const QString &f : QString::fromUtf8(p.readAllStandardOutput()).split('\n')) if (f.endsWith(".ttf") && (file.isEmpty() || f < file)) file = f;
    if (file.isEmpty()) { printf("  no font to try with\n"); return 1; }
    Fonts f;
    f.read(); yes(f.count() > 0, "the system has some");
    is(QString::number(f.visit({file, "/etc/passwd"})), "1", "a file with a font, and one without");
    const QString family = f.all().value(0).toMap()["family"].toString(), face = f.all().value(0).toMap()["face"].toString();
    yes(!family.isEmpty(), "its name"); yes(f.has(family), "which the system has"); yes(!f.has("No such, -font:"), "and not one that it has not");
    yes(f.letters(face, {}).size() > 50, "its letters"); yes(Fonts::about(file).size() > 1, "who made it");
    is(f.install({file}), "", "put in"); is(f.install({file}), "", "twice"); is(QString::number(QDir(Fonts::home()).entryList(QDir::Files).size()), "1", "and it is there once");
    yes(!f.install({"/etc/passwd"}).isEmpty(), "what is no font is not put in");
    { QFile o(t.filePath("bad.ttf")); if (o.open(QIODevice::WriteOnly)) o.write("nothing at all"); } is(QString::number(f.visit({t.filePath("bad.ttf")})), "0", "nor is a broken one shown");
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
