#pragma once

#include "Above.h"
#include "Awake.h"
#include "LiveMedium.h"
#include "PowerActions.h"
#include "ToplevelManager.h"
#include "apps/Drafts.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QSet>
#include <QTimer>

#include <csignal>
#include <unistd.h>

/* Logging out, restarting and shutting down, without taking anybody's work.
 *
 * Every window is asked to close, the way its own cross does, and one with
 * something not saved says so in its own words. Only when they are all gone
 * does the session end. Whoever does not want to wait can say that, and then
 * our own programs are still told first, and keep a draft. */
class Leaving : public QObject
{
    Q_OBJECT
    /** "off", "restart", "out", or nothing. */
    Q_PROPERTY(QString how READ how NOTIFY changed)

public:
    Leaving(ToplevelManager *windows, PowerActions *power, Above *above, LiveMedium *medium, QObject *parent = nullptr)
        : QObject(parent), m_windows(windows), m_power(power), m_above(above), m_medium(medium)
    {
        // The button on the machine asks too, for as long as there is somebody here to ask.
        m_button.hold(QStringLiteral("The power button opens the session menu"), QStringLiteral("handle-power-key"));
        m_look.setInterval(120);
        connect(&m_look, &QTimer::timeout, this, &Leaving::look);
        connect(above, &Above::answered, this, [this](const QString &id, int which) {
            if (id == QLatin1String("drafts") && which == 1)
                bringBack();
            if (id == QLatin1String("keep") && which == 1)
                m_medium->openSetup();
            if (id == QLatin1String("losing") && which == 1)
                QProcess::startDetached(QStringLiteral("symbiote-app"), {QStringLiteral("files")});
            if (m_how.isEmpty() || (id != QLatin1String("leaving") && id != QLatin1String("losing")))
                return;
            if (id == QLatin1String("losing")) which == 2 ? end() : stay();
            else if (which == 1 && m_going) end();
            else if (which == 1) close();
            else stay();
        });
    }

    QString how() const { return m_how; }

    Q_INVOKABLE void begin(const QString &how)
    {
        if (!m_how.isEmpty())
            stay();
        m_how = how;
        m_going = m_said = false;
        emit changed();
        if (how != QLatin1String("out")) {
            const QString busy = held();
            if (!busy.isEmpty()) {
                m_how.clear();
                emit changed();
                emit refused(busy);
                return;
            }
        }
        const QStringList running = inTerminals();
        if (running.isEmpty() || !m_above->available())
            return close();
        m_above->ask(QStringLiteral("leaving"),
                     running.size() == 1 ? QStringLiteral("%1 is still running in a terminal, and would be stopped.").arg(running[0])
                                         : QStringLiteral("Still running in terminals, and would be stopped: %1.").arg(running.mid(0, 4).join(QStringLiteral(", "))),
                     {QStringLiteral("Cancel"), verb()});
    }
    Q_INVOKABLE void stay()
    {
        m_look.stop();
        m_above->withdraw(QStringLiteral("leaving"));
        m_above->withdraw(QStringLiteral("losing"));
        m_how.clear();
        emit changed();
    }
    /** The button on the machine was pressed. True: open the session menu. */
    Q_INVOKABLE bool pressed()
    {
        if (mine([](int pid) { return read(QStringLiteral("/proc/%1/comm").arg(pid)).trimmed() == "gtklock"; }).isEmpty())
            return true;
        // Behind the lock there is nobody to ask. What is not saved is kept, unless
        // this session keeps nothing; holding the button still turns it off.
        if (inTerminals().isEmpty() && (!m_medium->live() || m_medium->persistent())) {
            m_how = QStringLiteral("off");
            end();
        }
        return false;
    }

    /** Say what was not saved the last time, if anything was not. */
    Q_INVOKABLE void offer()
    {
        if (!m_above->available())
            return;
        if (m_medium->canOffer())
            m_above->ask(QStringLiteral("keep"),
                         QStringLiteral("Nothing you do here is kept after a restart. The stick has %1 free, and can keep it.").arg(m_medium->freeHuman()),
                         {QStringLiteral("Not now"), QStringLiteral("Keep my files…")});
        const QVariantList all = Drafts::all();
        if (all.isEmpty())
            return;
        const QString path = all[0].toMap().value(QStringLiteral("path")).toString();
        const QString name = path.isEmpty() ? QStringLiteral("Something without a name") : u'“' + QFileInfo(path).fileName() + u'”';
        m_above->ask(QStringLiteral("drafts"),
                     all.size() == 1 ? QStringLiteral("%1 had changes that were not saved. They were kept.").arg(name)
                                     : QStringLiteral("%1 files had changes that were not saved. They were kept.").arg(all.size()),
                     {QStringLiteral("Later"), all.size() == 1 ? QStringLiteral("Open it") : QStringLiteral("Open them")});
    }

