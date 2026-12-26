#include "OfficeFile.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

OfficeFile::OfficeFile(QObject *parent) : QObject(parent)
{
    m_aside.setInterval(15000);
    connect(&m_aside, &QTimer::timeout, this, &OfficeFile::keepDraft);
}

OfficeFile::~OfficeFile() = default;

QString OfficeFile::name() const
{
    return m_path.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(m_path).fileName();
}

void OfficeFile::setModified(bool on)
{
    m_dirty = on;
    if (on && !m_aside.isActive())
        m_aside.start();
    if (!on)
        m_aside.stop();
    if (m_modified == on)
        return;
    m_modified = on;
    emit modifiedChanged();
}

void OfficeFile::touch() { setModified(true); }

/** A new one. If the last new one was never saved, it is offered. */
void OfficeFile::begin()
{
    m_path.clear();
    m_losses.clear();
    m_draft = QFile::exists(draftPath()) ? draftPath() : QString();
    setModified(false);
    emit fileChanged();
}

QString OfficeFile::draftPath() const
{
    const QString state = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state"));
    const QString id = m_path.isEmpty() ? QStringLiteral("untitled")
        : QString::fromLatin1(QCryptographicHash::hash(m_path.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    return state + QStringLiteral("/symbiote/drafts/") + id + ending();
}

void OfficeFile::keepDraft()
{
    if (!m_dirty || !m_draft.isEmpty())
        return;                                 // an older one is still waiting for an answer
    const QString p = draftPath();
    QDir().mkpath(QFileInfo(p).path());
    QFile::setPermissions(QFileInfo(p).path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QString why;
    const QByteArray b = bytes(p, &why);
    QSaveFile f(p);
    if (!why.isEmpty() || !f.open(QIODevice::WriteOnly))
        return;
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.write(b);
    if (f.commit())
        m_dirty = false;
}

QString OfficeFile::load(const QString &path)
{
    const QFileInfo f(path);
    if (!f.exists())
        return QStringLiteral("There is no such file");
    if (f.isDir())
        return QStringLiteral("That is a folder");
    if (!f.isReadable())
        return QStringLiteral("You are not allowed to read it");
    QStringList losses;
    const QString why = read(path, &losses);
    if (!why.isEmpty())
        return why;
    m_path = f.absoluteFilePath();
    m_losses = losses;
    m_when = f.lastModified();
    m_size = f.size();
    m_draft = QFile::exists(draftPath()) ? draftPath() : QString();
    setModified(false);
    emit fileChanged();
    return {};
}

static QString put(const QString &path, const QByteArray &b)
{
    QSaveFile f(path);
    // Into a link's target, and with the rights the file has.
    if (!f.open(QIODevice::WriteOnly))
        return f.errorString();
    if (f.write(b) != b.size() || !f.commit())
        return f.errorString();
    return {};
}

QString OfficeFile::save(const QString &to, bool evenIfChanged)
{
    const QString path = to.isEmpty() ? m_path : to;
    if (path.isEmpty())
        return QStringLiteral("It has no name yet");
    const QFileInfo f(path);
    if (path == m_path && !evenIfChanged && (!f.exists() || f.lastModified() != m_when || f.size() != m_size))
        return QStringLiteral("changed");
    QString why;
    const QByteArray b = bytes(path, &why);
    if (why.isEmpty())
        why = put(path, b);
    if (!why.isEmpty())
        return why;
    QFile::remove(draftPath());
    m_path = f.absoluteFilePath();
    m_losses.clear();
    const QFileInfo now(m_path);
    m_when = now.lastModified();
    m_size = now.size();
    setModified(false);
    emit fileChanged();
    return {};
}

QString OfficeFile::exportTo(const QString &path)
{
    QString why;
    const QByteArray b = bytes(path, &why);
    return why.isEmpty() ? put(path, b) : why;
}

void OfficeFile::takeDraft()
{
    QStringList losses;
    if (m_draft.isEmpty() || !read(m_draft, &losses).isEmpty())
        return;
    m_draft.clear();
    emit fileChanged();
    setModified(true);
}

void OfficeFile::dropDraft()
{
    if (m_draft.isEmpty())
        return;
    QFile::remove(m_draft);
    m_draft.clear();
    emit fileChanged();
}

void OfficeFile::forget()
{
    if (m_draft.isEmpty())
        QFile::remove(draftPath());
    setModified(false);
}
