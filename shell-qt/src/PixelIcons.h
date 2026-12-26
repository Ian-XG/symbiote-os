#pragma once

#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QQuickImageProvider>
#include <QUrl>

/*
 * Every icon in the shell, on a nine by nine grid.
 *
 * "image://px/<name>/<rrggbbaa>" is one of the drawings below in one colour, one
 * image pixel per cell. QML scales it up by a whole number with smoothing off,
 * so a cell always lands on whole screen pixels.
 *
 * "image://ink/<path>" is an application's own icon reduced to black dots.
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

        QImage out(9, 9, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        const char *map = drawing(name);
        for (int y = 0; y < 9; ++y)
            for (int x = 0; x < 9; ++x)
                if (map[y * 10 + x] == 'X')
                    out.setPixelColor(x, y, ink);
        if (size)
            *size = out.size();
        return out;
    }

private:
    static const char *drawing(const QString &name)
    {
        // Rows are separated by a slash only so they can be read here.
        static const QHash<QString, const char *> maps = {
            {"files",     "........./.XXX...../X...XXXX./X......X./XXXXXXXX./X......X./X......X./XXXXXXXX./........."},
            {"terminal",  "XXXXXXXXX/X.......X/X.X.....X/X..X....X/X...X...X/X..X....X/X.X..XX.X/X.......X/XXXXXXXXX"},
            {"browser",   "..XXXXX../.X..X..X./X..X.X..X/XXXXXXXXX/X..X.X..X/XXXXXXXXX/X..X.X..X/.X..X..X./..XXXXX.."},
            {"settings",  "..X....../XXXXXXXXX/..X....../......X../XXXXXXXXX/......X../...X...../XXXXXXXXX/...X....."},
            {"trash",     "...XXX.../XXXXXXXXX/.X.....X./.X.X.X.X./.X.X.X.X./.X.X.X.X./.X.X.X.X./.X.....X./.XXXXXXX."},
            {"radar",     "..XXXXX../.X.....X./X.......X/X...X...X/X..XXX..X/X...X...X/X.......X/.X.....X./..XXXXX.."},
            {"shield",    "XXXXXXXXX/X.......X/X.......X/X...X...X/X..XXX..X/X...X...X/.X.....X./..X...X../...XXX..."},
            {"bug",       "X.......X/.X.XXX.X./..XXXXX../XXX.X.XXX/..XXXXX../XXX.X.XXX/..XXXXX../.X.XXX.X./X.......X"},
            {"wifi",      "........./.XXXXXXX./X.......X/..XXXXX../.X.....X./...XXX.../........./....X..../........."},
            {"app",       "XXXXXXXXX/X.X.....X/XXXXXXXXX/X.......X/X.......X/X.......X/X.......X/X.......X/XXXXXXXXX"},
            {"power",     "....X..../.XX.X.XX./X...X...X/X...X...X/X.......X/X.......X/X.......X/.X.....X./..XXXXX.."},
            {"install",   "....X..../....X..../....X..../.X..X..X./..X.X.X../...XXX.../X...X...X/X.......X/XXXXXXXXX"},
            {"agent",     "....X..../....X..../...XXX.../..X...X../XXX.X.XXX/..X...X../...XXX.../....X..../....X...."},
            {"volume",    "...X....X/..XX.X..X/XXXX..X.X/X..X..X.X/X..X..X.X/X..X..X.X/XXXX..X.X/..XX.X..X/...X....X"},
            {"mute",      "...X...../..XX...../XXXX.X..X/X..X..X.X/X..X...X./X..X..X.X/XXXX.X..X/..XX...../...X....."},
            {"key",       "........./.XX....../X..X...../X..XXXXXX/X..X..X.X/.XX...X.X/........./........./........."},
            {"database",  "XXXXXXXXX/X.......X/XXXXXXXXX/X.......X/XXXXXXXXX/X.......X/XXXXXXXXX/X.......X/XXXXXXXXX"},
            {"bluetooth", "....XX.../....X.X../.X..X..X./..X.X.X../...XXX.../..X.X.X../.X..X..X./....X.X../....XX..."},
            {"display",   "XXXXXXXXX/X.......X/X.......X/X.......X/X.......X/X.......X/XXXXXXXXX/....X..../..XXXXX.."},
            {"keyboard",  "........./XXXXXXXXX/X.......X/X.X.X.X.X/X.......X/X.XXXXX.X/X.......X/XXXXXXXXX/........."},
            {"lock",      "..XXXXX../..X...X../..X...X../XXXXXXXXX/X.......X/X...X...X/X...X...X/X.......X/XXXXXXXXX"},
            {"pulse",     "........X/........X/.....X..X/.....X..X/..X..X..X/..X..X..X/X.X..X..X/X.X..X..X/X.X..X..X"},
            {"down",      "........./........./X.......X/.X.....X./..X...X../...X.X.../....X..../........./........."},
            {"close",     "X.......X/.X.....X./..X...X../...X.X.../....X..../...X.X.../..X...X../.X.....X./X.......X"},
            {"search",    "..XXX..../.X...X.../X.....X../X.....X../X.....X../.X...X.../..XXX.X../.......X./........X"},
        };
        const auto it = maps.constFind(name);
        return it != maps.constEnd() ? *it : *maps.constFind(QStringLiteral("app"));
    }
};

class InkProvider : public QQuickImageProvider
{
public:
    InkProvider() : QQuickImageProvider(QQuickImageProvider::Image,
                                        QQmlImageProviderBase::ForceAsynchronousImageLoading) {}

    // "<rrggbbaa>/<percent-encoded path>", at sourceSize dots square.
    QImage requestImage(const QString &id, QSize *size, const QSize &wanted) override
    {
        // One output pixel per dot; QML scales by a whole number, as above.
        const int N = wanted.width() > 0 ? qBound(8, wanted.width(), 128) : 32;
        const uint c = id.left(8).toUInt(nullptr, 16);
        const QRgb ink = qPremultiply(qRgba(c >> 24, (c >> 16) & 255, (c >> 8) & 255, c & 255));
        const QString path = QUrl::fromPercentEncoding(id.mid(9).toUtf8());

        QImageReader reader(path);
        const QSize natural = reader.size();
        if (natural.isValid())
            reader.setScaledSize(natural.scaled(N, N, Qt::KeepAspectRatio));
        QImage src = reader.read();
        if (src.isNull())
            return {};                      // AppIcon falls back to a drawing
        src = src.scaled(N, N, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                 .convertToFormat(QImage::Format_ARGB32);

        /* Stretch the tones to the full range first. A pale logo would
           otherwise print as three dots and a dark one as a solid tile. */
        int lo = 255, hi = 0;
        for (int y = 0; y < src.height(); ++y)
            for (int x = 0; x < src.width(); ++x) {
                const QRgb p = src.pixel(x, y);
                if (qAlpha(p) < 128)
                    continue;
                lo = qMin(lo, qGray(p));
                hi = qMax(hi, qGray(p));
            }
        const bool flat = hi - lo < 24;     // one tone: it is a silhouette

        static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        QImage out(N, N, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        int dots = 0;
        const int ox = (N - src.width()) / 2, oy = (N - src.height()) / 2;
        for (int y = 0; y < src.height(); ++y)
            for (int x = 0; x < src.width(); ++x) {
                const QRgb p = src.pixel(x, y);
                if (qAlpha(p) < 128)
                    continue;
                const int g = flat ? 0 : (qGray(p) - lo) * 255 / (hi - lo);
                if (g < bayer[y & 3][x & 3] * 14 + 24) {
                    out.setPixel(ox + x, oy + y, ink);
                    ++dots;
                }
            }
        /* Too pale or too thin to read as anything: the drawing says more.
           One empty dot rather than no image, which Qt logs as a failure. */
        if (dots * 12 < N * N) {
            out = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
            out.fill(Qt::transparent);
        }
        if (size)
            *size = out.size();
        return out;
    }
};
