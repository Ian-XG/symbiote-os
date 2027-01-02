#include "OfficeFile.h"
#include "Iwa.h"
#include "../Printers.h"
#include "../apps/Drafts.h"

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryFile>
#include <QFileInfo>
#include <QSaveFile>

OfficeFile::OfficeFile(QObject *parent) : QObject(parent)
{
    m_aside.setInterval(5000);
    connect(&m_aside, &QTimer::timeout, this, &OfficeFile::keepDraft);
    Drafts::endings().insert(this, [this] { keepDraft(); });
}

OfficeFile::~OfficeFile() { Drafts::endings().remove(this); }

QString OfficeFile::name() const
{
    return m_path.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(m_path).fileName();
}

void OfficeFile::setModified(bool on)
{
    m_dirty = on;
    if (on && !m_aside.isActive())
        m_aside.start();
    if (!on) {
        m_aside.stop();
        if (m_modified)
            Drafts::drop(draftPath());          // saved, or undone: nothing to keep
    }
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
    m_draft = Drafts::left({}, ending()).value(0);
    setModified(false);
    emit fileChanged();
}

QString OfficeFile::draftPath() const { return Drafts::mine(m_path, ending()); }

bool OfficeFile::keepDraft()
{
    if (!m_dirty)
        return true;
    const QString p = draftPath();
    QString why;
    QElapsedTimer took;
    took.start();
    const QByteArray b = bytes(p, &why);
    // Nobody is to be kept waiting for this more than a small part of the time.
    m_aside.setInterval(int(qMax<qint64>(5000, took.elapsed() * 40)));
    if (!why.isEmpty() || !Drafts::keep(p, b, ending() == QLatin1String(".docx") ? QStringLiteral("writer")
                                            : ending() == QLatin1String(".xlsx") ? QStringLiteral("sheet") : QStringLiteral("slides"), m_path))
        return false;
    m_dirty = false;
    return true;
}

QString OfficeFile::load(const QString &path)
{
    const QFileInfo f(path);
    if (!f.exists())
        return QStringLiteral("There is no such file");
    if (f.isDir() && !Iwa::is(path))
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
    m_draft = Drafts::left(m_path, ending()).value(0);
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
    Drafts::drop(draftPath());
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

QString OfficeFile::print(const QVariantMap &how)
{
    QString why;
    const QByteArray b = bytes(QStringLiteral("paper.pdf"), &why);
    if (!why.isEmpty())
        return why;
    // Handed over through a file only we can read, and gone when it was taken.
    QTemporaryFile f;
    if (!f.open() || f.write(b) != b.size() || !f.flush())
        return QStringLiteral("There is no room to prepare it");
    return Printers::send(f.fileName(), name().isEmpty() ? QStringLiteral("Untitled") : name(), how);
}

void OfficeFile::takeDraft(const QString &file)
{
    const QString from = file.isEmpty() ? m_draft : file;
    QStringList losses;
    if (from.isEmpty() || !read(from, &losses).isEmpty())
        return;
    m_draft.clear();
    emit fileChanged();
    setModified(true);
    // This window's from now on, and the old one goes when there is a new one.
    if (keepDraft())
        Drafts::drop(from);
}

void OfficeFile::dropDraft()
{
    if (m_draft.isEmpty())
        return;
    Drafts::drop(m_draft);
    m_draft.clear();
    emit fileChanged();
}

void OfficeFile::forget()
{
    Drafts::drop(draftPath());
    setModified(false);
}
