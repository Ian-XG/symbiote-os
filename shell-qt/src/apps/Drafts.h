#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QString>
#include <QVariantList>

#include <functional>

/* What is kept aside while somebody works, for when it ends badly.
 *
 * A draft belongs to the window that writes it and has the name
 *
 *     KEY-PID.STARTED.ending
 *
 * where KEY is a digest of the file's path, or "untitled". Two windows never
 * write over each other, and a draft whose window is gone is one that somebody
 * may want back. Beside it, in KEY-PID.STARTED.ending.of, are the app and the path
 * it came from, for the desktop to say what it found. */
namespace Drafts {

inline QString folder()
{
    return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state"))
           + QStringLiteral("/symbiote/drafts/");
}

/** When a process began, which with its number names it; nothing if there is none. */
inline QByteArray started(qint64 pid)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (pid <= 0 || !f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray all = f.readAll();
    // The second field is a name, which may have anything in it.
    return all.mid(all.lastIndexOf(')') + 2).split(' ').value(19);
}

inline QString key(const QString &path)
{
    return path.isEmpty() ? QStringLiteral("untitled")
        : QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
}

/** Where this window keeps what it has of `path`. */
inline QString mine(const QString &path, const QString &ending)
{
    static const QString who = QStringLiteral("-%1.%2").arg(QCoreApplication::applicationPid())
                                   .arg(QString::fromLatin1(started(QCoreApplication::applicationPid())));
    return folder() + key(path) + who + ending;
}

/** Is the window that wrote it still there? */
inline bool held(const QString &file)
{
    const QStringList who = QFileInfo(file).fileName().section(u'-', 1).split(u'.');
    const QByteArray since = started(who.value(0).toLongLong());
    return !since.isEmpty() && since == who.value(1).toLatin1();
}

/** The ones of `path` that nobody holds, the newest first. */
inline QStringList left(const QString &path, const QString &ending)
{
    QStringList out;
    const QString k = key(path);
    for (const QFileInfo &f : QDir(folder()).entryInfoList({k + QStringLiteral("*") + ending}, QDir::Files, QDir::Time)) {
        const QString n = f.fileName();
        // Written before a draft had an owner in its name: KEY.ending.
        const bool ours = n == k + ending || n.startsWith(k + u'-');
        if (ours && !n.endsWith(QLatin1String(".of")) && (!ending.isEmpty() || n.section(u'-', 1).count(u'.') < 2) && !held(f.filePath()))
            out.append(f.filePath());
    }
    return out;
}

inline void drop(const QString &file)
{
    if (file.isEmpty())
        return;
    QFile::remove(file);
    QFile::remove(file + QStringLiteral(".of"));
}

inline bool keep(const QString &file, const QByteArray &bytes, const QString &app, const QString &path)
{
    QDir().mkpath(folder());
    // It may hold what the file it came from was careful to hide.
    QFile::setPermissions(folder(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const auto put = [](const QString &to, const QByteArray &b) {
        QSaveFile f(to);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        return f.write(b) == b.size() && f.commit();
    };
    if (!put(file, bytes))
        return false;
    if (!QFile::exists(file + QStringLiteral(".of")))
        put(file + QStringLiteral(".of"), app.toUtf8() + '\n' + path.toUtf8());
    return true;
}

/** Everything that was left behind: { file, app, path, when }, the newest first. */
inline QVariantList all()
{
    QVariantList out;
    for (const QFileInfo &f : QDir(folder()).entryInfoList({QStringLiteral("*.of")}, QDir::Files, QDir::Time)) {
        const QString file = f.filePath().chopped(3);
        if (held(file))
            continue;
        QFile of(f.filePath());
        if (!QFile::exists(file) || !of.open(QIODevice::ReadOnly)) {
            QFile::remove(f.filePath());
            continue;
        }
        const QByteArray said = of.readAll();
        const qsizetype nl = said.indexOf('\n');
        if (nl > 0)
            out.append(QVariantMap{{"file", file}, {"app", QString::fromUtf8(said.left(nl))},
                                   {"path", QString::fromUtf8(said.mid(nl + 1))},
                                   {"when", QFileInfo(file).lastModified()}});
    }
    return out;
}

/** What each window does when it is told that this is the end. */
inline QHash<const void *, std::function<void()>> &endings()
{
    static QHash<const void *, std::function<void()>> all;
    return all;
}

} // namespace Drafts
