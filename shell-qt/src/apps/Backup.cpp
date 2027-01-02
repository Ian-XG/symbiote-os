#include "Backup.h"

#include <QCollator>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>

#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

static QString own()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/symbiote/backup");
}

static QSettings &notes()
{
    static QSettings s(own() + QStringLiteral("/last.ini"), QSettings::IniFormat);
    return s;
}

Backup::Backup(QObject *parent) : QObject(parent) {}

Backup::~Backup()
{
    if (m_run) {
        // Told to stop it leaves nothing half done; what was copied is used next time.
        m_run->disconnect(this);
        ::kill(pid_t(m_run->processId()), SIGINT);
        if (!m_run->waitForFinished(4000)) {
            m_run->kill();
            m_run->waitForFinished(500);
        }
    }
}

bool Backup::installed() const { return !QStandardPaths::findExecutable(QStringLiteral("restic")).isEmpty(); }

QVariantMap Backup::last()
{
    notes().sync();
    if (!notes().contains(QStringLiteral("when")))
        return {};
    return {{"when", notes().value(QStringLiteral("when")).toLongLong()},
            {"name", notes().value(QStringLiteral("name")).toString()},
            {"place", notes().value(QStringLiteral("place")).toString()}};
}

/** One for each place there are copies in, by what only that place has. */
QString Backup::keyFile() const
{
    QFile f(folderIn(m_place) + QStringLiteral("/config"));
    if (m_place.isEmpty() || !f.open(QIODevice::ReadOnly))
        return {};
    return own() + u'/' + QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex().left(24)) + QStringLiteral(".key");
}

void Backup::set(const QString &busy, const QString &doing)
{
    m_busy = busy;
    m_doing = doing;
    m_portion = 0;
    emit changed();
}

void Backup::finish(const QString &error)
{
    m_awake.release();
    m_error = error;
    set({}, {});
}

void Backup::setPlace(const QString &mount)
{
    if (mount == m_place || !m_busy.isEmpty())
        return;
    m_place = mount;
    m_error.clear();
    m_password.clear();
    m_copies.clear();
    m_inside.clear();
    m_at.clear();
    emit copiesChanged();
    emit insideChanged();
    if (mount.isEmpty() || !QFile::exists(folderIn(mount) + QStringLiteral("/config"))) {
        m_state = mount.isEmpty() ? QString() : QStringLiteral("none");
        emit changed();
        return;
    }
    QFile key(keyFile());
    if (key.open(QIODevice::ReadOnly))
        m_password = QString::fromUtf8(key.readAll());
    if (m_password.isEmpty()) {
        m_state = QStringLiteral("locked");
        emit changed();
        return;
    }
    m_state = QStringLiteral("looking");
    set(QStringLiteral("open"), QStringLiteral("Looking at what is there"));
    look();
}

/** What restic says, in our words. */
static QString inWords(int code, const QString &said)
{
    const auto has = [&](const char *s) { return said.contains(QLatin1String(s), Qt::CaseInsensitive); };
    if (code == 12 || has("wrong password"))
        return QStringLiteral("That is not its password");
    if (has("no space left"))
        return QStringLiteral("There is no room left on the drive");
    if (has("read-only file system"))
        return QStringLiteral("The drive can only be read");
    if (has("input/output error"))
        return QStringLiteral("The drive gave an error. It may be going bad, or was pulled out");
    if (has("permission denied"))
        return QStringLiteral("You are not allowed to write on that drive");
    if (code == 11 || has("already locked"))
        return QStringLiteral("Another backup is using that drive");
    if (code == 10 || has("no such file") || has("does not exist"))
        return QStringLiteral("The drive is not there any more");
    if (has("ciphertext verification failed") || has("hash mismatch") || has("contains errors"))
        return QStringLiteral("Part of what is on the drive is damaged. Make a new backup on another one");
    const QString first = said.section(u'\n', 0, 0).trimmed();
    return first.isEmpty() ? QStringLiteral("It stopped without saying why") : first;
}

