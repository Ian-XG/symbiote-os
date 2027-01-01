#pragma once

#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

/* What Write, Sheet and Deck have in common: a file, and not losing it.
 *
 * Saving replaces the file in one step. What is not saved is kept aside every
 * so often. And a file with something in it that is not understood here says
 * so before it is saved over, because then that something would be gone. */
class OfficeFile : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY fileChanged)
    Q_PROPERTY(QString name READ name NOTIFY fileChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    /** What is in the file and would not be in it after saving. */
    Q_PROPERTY(QStringList losses READ losses NOTIFY fileChanged)
    Q_PROPERTY(bool hasDraft READ hasDraft NOTIFY fileChanged)
    /** The kind it saves as unless told otherwise: ".docx". */
    Q_PROPERTY(QString ending READ ending CONSTANT)

public:
    explicit OfficeFile(QObject *parent = nullptr);
    ~OfficeFile() override;
    QString path() const { return m_path; }
    QString name() const;
    bool modified() const { return m_modified; }
    QStringList losses() const { return m_losses; }
    bool hasDraft() const { return !m_draft.isEmpty(); }
    virtual QString ending() const = 0;

    /** All return why not, or nothing. "changed": somebody else wrote to it. */
    Q_INVOKABLE QString load(const QString &path);
    Q_INVOKABLE QString save(const QString &path, bool evenIfChanged);
    /** A copy in another format; the file being worked on stays what it is. */
    Q_INVOKABLE QString exportTo(const QString &path);
    /** On paper, as its PDF is. `how`: see Printers::options. */
    Q_INVOKABLE QString print(const QVariantMap &how);
    /** `file`: a certain one, that was left behind; otherwise the one offered. */
    Q_INVOKABLE void takeDraft(const QString &file = {});
    /** Keep it aside now. False if that could not be done either. */
    Q_INVOKABLE bool keepDraft();
    Q_INVOKABLE void dropDraft();
    Q_INVOKABLE void forget();

signals:
    void fileChanged();
    void modifiedChanged();

protected:
    /** Read `path`; what could not be kept goes into `losses`. */
    virtual QString read(const QString &path, QStringList *losses) = 0;
    /** The bytes of it in the format `path` ends in, or why not. */
    virtual QByteArray bytes(const QString &path, QString *why) = 0;
    void touch();
    void begin();

private:
    QString draftPath() const;
    void setModified(bool on);
    QString m_path, m_draft;
    QStringList m_losses;
    bool m_modified = false, m_dirty = false;
    QDateTime m_when;
    qint64 m_size = -1;
    QTimer m_aside;
};
