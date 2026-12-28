#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTimer>
#include <QVariantList>

class QTextDocument;
class Ink;

/* The file behind the editor.
 *
 * It never writes something other than what was typed: a file that cannot be
 * shown as text and turned back into the very same bytes opens for reading
 * only. Saving replaces the file in one step, asks before writing over a
 * change somebody else made, and what has not been saved is kept aside every
 * few seconds, so that a crash or a flat battery costs those few seconds. */
class Document : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument *target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(bool modified READ modified NOTIFY changed)
    /** Why it is only for reading, or nothing. */
    Q_PROPERTY(QString readOnly READ readOnly NOTIFY changed)
    /** Shown in hexadecimal, because it is not text. */
    Q_PROPERTY(bool binary READ binary NOTIFY changed)
    /** "UTF-8, LF", and what kind of file. */
    Q_PROPERTY(QString about READ about NOTIFY changed)
    /** "" | "changed" | "gone": what happened to it on the disk meanwhile. */
    Q_PROPERTY(QString outside READ outside NOTIFY changed)
    Q_PROPERTY(bool hasDraft READ hasDraft NOTIFY changed)

public:
    explicit Document(QObject *parent = nullptr);
    ~Document() override;

    QQuickTextDocument *target() const { return m_target; }
    void setTarget(QQuickTextDocument *t);
    QString path() const { return m_path; }
    QString name() const;
    bool modified() const;
    QString readOnly() const { return m_readOnly; }
    bool binary() const { return m_binary; }
    QString about() const;
    QString outside() const { return m_outside; }
    bool hasDraft() const { return !m_draft.isEmpty(); }

    /** Both return why not, or nothing. */
    Q_INVOKABLE QString load(const QString &path);
    Q_INVOKABLE QString save(const QString &path, bool evenIfChanged);
    /** `file`: a certain one, that was left behind; otherwise the one offered. */
    Q_INVOKABLE void takeDraft(const QString &file = {});
    /** Keep it aside now. False if that could not be done either. */
    Q_INVOKABLE bool keepDraft();
    Q_INVOKABLE void dropDraft();
    /** Not saving after all: forget what was kept aside. */
    Q_INVOKABLE void forget();

    /** { at, end } of the next match, or at -1. */
    Q_INVOKABLE QVariantMap find(const QString &what, int from, bool back, bool matchCase) const;
    Q_INVOKABLE int countOf(const QString &what, bool matchCase) const;
    Q_INVOKABLE int replaceAll(const QString &what, const QString &with, bool matchCase);
    Q_INVOKABLE void replaceAt(int at, int end, const QString &with);
    Q_INVOKABLE void indent(int from, int to, bool out);
    Q_INVOKABLE void newLine(int at, int end);
    /** { line, column, lines } */
    Q_INVOKABLE QVariantMap where(int at) const;
    Q_INVOKABLE int startOfLine(int line) const;
    /** [{ n, y, h }] of the lines between two heights, for the margin. */
    Q_INVOKABLE QVariantList lines(qreal top, qreal bottom) const;
    /** The colours for comments and the like. */
    Q_INVOKABLE void ink(const QColor &strong, const QColor &quiet);

signals:
    void targetChanged();
    void changed();
    void trouble(const QString &why);

private:
    struct Stamp {
        qint64 size = -1, when = 0;
        quint64 inode = 0;
        bool operator==(const Stamp &o) const { return size == o.size && when == o.when && inode == o.inode; }
    };
    static Stamp stampOf(const QString &path);
    QTextDocument *doc() const;
    void put(const QString &text);
    QByteArray bytes() const;
    QString text() const;
    QString draftPath() const;
    void look();

    QPointer<QQuickTextDocument> m_target;
    QPointer<Ink> m_ink;
    QString m_path, m_readOnly, m_outside, m_draft, m_kind;
    bool m_binary = false, m_crlf = false, m_bom = false, m_mixed = false, m_loading = false;
    Stamp m_stamp;
    int m_kept = -1;
    QFileSystemWatcher m_watch;
    QTimer m_aside, m_soon;
    QColor m_strong, m_quiet;
};