void Backup::restic(const QStringList &args, const std::function<void(const QJsonObject &)> &line, const Then &then)
{
    auto *p = new QProcess(this);
    m_run = p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("RESTIC_PASSWORD"), m_password);
    env.insert(QStringLiteral("RESTIC_PROGRESS_FPS"), QStringLiteral("3"));
    p->setProcessEnvironment(env);
    auto said = std::make_shared<QString>();
    const auto read = [p, line, said] {
        // The last one may come without its end.
        while (p->canReadLine() || (p->state() == QProcess::NotRunning && p->bytesAvailable() > 0)) {
            const QByteArray l = p->readLine();
            const QJsonDocument d = QJsonDocument::fromJson(l);
            if (d.isArray())
                line({{"all", d.array()}});
            else if (d.isObject()) {
                const QJsonObject o = d.object();
                if (o["message_type"] == QLatin1String("exit_error"))
                    *said = o["message"].toString();
                line(o);
            }
        }
    };
    connect(p, &QProcess::readyReadStandardOutput, this, read);
    connect(p, &QProcess::finished, this, [this, p, then, said, read](int code, QProcess::ExitStatus how) {
        read();
        // Errors are lines of the same kind, mixed with plain words.
        for (const QByteArray &l : p->readAllStandardError().split('\n')) {
            const QJsonObject o = QJsonDocument::fromJson(l).object();
            if (o["message_type"] == QLatin1String("exit_error"))
                *said = o["message"].toString();
            else if (said->isEmpty() && o.isEmpty() && l.contains("Fatal:"))
                *said = QString::fromUtf8(l.mid(l.indexOf("Fatal:") + 6)).trimmed();
        }
        m_run = nullptr;
        p->deleteLater();
        then(how == QProcess::NormalExit ? code : -1, *said);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, then](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_run = nullptr;
        p->deleteLater();
        then(-1, QStringLiteral("restic is not installed"));
    });
    p->setStandardInputFile(QProcess::nullDevice());
    p->start(QStringLiteral("restic"), QStringList{"--json", "--repo", folderIn(m_place)} + args);
}

/** The copies that are there, newest first. */
void Backup::look()
{
    restic({"--no-lock", "snapshots"}, [this](const QJsonObject &o) {
        if (!o.contains(QLatin1String("all")))
            return;
        m_copies.clear();
        for (const QJsonValue &v : o["all"].toArray()) {
            const QJsonObject s = v.toObject(), sum = s["summary"].toObject();
            // Ten digits of a second and an offset: Qt reads it up to the thousandths.
            const QDateTime t = QDateTime::fromString(s["time"].toString(), Qt::ISODateWithMs);
            m_copies.prepend(QVariantMap{
                {"id", s["id"].toString()}, {"time", t.toMSecsSinceEpoch()}, {"host", s["hostname"].toString()},
                {"user", s["username"].toString()}, {"root", s["paths"].toArray().at(0).toString()},
                {"files", sum["total_files_processed"].toDouble()}, {"bytes", sum["total_bytes_processed"].toDouble()},
                {"mine", s["paths"].toArray().at(0).toString() == QDir::homePath()}});
        }
        std::stable_sort(m_copies.begin(), m_copies.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap()["time"].toLongLong() > b.toMap()["time"].toLongLong();
        });
    }, [this](int code, const QString &why) {
        if (code != 0) {
            const QString words = inWords(code, why);
            const bool key = code == 12 || why.contains(QLatin1String("wrong password"));
            m_state = key ? QStringLiteral("locked") : QStringLiteral("broken");
            m_password.clear();
            return finish(words);
        }
        m_state = QStringLiteral("ready");
        // It opened: remembered here, for the person alone.
        QDir().mkpath(own());
        QFile::setPermissions(own(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QSaveFile key(keyFile());
        if (key.open(QIODevice::WriteOnly)) {
            key.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            key.write(m_password.toUtf8());
            key.commit();
        }
        const QString error = m_error;
        finish(error);
        emit copiesChanged();
    });
}

QString Backup::wrong(const QString &password, const QString &again) const
{
    if (password.size() < 8)
        return QStringLiteral("Eight letters or more");
    if (password != again)
        return QStringLiteral("They are not the same");
    return {};
}

void Backup::begin(const QString &password)
{
    if (!m_busy.isEmpty() || m_place.isEmpty())
        return;
    m_password = password;
    m_error.clear();
    set(QStringLiteral("backup"), QStringLiteral("Making room for it"));
    restic({"init"}, [](const QJsonObject &) {}, [this](int code, const QString &why) {
        if (code != 0) {
            m_password.clear();
            return finish(inWords(code, why));
        }
        m_state = QStringLiteral("ready");
        set({}, {});
        run();
    });
}

void Backup::unlock(const QString &password)
{
    if (!m_busy.isEmpty() || m_place.isEmpty())
        return;
    m_password = password;
    m_error.clear();
    set(QStringLiteral("open"), QStringLiteral("Trying the password"));
    look();
}

/** A path for restic to leave out, with nothing in it taken for a pattern. */
static QString literal(QString p)
{
    static const QRegularExpression special(QStringLiteral("([\\\\*?\\[\\]])"));
    return p.replace(special, QStringLiteral("\\\\1"));
}

/** Drives, shares and the like that show up inside the home, and the place the
 *  copies go to if it is in there: a copy of the copies would never end. */
static QStringList mountedIn(const QString &home, const QString &place)
{
    QStringList out;
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes())
        if (v.rootPath().startsWith(home + u'/') && !v.device().startsWith("overlay"))
            out << v.rootPath();
    if (place.startsWith(home + u'/'))
        out << place + QLatin1String("/Symbiote Backup");
    return out;
}

