#pragma once

#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QQuickImageProvider>
#include <QUrl>

/*
 * Every icon in the shell, on a eleven by eleven grid.
 *
 * "image://px/<name>/<rrggbbaa>" is one of the drawings below in one colour, one
 * image pixel per cell. QML scales it up by a whole number with smoothing off,
 * so a cell always lands on whole screen pixels.
 *
 * "image://art/<path>" is an application's own icon, in its own colours.
 * Programs bring logos in every colour there is; on a white screen where
 * everything else is black, one orange fox is all anybody sees. Dithered to one
 * ink the fox is still a fox.
 *
 * The drawings are text so that changing one is changing a character here.
 */
class PixelProvider : public QQuickImageProvider
{
public:
    PixelProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QString name = id.section(QLatin1Char('/'), 0, 0);
        const quint32 rgba = id.section(QLatin1Char('/'), 1, 1).toUInt(nullptr, 16);
        const QColor ink(int(rgba >> 24), int(rgba >> 16 & 255), int(rgba >> 8 & 255), int(rgba & 255));

        QImage out(11, 11, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        const char *map = drawing(name);
        for (int y = 0; y < 11; ++y)
            for (int x = 0; x < 11; ++x)
                if (map[y * 12 + x] == 'X')
                    out.setPixelColor(x, y, ink);
        if (size)
            *size = out.size();
        return out;
    }

private:
    static const char *drawing(const QString &name)
    {
        /* Eleven, because odd means a middle to be symmetrical about, and
           twice eleven is the size the bars use. All of them reach the edge
           of the grid in at least one direction, so none looks smaller than
           its neighbour. The slashes only separate the rows. */
        static const QHash<QString, const char *> maps = {
            {"files",
             ".........../"
             ".XXXX....../"
             "X....X...../"
             "X.....XXXX./"
             "X.........X/"
             "XXXXXXXXXXX/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             ".XXXXXXXXX./"
             "..........."},
            {"terminal",
             ".........../"
             ".XXXXXXXXX./"
             "X.........X/"
             "X.X.......X/"
             "X..X......X/"
             "X...X.....X/"
             "X..X......X/"
             "X.X..XXXX.X/"
             "X.........X/"
             ".XXXXXXXXX./"
             "..........."},
            {"browser",
             "...XXXXX.../"
             ".XX.X.X.XX./"
             ".X..X.X..X./"
             "X..X...X..X/"
             "X..X...X..X/"
             "XXXXXXXXXXX/"
             "X..X...X..X/"
             "X..X...X..X/"
             ".X..X.X..X./"
             ".XX.X.X.XX./"
             "...XXXXX..."},
            {"settings",
             "..XXX....../"
             "XXX.XXXXXXX/"
             "..XXX....../"
             ".........../"
             "......XXX../"
             "XXXXXXX.XXX/"
             "......XXX../"
             ".........../"
             "...XXX...../"
             "XXXX.XXXXXX/"
             "...XXX....."},
            {"trash",
             "....XXX..../"
             "XXXXXXXXXXX/"
             ".........../"
             ".XXXXXXXXX./"
             ".X.......X./"
             ".X.X.X.X.X./"
             ".X.X.X.X.X./"
             ".X.X.X.X.X./"
             ".X.X.X.X.X./"
             ".X.......X./"
             "..XXXXXXX.."},
            {"radar",
             "...XXXXX.../"
             ".XX.....XX./"
             ".X..XXX..X./"
             "X..X...X..X/"
             "X.X..X..X.X/"
             "X.X.XXX.X.X/"
             "X.X..X..X.X/"
             "X..X...X..X/"
             ".X..XXX..X./"
             ".XX.....XX./"
             "...XXXXX..."},
            {"shield",
             "XXXXXXXXXXX/"
             "X....XXXXXX/"
             "X....XXXXXX/"
             "X....XXXXXX/"
             "X....XXXXXX/"
             "XXXXXX....X/"
             "XXXXXX....X/"
             ".XXXXX...X./"
             "..XXXX..X../"
             "...XXX.X.../"
             ".....X....."},
            {"bug",
             "..X.....X../"
             "...X...X.../"
             "X...XXX...X/"
             ".X.XXXXX.X./"
             "..XXXXXXX../"
             "..XXX.XXX../"
             "XXXXX.XXXXX/"
             "..XXX.XXX../"
             "..XXX.XXX../"
             ".X.XX.XX.X./"
             "X...XXX...X"},
            {"wifi",
             ".........../"
             "...XXXXX.../"
             ".XX.....XX./"
             "X.........X/"
             "...XXXXX.../"
             "..X.....X../"
             ".........../"
             ".....X...../"
             "....XXX..../"
             ".....X...../"
             "..........."},
            {"headphones",
             ".........../"
             "...XXXXX.../"
             "..X.....X../"
             ".X.......X./"
             ".X.......X./"
             ".X.......X./"
             "XXX.....XXX/"
             "X.X.....X.X/"
             "X.X.....X.X/"
             "XXX.....XXX/"
             "..........."},
            {"mouse",
             "...XXXXX.../"
             "..X..X..X../"
             "..X..X..X../"
             "..X..X..X../"
             "..XXXXXXX../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "...XXXXX..."},
            {"gamepad",
             ".........../"
             ".........../"
             "..XX...XX../"
             ".X..XXX..X./"
             ".X.X...X.X./"
             "X.XXX.X.X.X/"
             "X..X...X..X/"
             "X...XXX...X/"
             "X..X...X..X/"
             ".XX.....XX./"
             "..........."},
            // The Wi-Fi mark with less of it lit: see SignalIcon.qml.
            {"wifi-1",
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             ".....X...../"
             "....XXX..../"
             ".....X...../"
             "..........."},
            {"wifi-2",
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             "...XXXXX.../"
             "..X.....X../"
             ".........../"
             ".....X...../"
             "....XXX..../"
             ".....X...../"
             "..........."},
            {"wired",
             "....XXX..../"
             "....X.X..../"
             "....XXX..../"
             ".....X...../"
             ".XXXXXXXXX./"
             ".X...X...X./"
             ".X...X...X./"
             "XXX.XXX.XXX/"
             "X.X.X.X.X.X/"
             "XXX.XXX.XXX/"
             "..........."},
            {"app",
             ".........../"
             ".XXXXXXXXX./"
             "X.X.X.....X/"
             "XXXXXXXXXXX/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             ".XXXXXXXXX./"
             "..........."},
            {"taskbar",
             ".........../"
             ".XXXXXXXXX./"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             "XXXXXXXXXXX/"
             "X.XX.XX.X.X/"
             "X.XX.XX.X.X/"
             ".XXXXXXXXX./"
             "..........."},
            {"power",
             ".....X...../"
             ".....X...../"
             "..XX.X.XX../"
             ".X...X...X./"
             "X....X....X/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             ".X.......X./"
             "..XX...XX../"
             "....XXX...."},
            {"install",
             ".....X...../"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             "..X..X..X../"
             "...X.X.X.../"
             "....XXX..../"
             "X....X....X/"
             "X.........X/"
             "X.........X/"
             "XXXXXXXXXXX"},
            {"agent",
             "...X.X.X.../"
             ".XXXXXXXXX./"
             ".X.......X./"
             "XX.XXXXX.XX/"
             ".X.X...X.X./"
             "XX.X...X.XX/"
             ".X.X...X.X./"
             "XX.XXXXX.XX/"
             ".X.......X./"
             ".XXXXXXXXX./"
             "...X.X.X..."},
            {"info",
             "...XXXXX.../"
             ".XX.....XX./"
             ".X...X...X./"
             "X.........X/"
             "X...XX....X/"
             "X....X....X/"
             "X....X....X/"
             "X...XXX...X/"
             ".X.......X./"
             ".XX.....XX./"
             "...XXXXX..."},
            {"drop",
             "..X......../"
             ".XXX...X.../"
             "X.X.X..X.../"
             "..X....X.../"
             "..X....X.../"
             "..X....X.../"
             "..X....X.../"
             "..X....X.../"
             "..X..X.X.X./"
             "..X...XXX../"
             ".......X..."},
            {"phone",
             "..XXXXXXX../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..XXXXXXX../"
             "..XXX.XXX../"
             "..XXXXXXX.."},
            {"moon",
             "....XXX..../"
             "..XX.XX..../"
             ".X..XX...../"
             ".X.XX....../"
             "X..XX....../"
             "X..XX....../"
             "X...XX....X/"
             ".X...XX..XX/"
             ".X....XXXX./"
             "..XX....XX./"
             "....XXXX..."},
            {"volume",
             ".........../"
             "....X...X../"
             "...XX....X./"
             "XXXXX.X...X/"
             "X...X..X..X/"
             "X...X..X..X/"
             "X...X..X..X/"
             "XXXXX.X...X/"
             "...XX....X./"
             "....X...X../"
             "..........."},
            {"mute",
             ".........../"
             "....X....../"
             "...XX....../"
             "XXXXX.X...X/"
             "X...X..X.X./"
             "X...X...X../"
             "X...X..X.X./"
             "XXXXX.X...X/"
             "...XX....../"
             "....X....../"
             "..........."},
            {"key",
             ".........../"
             ".........../"
             "..XXX....../"
             ".X...X...../"
             "X.....X..../"
             "X.....XXXXX/"
             "X.....X.X.X/"
             ".X...X..X.X/"
             "..XXX....../"
             ".........../"
             "..........."},
            {"shortcut",
             ".XX.....XX./"
             "X..X...X..X/"
             "X..X...X..X/"
             ".XXXXXXXXX./"
             "...X...X.../"
             "...X...X.../"
             "...X...X.../"
             ".XXXXXXXXX./"
             "X..X...X..X/"
             "X..X...X..X/"
             ".XX.....XX."},
            {"database",
             "..XXXXXXX../"
             ".X.......X./"
             ".XXXXXXXXX./"
             ".X.......X./"
             ".X.......X./"
             ".XXXXXXXXX./"
             ".X.......X./"
             ".X.......X./"
             ".XXXXXXXXX./"
             ".X.......X./"
             "..XXXXXXX.."},
            {"bluetooth",
             ".....XX..../"
             ".....X.X.../"
             "..X..X..X../"
             "...X.X.X.../"
             "....XXX..../"
             ".....X...../"
             "....XXX..../"
             "...X.X.X.../"
             "..X..X..X../"
             ".....X.X.../"
             ".....XX...."},
            {"display",
             ".XXXXXXXXX./"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             "X.........X/"
             ".XXXXXXXXX./"
             ".....X...../"
             ".....X...../"
             "..XXXXXXX.."},
            {"keyboard",
             ".........../"
             ".XXXXXXXXX./"
             "X.........X/"
             "X.X.X.X.X.X/"
             "X.........X/"
             "X.X.X.X.X.X/"
             "X.........X/"
             "X..XXXXX..X/"
             "X.........X/"
             ".XXXXXXXXX./"
             "..........."},
            {"lock",
             "...XXXXX.../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             ".XXXXXXXXX./"
             ".X.......X./"
             ".X...X...X./"
             ".X...X...X./"
             ".X...X...X./"
             ".X.......X./"
             ".XXXXXXXXX."},
            {"pulse",
             ".........../"
             "....X....../"
             "....X....../"
             "...X.X...../"
             "...X.X..X../"
             "XXXX.X.X.XX/"
             ".....X.X.../"
             ".....X.X.../"
             "......X..../"
             "......X..../"
             "..........."},
            {"down",
             ".........../"
             ".........../"
             ".........../"
             "..X.....X../"
             "...X...X.../"
             "....X.X..../"
             ".....X...../"
             ".........../"
             ".........../"
             ".........../"
             "..........."},
            {"home",
             ".....X...../"
             "....X.X..../"
             "...X...X.../"
             "..X.....X../"
             ".X.......X./"
             "X.........X/"
             ".X.......X./"
             ".X..XXX..X./"
             ".X..X.X..X./"
             ".X..X.X..X./"
             ".XXXXXXXXX."},
            {"doc",
             ".XXXXXX..../"
             ".X....XX.../"
             ".X....X.X../"
             ".X....XXXX./"
             ".X.......X./"
             ".X.XXXXX.X./"
             ".X.......X./"
             ".X.XXXXX.X./"
             ".X.......X./"
             ".X.......X./"
             ".XXXXXXXXX."},
            {"picture",
             ".........../"
             "XXXXXXXXXXX/"
             "X.........X/"
             "X.......X.X/"
             "X..X......X/"
             "X.X.X...X.X/"
             "XX...X.X.XX/"
             "X.....X...X/"
             "X.........X/"
             "XXXXXXXXXXX/"
             "..........."},
            {"film",
             "XXXXXXXXXXX/"
             "X.X.....X.X/"
             "XXX.....XXX/"
             "X.X.X...X.X/"
             "XXX.XX..XXX/"
             "X.X.XXX.X.X/"
             "XXX.XX..XXX/"
             "X.X.X...X.X/"
             "XXX.....XXX/"
             "X.X.....X.X/"
             "XXXXXXXXXXX"},
            {"music",
             "...XXXXXXXX/"
             "...X......X/"
             "...XXXXXXXX/"
             "...X......X/"
             "...X......X/"
             "...X......X/"
             "...X......X/"
             ".XXX...XXXX/"
             "X..X..X...X/"
             "X..X..X...X/"
             ".XX....XXX."},
            {"archive",
             "XXXXXXXXXXX/"
             "X.........X/"
             "XXXXXXXXXXX/"
             ".X...X...X./"
             ".X....X..X./"
             ".X...X...X./"
             ".X....X..X./"
             ".X..XXX..X./"
             ".X..X.X..X./"
             ".X..XXX..X./"
             ".XXXXXXXXX."},
            {"code",
             ".........../"
             ".......X.../"
             "...X...X.../"
             "..X...X.X../"
             ".X....X..X./"
             "X.....X...X/"
             ".X...X...X./"
             "..X..X..X../"
             "...XX..X.../"
             "....X....../"
             "..........."},
            {"drive",
             ".........../"
             ".........../"
             "..XXXXXXX../"
             ".X.......X./"
             "X.........X/"
             "XXXXXXXXXXX/"
             "X.........X/"
             "X.XX....X.X/"
             "X.........X/"
             "XXXXXXXXXXX/"
             "..........."},
            {"usb",
             "...XXXXX.../"
             "...X...X.../"
             "...X.X.X.../"
             "...X...X.../"
             "..XXXXXXX../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..X.....X../"
             "..XXXXXXX.."},
            {"eject",
             ".........../"
             ".....X...../"
             "....X.X..../"
             "...X...X.../"
             "..X.....X../"
             ".X.......X./"
             "XXXXXXXXXXX/"
             ".........../"
             "XXXXXXXXXXX/"
             "XXXXXXXXXXX/"
             "..........."},
            {"left",
             ".........../"
             ".....X...../"
             "....X....../"
             "...X......./"
             "..X......../"
             ".XXXXXXXXX./"
             "..X......../"
             "...X......./"
             "....X....../"
             ".....X...../"
             "..........."},
            {"right",
             ".........../"
             ".....X...../"
             "......X..../"
             ".......X.../"
             "........X../"
             ".XXXXXXXXX./"
             "........X../"
             ".......X.../"
             "......X..../"
             ".....X...../"
             "..........."},
            {"below",
             ".........../"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             ".X...X...X./"
             "..X..X..X../"
             "...X.X.X.../"
             "....XXX..../"
             ".....X...../"
             ".........../"
             "..........."},
            {"download",
             ".....X...../"
             ".....X...../"
             ".....X...../"
             "..X..X..X../"
             "...X.X.X.../"
             "....XXX..../"
             ".....X...../"
             ".X.......X./"
             ".X.......X./"
             ".X.......X./"
             ".XXXXXXXXX."},
            {"up",
             ".........../"
             ".....X...../"
             "....XXX..../"
             "...X.X.X.../"
             "..X..X..X../"
             ".X...X...X./"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             "..........."},
            {"grid",
             ".........../"
             ".XXXX.XXXX./"
             ".X..X.X..X./"
             ".X..X.X..X./"
             ".XXXX.XXXX./"
             ".........../"
             ".XXXX.XXXX./"
             ".X..X.X..X./"
             ".X..X.X..X./"
             ".XXXX.XXXX./"
             "..........."},
            {"rows",
             ".........../"
             "XX.XXXXXXXX/"
             ".........../"
             ".........../"
             "XX.XXXXXXXX/"
             ".........../"
             ".........../"
             "XX.XXXXXXXX/"
             ".........../"
             ".........../"
             "..........."},
            {"more",
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             ".XX.XX.XX../"
             ".XX.XX.XX../"
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             "..........."},
            {"plus",
             ".........../"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             ".XXXXXXXXX./"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             ".....X...../"
             "..........."},
            {"edit",
             "........XX./"
             ".......X..X/"
             "......X.X.X/"
             ".....X...X./"
             "....X...X../"
             "...X...X.../"
             "..X...X..../"
             ".XX..X...../"
             ".X.XX....../"
             "XXX......../"
             "..........."},
            {"calc",
             ".XXXXXXXXX./"
             ".X.......X./"
             ".X.XXXXX.X./"
             ".X.XXXXX.X./"
             ".X.......X./"
             ".X.X.X.X.X./"
             ".X.......X./"
             ".X.X.X.X.X./"
             ".X.......X./"
             ".X.X.XXX.X./"
             ".XXXXXXXXX."},
            {"scan",
             "XXX.....XXX/"
             "X.........X/"
             "X...XXX...X/"
             "...X...X.../"
             "..X..X..X../"
             "..X.XXX.X../"
             "..X..X..X../"
             "...X...X.../"
             "X...XXX...X/"
             "X.........X/"
             "XXX.....XXX"},
            {"save",
             "XXXXXXXXXX./"
             "X..X...X.XX/"
             "X..X...X..X/"
             "X..XXXXX..X/"
             "X.........X/"
             "X.........X/"
             "X.XXXXXXX.X/"
             "X.X.....X.X/"
             "X.X.....X.X/"
             "X.X.....X.X/"
             "XXXXXXXXXXX"},
            {"swap",
             ".........../"
             "...X......./"
             "..XXX....../"
             ".X.X.X...../"
             "...X...X.../"
             "...X...X.../"
             "...X...X.../"
             ".....X.X.X./"
             "......XXX../"
             ".......X.../"
             "..........."},
            {"copy",
             "XXXXXXX..../"
             "X.....X..../"
             "X.....X..../"
             "X..XXXXXXXX/"
             "X..X......X/"
             "X..X......X/"
             "XXXX......X/"
             "...X......X/"
             "...X......X/"
             "...X......X/"
             "...XXXXXXXX"},
            {"undo",
             ".........../"
             "...X......./"
             "..X......../"
             ".XXXXXXX.../"
             "..X.....X../"
             "...X.....X./"
             ".........X./"
             ".........X./"
             "........X../"
             "...XXXXX.../"
             "..........."},
            {"turn",
             ".......X.../"
             ".......XX../"
             "..XXXXXXXX./"
             ".X.....XX../"
             "X......X.../"
             "X........../"
             "X.........X/"
             "X.........X/"
             ".X.......X./"
             "..XXXXXXX../"
             "..........."},
            {"minus",
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             ".XXXXXXXXX./"
             ".........../"
             ".........../"
             ".........../"
             ".........../"
             "..........."},
            {"stop",
             ".........../"
             ".........../"
             "..XXXXXXX../"
             "..XXXXXXX../"
             "..XXXXXXX../"
             "..XXXXXXX../"
             "..XXXXXXX../"
             "..XXXXXXX../"
             "..XXXXXXX../"
             ".........../"
             "..........."},
            {"close",
             ".........../"
             ".X.......X./"
             "..X.....X../"
             "...X...X.../"
             "....X.X..../"
             ".....X...../"
             "....X.X..../"
             "...X...X.../"
             "..X.....X../"
             ".X.......X./"
             "..........."},
            {"search",
             "..XXXX...../"
             ".X....X..../"
             "X......X.../"
             "X......X.../"
             "X......X.../"
             "X......X.../"
             ".X....X..../"
             "..XXXX.X.../"
             "........X../"
             ".........X./"
             "..........X"},
        };
        const auto it = maps.constFind(name);
        return it != maps.constEnd() ? *it : *maps.constFind(QStringLiteral("app"));
    }
};

/* Other people's icons, in their own colours.
 *
 * "<0|1>/<percent-encoded path>". With a 1 it is going on black: an icon that is
 * mostly black itself (hashcat's cat, for one) gets a thin pale edge there, as
 * a sticker has, or it would be a hole in the shape of a cat. */
class ArtProvider : public QQuickImageProvider
{
public:
    ArtProvider() : QQuickImageProvider(QQuickImageProvider::Image,
                                        QQmlImageProviderBase::ForceAsynchronousImageLoading) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &wanted) override
    {
        const int N = wanted.width() > 0 ? qBound(8, wanted.width(), 512) : 64;
        const QString path = QUrl::fromPercentEncoding(id.mid(2).toUtf8());

        QImageReader reader(path);
        // Only a drawing is told the size; a photograph is better shrunk below.
        const QSize natural = reader.size();
        if (natural.isValid() && path.endsWith(QLatin1String(".svg")))
            reader.setScaledSize(natural.scaled(N, N, Qt::KeepAspectRatio));
        QImage src = reader.read();
        if (src.isNull())
            return {};                      // AppIcon falls back to a drawing
        const bool black = id.startsWith(QLatin1Char('1'));
        const int edge = black ? qMax(1, N / 26) : 0;
        src = src.scaled(N - 2 * edge, N - 2 * edge, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                 .convertToFormat(QImage::Format_ARGB32_Premultiplied);

        qint64 light = 0, solid = 0;
        for (int y = 0; y < src.height(); ++y) {
            const QRgb *row = reinterpret_cast<const QRgb *>(src.constScanLine(y));
            for (int x = 0; x < src.width(); ++x)
                if (qAlpha(row[x]) > 127) {
                    light += qGray(qUnpremultiply(row[x]));
                    ++solid;
                }
        }

        QImage out(N, N, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        QPainter p(&out);
        const QPoint at((N - src.width()) / 2, (N - src.height()) / 2);
        if (black && solid && light / solid < 96) {
            QImage pale = src;
            QPainter q(&pale);
            q.setCompositionMode(QPainter::CompositionMode_SourceIn);
            q.fillRect(pale.rect(), QColor(235, 235, 235));
            q.end();
            for (int dy = -edge; dy <= edge; ++dy)
                for (int dx = -edge; dx <= edge; ++dx)
                    if (dx * dx + dy * dy <= edge * edge + 1)
                        p.drawImage(at + QPoint(dx, dy), pale);
        }
        p.drawImage(at, src);
        p.end();
        if (size)
            *size = out.size();
        return out;
    }
};