    /** What terminals are busy with, other than waiting for a command. */
    static QStringList inTerminals()
    {
        static const QSet<QByteArray> idle{"bash", "sh", "dash", "zsh", "fish", "less", "man", "htop", "top", "btop"};
        QHash<int, int> parent;
        QHash<int, QByteArray> name;
        QSet<int> terminals;
        // Everybody's: what sudo starts is root's, and may be writing a disk.
        for (const QString &e : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs)) {
            const int pid = e.toInt();
            QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
            if (pid <= 0 || !f.open(QIODevice::ReadOnly))
                continue;
            const QByteArray all = f.readAll();
            const qsizetype a = all.indexOf('('), z = all.lastIndexOf(')');
            name[pid] = all.mid(a + 1, z - a - 1);
            parent[pid] = all.mid(z + 2).split(' ').value(1).toInt();
            if (name[pid] == "foot" && QFileInfo(QStringLiteral("/proc/%1").arg(pid)).ownerId() == ::getuid())
                terminals << pid;
        }
        static const auto asks = [](const QByteArray &n) { return n == "sudo" || n == "su"; };
        QStringList out;
        for (auto i = name.cbegin(); i != name.cend(); ++i) {
            // Our own windows are asked by themselves, wherever they were opened from.
            if (idle.contains(i.value()) || asks(i.value()) || i.value() == "foot" || i.value() == "symbiote-shell-")
                continue;
            // The first thing under a terminal that is not a shell, nor what gave it
            // the right to run; what that starts is its own affair.
            int p = parent.value(i.key());
            while (p > 1 && (idle.contains(name.value(p)) || asks(name.value(p))))
                p = parent.value(p);
            if (terminals.contains(p) && !out.contains(QString::fromUtf8(i.value())))
                out.append(QString::fromUtf8(i.value()));
        }
        out.sort();
        return out;
    }

signals:
    void changed();
    /** Something may not be interrupted, and why. */
    void refused(const QString &why);