void Backup::run()
{
    if (!m_busy.isEmpty() || m_state != QLatin1String("ready"))
        return;
    m_error.clear();
    m_stopped = false;
    m_missed = 0;
    m_added = m_files = 0;
    m_since.start();
    m_awake.hold(QStringLiteral("A backup is being made"), QStringLiteral("shutdown:sleep"));
    set(QStringLiteral("backup"), QStringLiteral("Getting ready"));
    // A drive that was pulled out in the middle is still marked as in use.
    restic({"unlock"}, [](const QJsonObject &) {}, [this](int, const QString &) {
        const QString home = QDir::homePath();
        // Not --one-file-system. In a session started from a stick every file says
        // it is on another disk than its folder, and all of them were left out,
        // without a word. What is mounted in the home is left out by name instead.
        QStringList args{"backup", home, "--exclude-caches"};
        for (const QString &m : mountedIn(home, m_place))
            args << QStringLiteral("--exclude") << literal(m);
        // What can be had again, or was thrown away.
        for (const char *no : {"/.cache", "/.local/share/Trash", "/.ollama/models", "/.local/share/symbiote/library", "/.local/share/symbiote/maps", "/.config/symbiote/backup"})
            args << QStringLiteral("--exclude") << home + QLatin1String(no);
        restic(args, [this](const QJsonObject &o) {
            const QString kind = o["message_type"].toString();
            if (kind == QLatin1String("status")) {
                m_portion = qMax(m_portion, o["percent_done"].toDouble());
                const double all = o["total_files"].toDouble();
                m_doing = o["files_done"].toDouble() > 0 || m_portion > 0
                    ? QStringLiteral("Copying %L1 files").arg(all, 0, 'f', 0) : QStringLiteral("Looking for what changed");
                emit changed();
            } else if (kind == QLatin1String("summary")) {
                m_added = qint64(o["data_added_packed"].toDouble(o["data_added"].toDouble()));
                m_files = qint64(o["total_files_processed"].toDouble());
            }
        }, [this](int code, const QString &why) {
            if (m_stopped) {
                m_error.clear();
                m_awake.release();
                emit done(QStringLiteral("Stopped. The next one goes on from here"));
                set(QStringLiteral("backup"), QStringLiteral("Stopping"));
                return look();
            }
            // 3: all but a few files that could not be read.
            if (code != 0 && code != 3)
                return finish(inWords(code, why));
            // A home has files. A copy with none is not one, whatever restic says.
            if (m_files <= 0)
                return finish(QStringLiteral("Nothing was copied. This backup is empty"));
            m_missed = code == 3;
            tidy();
        });
    });
}

