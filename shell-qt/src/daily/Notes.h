#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QTimer>
#include <QVariantList>

class NoteInk;

/* Notes: one text file each, in Documents/Notes, with the name of its first
 * line. Nothing of ours is in them, so that any program opens them and any
 * copy of Documents has them.
 *
 * On the page a thing to do is a square, filled once it is done, and an item of
 * a list is a dot; in the file they are Markdown, "- [ ] ", "- [x] " and "- ". */
class Notes : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument *target READ target WRITE setTarget NOTIFY targetChanged)
    /** [{ name, title, line, when, pinned, todo, done }], those that have `search`. */
    Q_PROPERTY(QVariantList notes READ notes NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
    /** The file that is open, by its name, or nothing for one not yet written. */
    Q_PROPERTY(QString current READ current NOTIFY currentChanged)

public:
    explicit Notes(QObject *parent = nullptr);
    ~Notes() override;

    QQuickTextDocument *target() const { return m_target; }
    void setTarget(QQuickTextDocument *t);
    QVariantList notes() const;
    int count() const { return int(m_all.size()); }
    QString search() const { return m_search; }
    void setSearch(const QString &s);
    QString current() const { return m_current; }

    /** Save what is open, and open another; nothing for a new one. */
    Q_INVOKABLE bool open(const QString &name);
    /** One that is somewhere else is copied in. */
    Q_INVOKABLE void bring(const QString &path);
    Q_INVOKABLE void pin(const QString &name);
    /** To the trash, from where `back` takes it. */
    Q_INVOKABLE void drop(const QString &name);
    Q_INVOKABLE void back();
    Q_INVOKABLE QString path(const QString &name) const;
    Q_INVOKABLE void ink(const QColor &full, const QColor &quiet);

    /* On the page. Positions are in characters, and what comes back is where
       the cursor goes, or -1 if it was nothing. */
    /** Press a square. */
    Q_INVOKABLE int tick(int at);
    /** Make the lines things to do, or a list ("□" or "•"), or neither again. */
    Q_INVOKABLE void mark(int from, int to, const QString &sign);
    /** Enter in a list goes on with it, and on an empty item ends it. */
    Q_INVOKABLE int enter(int at);
    /** "- " and "[] " at the start of a line. */
    Q_INVOKABLE int space(int at);

    static QString fromDisk(const QString &text);
    static QString toDisk(const QString &text);
    /** A file's name for a note, without its ending. */
    static QString nameFor(const QString &text);

public slots:
    void save();

signals:
    void changed();
    void currentChanged();
    void targetChanged();
    void said(const QString &text);

private:
    struct Note { QString name, title, text; qint64 when = 0, size = 0; };
    QString unused(const QString &name, const QString &but = {}) const;
    void look();
    void rename();
    void put(const QString &text);
    QTextDocument *page() const { return m_target ? m_target->textDocument() : nullptr; }

    QString m_folder, m_search, m_current, m_trashed, m_trashedAs, m_saved;
    QHash<QString, Note> m_all;
    QStringList m_pins;
    QQuickTextDocument *m_target = nullptr;
    NoteInk *m_ink = nullptr;
    QFileSystemWatcher m_watch;
    QTimer m_later, m_soon;
    qint64 m_when = 0;          // the file as we last knew it
    bool m_dirty = false, m_filling = false;
};