private:
    QString verb() const
    {
        return m_how == QLatin1String("off") ? QStringLiteral("Shut down now")
             : m_how == QLatin1String("restart") ? QStringLiteral("Restart now") : QStringLiteral("Log out now");
    }

    static void bringBack()
    {
        const QVariantList all = Drafts::all();
        for (const QVariant &v : all.mid(0, 8)) {
            const QVariantMap d = v.toMap();
            QStringList args{d.value(QStringLiteral("app")).toString()};
            // The file may have gone; what was written in it has not.
            if (const QString path = d.value(QStringLiteral("path")).toString(); QFile::exists(path))
                args << path;
            QProcess::startDetached(QStringLiteral("symbiote-app"), args << QStringLiteral("--draft") << d.value(QStringLiteral("file")).toString());
        }
    }

    void close()
    {
        m_going = true;
        const QVariantList all = m_windows->windows();
        for (const QVariant &w : all)
            m_windows->closeWindow(w.toMap().value(QStringLiteral("key")).toString());
        m_since.start();
        m_look.start();
        look();
    }

    void look()
    {
        const QVariantList left = m_windows->windows();
        if (left.isEmpty()) {
            // A browser is still writing down what was open after its window has gone.
            if (m_since.elapsed() <= 6000 && stillWriting())
                return;
            m_look.stop();
            // A session from a stick that keeps nothing, with something in it.
            const QStringList gone = m_how != QLatin1String("out") && m_medium->live() && !m_medium->persistent() && m_above->available()
                ? files() : QStringList();
            if (gone.isEmpty())
                return end();
            m_above->withdraw(QStringLiteral("leaving"));
            m_above->ask(QStringLiteral("losing"),
                         QStringLiteral("This session keeps nothing. %1 would be gone: %2").arg(gone.size() == 1 ? QStringLiteral("One file")
                             : gone.size() > 200 ? QStringLiteral("Hundreds of files") : QStringLiteral("%1 files").arg(gone.size()),
                             gone.mid(0, 2).join(QStringLiteral(", ")) + (gone.size() > 2 ? QStringLiteral("…") : QString())),
                         {QStringLiteral("Cancel"), QStringLiteral("Show me"), verb()});
            return;
        }
        if (m_said || m_since.elapsed() < 2500)
            return;
        m_said = true;
        if (!m_above->available()) {
            stay();
            emit refused(QStringLiteral("Some windows did not close. Look at them first"));
            return;
        }
        const QVariantMap first = left[0].toMap();
        m_windows->activate(first.value(QStringLiteral("key")).toString());
        QString t = first.value(QStringLiteral("title")).toString().remove(QStringLiteral("• "));
        if (t.size() > 40)
            t = t.left(39) + u'…';
        m_above->ask(QStringLiteral("leaving"),
                     left.size() == 1 ? QStringLiteral("“%1” is still open. Answer what it asks, and this goes on.").arg(t)
                                      : QStringLiteral("%1 windows are still open, “%2” among them. Answer what they ask, and this goes on.").arg(left.size()).arg(t),
                     {QStringLiteral("Cancel"), verb()});
    }

    /** What somebody put in their folder: names, and not the hidden ones. */
    static QStringList files()
    {
        QStringList out;
        QDirIterator i(QDir::homePath(), QDir::Files, QDirIterator::Subdirectories);
        while (i.hasNext() && out.size() <= 200) {
            i.next();
            if (!i.filePath().mid(QDir::homePath().size()).contains(QLatin1String("/.")))
                out.append(i.fileName());
        }
        return out;
    }

    static QList<int> mine(const std::function<bool(int)> &want)
    {
        QList<int> out;
        for (const QString &e : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs)) {
            const int pid = e.toInt();
            if (pid > 0 && pid != ::getpid() && QFileInfo(QStringLiteral("/proc/%1").arg(pid)).ownerId() == ::getuid() && want(pid))
                out.append(pid);
        }
        return out;
    }
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static bool stillWriting()
    {
        return !mine([](int pid) { return read(QStringLiteral("/proc/%1/comm").arg(pid)).startsWith("firefox"); }).isEmpty();
    }
    /** Our own programs: the same one as this, asked to be an app. */
    static QList<int> apps()
    {
        const QString me = QFile::symLinkTarget(QStringLiteral("/proc/self/exe"));
        return mine([me](int pid) {
            return QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid)) == me
                   && read(QStringLiteral("/proc/%1/cmdline").arg(pid)).split('\0').contains("--app");
        });
    }

    void end()
    {
        m_look.stop();
        m_above->withdraw(QStringLiteral("leaving"));
        m_above->withdraw(QStringLiteral("losing"));
        for (const int pid : apps())
            ::kill(pid, SIGTERM);
        m_since.start();
        auto *t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, t] {
            if (!apps().isEmpty() && m_since.elapsed() < 4000)
                return;
            t->deleteLater();
            const QString how = m_how;
            m_how.clear();
            emit changed();
            if (how == QLatin1String("off")) m_power->powerOff();
            else if (how == QLatin1String("restart")) m_power->restart();
            else if (how == QLatin1String("out")) m_power->logOut();
        });
        t->start(60);
    }

    /** Who has asked the system to stay up, such as updates being installed. */
    static QString held()
    {
        const QDBusMessage r = QDBusConnection::systemBus().call(QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
            QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("ListInhibitors")), QDBus::Block, 1500);
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
            return {};
        const auto a = r.arguments().at(0).value<QDBusArgument>();
        QString out;
        a.beginArray();
        while (!a.atEnd()) {
            QString what, who, why, mode;
            uint uid, pid;
            a.beginStructure();
            a >> what >> who >> why >> mode >> uid >> pid;
            a.endStructure();
            if (out.isEmpty() && mode == QLatin1String("block") && what.split(u':').contains(QStringLiteral("shutdown")))
                out = QStringLiteral("Not now. %1: %2").arg(who, why);
        }
        a.endArray();
        return out;
    }

    ToplevelManager *m_windows;
    PowerActions *m_power;
    Above *m_above;
    LiveMedium *m_medium;
    Awake m_button{QStringLiteral("Symbiote OS")};
    QString m_how;
    bool m_going = false, m_said = false;
    QTimer m_look;
    QElapsedTimer m_since;
};