/** Old ones thinned out, and once in a while a look at whether all is well. */
void Backup::tidy()
{
    set(QStringLiteral("backup"), QStringLiteral("Tidying up"));
    const auto over = [this](const QString &trouble) {
        // Nobody is told it is done while it is still on its way to the drive.
        const int fd = ::open(QFile::encodeName(m_place).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd >= 0) {
            ::syncfs(fd);
            ::close(fd);
        }
        if (!trouble.isEmpty())
            return finish(trouble);
        const QString name = QStorageInfo(m_place).displayName();
        QDir().mkpath(own());
        notes().setValue(QStringLiteral("when"), QDateTime::currentMSecsSinceEpoch());
        notes().setValue(QStringLiteral("place"), m_place);
        notes().setValue(QStringLiteral("name"), name.startsWith(u'/') ? m_place.section(u'/', -1) : name);
        notes().sync();
        m_awake.release();
        emit done(m_missed ? QStringLiteral("Backed up. A few files could not be read and are not in it")
                           : QStringLiteral("Backed up. %1 new").arg(QLocale::c().formattedDataSize(m_added, 1, QLocale::DataSizeSIFormat)));
        look();
    };
    restic({"forget", "--keep-last", "5", "--keep-daily", "14", "--keep-weekly", "8", "--keep-monthly", "24",
            "--group-by", "host,paths", "--prune", "--max-unused", "10%"},
           [](const QJsonObject &) {}, [this, over](int, const QString &) {
        const QString mark = QStringLiteral("checked/") + QFileInfo(keyFile()).completeBaseName();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (m_stopped || now - notes().value(mark).toLongLong() < 7 * 86400000LL)
            return over({});
        set(QStringLiteral("backup"), QStringLiteral("Checking that it can be read"));
        // All of the lists, and a part of the files, read back from the drive.
        restic({"check", "--read-data-subset", "5%"}, [](const QJsonObject &) {}, [this, mark, now, over](int code, const QString &why) {
            if (m_stopped)
                return over({});                    // there is a copy, only not looked at
            if (code != 0)
                return over(inWords(code, why.isEmpty() ? QStringLiteral("contains errors") : why));
            notes().setValue(mark, now);
            over({});
        });
    });
}

void Backup::stop()
{
    if (!m_run || (m_busy != QLatin1String("backup") && m_busy != QLatin1String("restore")))
        return;
    m_stopped = true;
    ::kill(pid_t(m_run->processId()), SIGINT);
}

void Backup::browse(const QString &copy, const QString &folder)
{
    if (!m_busy.isEmpty())
        return;
    m_error.clear();
    set(QStringLiteral("browse"), QString());
    auto list = std::make_shared<QVariantList>();
    restic({"--no-lock", "ls", copy, folder}, [list, folder](const QJsonObject &o) {
        const QString path = o["path"].toString();
        // The folder itself comes too, and what leads to it.
        if (o["message_type"] != QLatin1String("node") && o["struct_type"] != QLatin1String("node"))
            return;
        if (path.section(u'/', 0, -2) != (folder == QLatin1String("/") ? QString() : folder) || path == folder)
            return;
        list->append(QVariantMap{{"name", o["name"].toString()}, {"path", path}, {"folder", o["type"].toString() == QLatin1String("dir")},
                                 {"size", o["size"].toDouble()},
                                 {"time", QDateTime::fromString(o["mtime"].toString(), Qt::ISODateWithMs).toMSecsSinceEpoch()}});
    }, [this, list, folder](int code, const QString &why) {
        if (code != 0)
            return finish(inWords(code, why));
        QCollator order;
        order.setNumericMode(true);
        order.setCaseSensitivity(Qt::CaseInsensitive);
        std::stable_sort(list->begin(), list->end(), [&order](const QVariant &a, const QVariant &b) {
            const QVariantMap x = a.toMap(), y = b.toMap();
            if (x["folder"] != y["folder"])
                return x["folder"].toBool();
            const QString n = x["name"].toString(), m = y["name"].toString();
            // The hidden ones are somebody's settings, and last.
            if (n.startsWith(u'.') != m.startsWith(u'.'))
                return !n.startsWith(u'.');
            return order.compare(n, m) < 0;
        });
        m_inside = *list;
        m_at = folder;
        emit insideChanged();
        finish();
    });
}

