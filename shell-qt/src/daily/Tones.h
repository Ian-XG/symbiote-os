#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QStringList>
#include <QtEndian>
#include <QtMath>

/* The sounds of the clock, worked out here rather than carried as recordings.
 *
 * Each is a bar of a few notes that can be played end to end for as long as
 * nobody answers. They begin softly: the first thing heard in the morning
 * should not be a shock. */
namespace Tones {

inline QStringList names()
{
    return {QStringLiteral("Glass"), QStringLiteral("Signal"), QStringLiteral("Pulse"), QStringLiteral("Dawn")};
}

/** One bar, as a whole .wav: one channel, 16 bits, 44100 a second. */
inline QByteArray wav(const QString &name)
{
    constexpr int RATE = 44100;
    struct Note { double at, hz, loud, fade; };
    QList<Note> notes;
    double seconds = 2.4;
    bool square = false;
    if (name == QLatin1String("Signal")) {
        for (int i = 0; i < 4; ++i)
            notes << Note{i * 0.16, i % 2 ? 1318.5 : 1046.5, 0.55, 16};
        seconds = 1.6;
        square = true;
    } else if (name == QLatin1String("Pulse")) {
        for (const double t : {0.0, 0.22, 0.9, 1.12})
            notes << Note{t, 196.0, 0.62, 7} << Note{t, 392.0, 0.2, 12};
        seconds = 1.8;
    } else if (name == QLatin1String("Dawn")) {
        const double up[] = {293.7, 370.0, 440.0, 587.3, 740.0, 880.0};
        for (int i = 0; i < 6; ++i)
            notes << Note{i * 0.42, up[i], 0.34, 1.7};
        seconds = 4.2;
    } else {                                    // Glass
        for (const auto &[t, hz] : {std::pair{0.0, 1567.98}, {0.18, 2093.0}, {0.36, 2637.0}, {1.1, 2093.0}})
            notes << Note{t, hz, 0.26, 4.2} << Note{t, hz * 2.756, 0.07, 9};
    }

    const int n = int(seconds * RATE);
    QByteArray out(44 + n * 2, '\0');
    char *d = out.data();
    const auto put32 = [d](int at, quint32 v) { qToLittleEndian(v, d + at); };
    const auto put16 = [d](int at, quint16 v) { qToLittleEndian(v, d + at); };
    memcpy(d, "RIFF", 4); put32(4, quint32(36 + n * 2)); memcpy(d + 8, "WAVEfmt ", 8); put32(16, 16);
    put16(20, 1); put16(22, 1); put32(24, RATE); put32(28, RATE * 2); put16(32, 2); put16(34, 16);
    memcpy(d + 36, "data", 4); put32(40, quint32(n * 2));
    for (int i = 0; i < n; ++i) {
        const double t = double(i) / RATE;
        double v = 0;
        for (const Note &o : std::as_const(notes)) {
            const double s = t - o.at;
            if (s < 0)
                continue;
            double w = std::sin(2 * M_PI * o.hz * s);
            if (square)                         // the first few of its overtones, so that it does not alias
                w = (w + std::sin(6 * M_PI * o.hz * s) / 3 + std::sin(10 * M_PI * o.hz * s) / 5) * 0.8;
            v += w * o.loud * qMin(1.0, s * 220) * std::exp(-o.fade * s);
        }
        v *= qMin(1.0, (seconds - t) * 60);     // nothing is cut off at the seam
        put16(44 + i * 2, quint16(qint16(qBound(-1.0, v, 1.0) * 30000)));
    }
    return out;
}

/** Kept in memory until the session ends. */
inline QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/symbiote/tones/");
}

/** A note from one speaker and not the other, to find out which is which. */
inline QString side(bool right)
{
    const QString path = folder() + (right ? QStringLiteral("right.wav") : QStringLiteral("left.wav"));
    if (QFile::exists(path))
        return path;
    QByteArray one = wav(QStringLiteral("Dawn")), two = one.left(44);
    const qsizetype bytes = qMin<qsizetype>(one.size() - 44, 44100 * 2 * 2);
    for (qsizetype i = 44; i < 44 + bytes; i += 2)
        two += right ? QByteArray(2, '\0') + one.mid(i, 2) : one.mid(i, 2) + QByteArray(2, '\0');
    char *d = two.data();
    qToLittleEndian(quint32(two.size() - 8), d + 4);
    qToLittleEndian(quint16(2), d + 22);
    qToLittleEndian(quint32(44100 * 4), d + 28);
    qToLittleEndian(quint16(4), d + 32);
    qToLittleEndian(quint32(two.size() - 44), d + 40);
    QDir().mkpath(folder());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(two);
    return path;
}

/** A file to give to a player. Kept in memory until the session ends. */
inline QString file(const QString &name)
{
    const QString known = names().contains(name) ? name : names().first();
    const QString path = folder() + known + QStringLiteral(".wav");
    if (!QFile::exists(path)) {
        QDir().mkpath(folder());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(wav(known));
    }
    return path;
}

} // namespace Tones
