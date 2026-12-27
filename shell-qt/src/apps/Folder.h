#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QSet>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>

/* What is in a folder, a trash or the answer to a search, in order, with what
 * is selected. Read away from the window's thread: a folder may have a hundred
 * thousand things in it, or be on a drive that is asleep. */
class Folder : public QAbstractListModel
{
    Q_OBJECT
    /** A path, or "trash:". */
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY pathChanged)
    Q_PROPERTY(bool hidden MEMBER m_hidden WRITE setHidden NOTIFY orderChanged)
    /** "name", "size", "when" or "kind" */
    Q_PROPERTY(QString sort READ sortKey NOTIFY orderChanged)
    Q_PROPERTY(bool down READ down NOTIFY orderChanged)
    /** Only these endings, for a window that asks for a picture. */
    Q_PROPERTY(QStringList only MEMBER m_only WRITE setOnly NOTIFY orderChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(int count READ count NOTIFY stateChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(qint64 selectedSize READ selectedSize NOTIFY selectionChanged)

public:
    struct Item {
        QString name, path, kind, glyph, note;
        qint64 size = 0, when = 0;
        bool dir = false, link = false, hidden = false, broken = false;
    };
    enum Role { Name = Qt::UserRole + 1, Path, Kind, Glyph, Note, Size, When, Dir, Link, Hidden, Broken, Selected };

    explicit Folder(QObject *parent = nullptr);
    ~Folder() override;

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_items.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString path() const { return m_path; }
    void setPath(const QString &p);
    QString search() const { return m_search; }
    void setSearch(const QString &s);
    void setHidden(bool on);
    void setOnly(const QStringList &only);
    QString sortKey() const { return m_sort; }
    bool down() const { return m_down; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    int count() const { return int(m_items.size()); }
    int selectedCount() const { return int(m_selected.size()); }
    qint64 selectedSize() const;

    Q_INVOKABLE void sortBy(const QString &what, bool down);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantMap at(int row) const;
    Q_INVOKABLE int rowOf(const QString &path) const;
    /** The next row whose name starts so, from `from` round to it again. */
    Q_INVOKABLE int startingWith(const QString &text, int from) const;

    Q_INVOKABLE void select(int row, bool add, bool range);
    Q_INVOKABLE void selectRows(const QVariantList &rows, bool add);
    Q_INVOKABLE void selectPaths(const QStringList &paths);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool isSelected(int row) const;
    Q_INVOKABLE QStringList selected() const;

    static Item describe(const QString &path);
    static QString glyphFor(const QString &mime, const QString &name);

signals:
    void pathChanged();
    void orderChanged();
    void stateChanged();
    void selectionChanged();
    /** Around a change of rows, so that a view can keep its place. */
    void aboutToFill();
    void filled(bool another);

private:
    struct Read {
        std::atomic<bool> stop{false};
        QList<Item> items;
        QString error;
    };
    static void readFolder(Read *r, const QString &path);
    static void readTrash(Read *r);
    static void readSearch(Read *r, const QString &path, const QString &what, bool hidden);
    void load(bool another);
    void order(QList<Item> *items) const;
    void show(QList<Item> items, bool another);
    void touched();

    QString m_path, m_search, m_error, m_sort = QStringLiteral("name");
    bool m_hidden = false, m_down = false, m_loading = false, m_another = true;
    QStringList m_only;
    QList<Item> m_all, m_items;
    QSet<QString> m_selected;
    QString m_anchor;
    std::shared_ptr<Read> m_read;
    QThreadPool m_pool;
    QFileSystemWatcher m_watch;
    QTimer m_soon;
};
