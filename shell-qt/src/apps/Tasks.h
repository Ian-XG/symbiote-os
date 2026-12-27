#pragma once

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QHash>
#include <QTimer>

/* Everything that is running, for Monitor.
 *
 * Row n is whatever comes nth just now: the rows stay and what they say
 * changes, so the list does not jump while it is being read. */
class Tasks : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString sort READ sortKey NOTIFY changed)
    Q_PROPERTY(bool down READ down NOTIFY changed)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY changed)
    Q_PROPERTY(bool mine READ mine WRITE setMine NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)

public:
    enum Role { Pid = Qt::UserRole + 1, Name, User, Cpu, Memory, State, Command };
    struct Row {
        int pid = 0, ppid = 0;
        uint uid = 0;
        QString name, user, state, command;
        double cpu = 0;
        qint64 memory = 0;
        quint64 started = 0;
    };

    explicit Tasks(QObject *parent = nullptr);
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString sortKey() const { return m_sort; }
    bool down() const { return m_down; }
    QString filter() const { return m_filter; }
    void setFilter(const QString &f);
    bool mine() const { return m_mine; }
    void setMine(bool on);
    int count() const { return int(m_rows.size()); }
    int total() const { return int(m_all.size()); }

    Q_INVOKABLE void begin();
    Q_INVOKABLE void sortBy(const QString &key, bool down);
    Q_INVOKABLE QVariantMap task(int pid) const;
    /** Ask it to end, or end it. Returns why not, or nothing. */
    Q_INVOKABLE QString end(int pid, bool force);

signals:
    void changed();
    void sampled();

private:
    void sample();
    void show();

    QList<Row> m_all, m_rows;
    QHash<int, QPair<quint64, qint64>> m_before;    // pid: started, ticks
    QHash<uint, QString> m_users;
    QElapsedTimer m_clock;
    QTimer m_timer;
    QString m_sort = QStringLiteral("cpu"), m_filter;
    bool m_down = true, m_mine = false;
};