/** Everything in `from` that `to` lacks is moved there. Returns how many. */
static int fillIn(const QString &from, const QString &to)
{
    int n = 0;
    for (const QFileInfo &f : QDir(from).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        const QString there = to + u'/' + f.fileName();
        const QByteArray a = QFile::encodeName(f.filePath()), b = QFile::encodeName(there);
        // The kernel looks and moves in one step: nothing that is there is replaced.
        if (::renameat2(AT_FDCWD, a.constData(), AT_FDCWD, b.constData(), RENAME_NOREPLACE) == 0)
            ++n;
        else if (f.isDir() && !f.isSymLink() && QFileInfo(there).isDir())
            n += fillIn(f.filePath(), there);
    }
    return n;
}

void Backup::bringBack(const QString &copy, const QString &path, bool folder, bool home)
{
    if (!m_busy.isEmpty())
        return;
    QVariantMap it;
    for (const QVariant &c : m_copies)
        if (c.toMap()["id"] == copy)
            it = c.toMap();
    if (it.isEmpty())
        return;
    const qint64 needs = path.isEmpty() ? it["bytes"].toLongLong() : 0, room = QStorageInfo(QDir::homePath()).bytesAvailable();
    if (needs > room - (100 << 20)) {
        const auto said = [](qint64 b) { return QLocale::c().formattedDataSize(b, 1, QLocale::DataSizeSIFormat); };
        m_error = QStringLiteral("It needs %1, and there is %2 here").arg(said(needs), said(room));
        emit changed();
        return;
    }
    m_home = home && path.isEmpty();
    const QString stem = QDir::homePath() + QStringLiteral("/Brought back from ")
        + QLocale::c().toString(QDateTime::fromMSecsSinceEpoch(it["time"].toLongLong()), QStringLiteral("d MMM yyyy HH.mm"));
    m_folder = stem;
    for (int n = 2; QFile::exists(m_folder); ++n)
        m_folder = QStringLiteral("%1 (%2)").arg(stem).arg(n);

    QStringList args{"--no-lock", "restore"};
    if (path.isEmpty()) {
        args << copy + u':' + it["root"].toString() << QStringLiteral("--target") << m_folder;
    } else if (folder) {
        args << copy + u':' + path << QStringLiteral("--target") << m_folder + u'/' + path.section(u'/', -1);
    } else {
        QString name;
        for (const QChar c : path.section(u'/', -1)) {
            if (QStringLiteral("\\*?[]").contains(c))
                name += u'\\';
            name += c;
        }
        args << copy + u':' + path.section(u'/', 0, -2) << QStringLiteral("--target") << m_folder << QStringLiteral("--include") << u'/' + name;
    }
    m_error.clear();
    m_stopped = false;
    m_awake.hold(QStringLiteral("Files are being brought back"), QStringLiteral("shutdown:sleep"));
    set(QStringLiteral("restore"), QStringLiteral("Bringing it back"));
    auto wrote = std::make_shared<double>(0);
    restic(args, [this, wrote](const QJsonObject &o) {
        if (o["message_type"] == QLatin1String("status")) {
            m_portion = qMax(m_portion, o["percent_done"].toDouble());
            emit changed();
        } else if (o["message_type"] == QLatin1String("summary")) {
            *wrote = o["files_restored"].toDouble();
        }
    }, [this, wrote](int code, const QString &why) {
        if (m_stopped) {
            finish();
            emit done(QStringLiteral("Stopped. What came back is in “%1”").arg(QFileInfo(m_folder).fileName()));
            return;
        }
        if (code != 0)
            return finish(inWords(code, why));
        if (*wrote <= 0)
            return finish(QStringLiteral("There was nothing to bring back"));
        if (m_home) {
            // All of it is here now, so what is moved into place is whole.
            const int n = fillIn(m_folder, QDir::homePath());
            QDir(m_folder).removeRecursively();
            finish();
            emit done(n ? QStringLiteral("What was missing is back where it was") : QStringLiteral("Nothing was missing"));
            return;
        }
        finish();
        emit broughtBack(m_folder);
    });
}
