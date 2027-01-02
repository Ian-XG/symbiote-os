#pragma once

#include "Fetch.h"

#include <QObject>
#include <QProcess>
#include <QVariantList>

/* Books to have when there is no network: Wikipedia, medicine, repairs. They are
 * ZIM files from the Kiwix library, kept in one folder and read in the browser
 * from this computer itself: see symbiote-library. */
class Shelf : public QObject
{
    Q_OBJECT
    /** What can be had: [{ id, name, title, about, lang, kind, size, url, date, pictures, here, file }] */
    Q_PROPERTY(QVariantList found READ found NOTIFY changed)
    /** What is here: [{ title, file, size }] */
    Q_PROPERTY(QVariantList mine READ mine NOTIFY changed)
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    Q_PROPERTY(QString error MEMBER m_error NOTIFY changed)
    /** When the list was brought, or "" */
    Q_PROPERTY(QString since READ since NOTIFY changed)
    Q_PROPERTY(QVariantMap jobs READ jobs NOTIFY jobsChanged)
    Q_PROPERTY(QString folder READ folder CONSTANT)

public:
    struct Book { QString id, name, title, about, lang, kind, url, date; qint64 size = 0; bool pictures = false; };

    explicit Shelf(QObject *parent = nullptr);

    QVariantList found() const;
    QVariantList mine() const;
    bool asking() const { return m_curl.state() != QProcess::NotRunning; }
    QString since() const;
    QVariantMap jobs() const { return m_fetch.jobs(); }
    static QString folder();

    /** Brings the list. */
    Q_INVOKABLE void ask();
    /** "" is the chosen few; `lang` as "eng" or "" for any. */
    Q_INVOKABLE void search(const QString &words, const QString &lang);
    Q_INVOKABLE QString get(const QString &id);
    Q_INVOKABLE void stop(const QString &id) { m_fetch.stop(id); }
    Q_INVOKABLE void forget(const QString &id);
    Q_INVOKABLE QString remove(const QString &file);
    /** One that came another way, as on a stick. */
    Q_INVOKABLE QString take(const QString &file);
    /** Has it served here, and where to look. Says so with opened() or error. */
    Q_INVOKABLE void read(const QString &file);
    Q_INVOKABLE double room() const { return double(Fetch::room(folder() + QStringLiteral("/x"))); }

    static QList<Book> parse(const QByteArray &feed);

signals:
    void changed();
    void jobsChanged();
    void opened(const QString &url);
    void failed(const QString &why);
    void said(const QString &what);

private:
    static QString list();
    static QString fileOf(const Book &b) { return b.url.section(u'/', -1); }
    const Book *one(const QString &id) const;
    void load();

    QList<Book> m_all;
    QString m_words, m_lang, m_error;
    QProcess m_curl;
    Fetch m_fetch;
};
