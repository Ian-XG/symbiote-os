#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantList>

/* The fonts there are, one that came in a file, and putting it in.
 *
 * fontconfig says what there is and in which files, for it is what every
 * program asks. One's own go in ~/.local/share/fonts, which needs nobody's
 * password; those of the system are only looked at. */
class Fonts : public QObject
{
    Q_OBJECT
    /** { family, face, mono, mine, styles: [name], files: [path] }, by name. */
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QString search MEMBER m_search WRITE setSearch NOTIFY changed)
    /** "", "mine" or "mono" */
    Q_PROPERTY(QString only MEMBER m_only WRITE setOnly NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    /** Files are being looked at, and not what the system has. */
    Q_PROPERTY(bool visiting MEMBER m_visiting NOTIFY changed)

public:
    explicit Fonts(QObject *parent = nullptr);

    struct Face { QString family, file, face; QStringList styles, files; bool mono = false, mine = false; };

    QVariantList all() const;
    int count() const { return int(m_faces.size()); }
    void setSearch(const QString &s) { if (s != m_search) { m_search = s; emit changed(); } }
    void setOnly(const QString &s) { if (s != m_only) { m_only = s; emit changed(); } }

    /** Everything the system has. */
    Q_INVOKABLE void read();
    /** Only what these files have. How many of them were fonts. */
    Q_INVOKABLE int visit(const QStringList &files);
    /** Does the system have it already, the same? */
    Q_INVOKABLE bool has(const QString &family) const;
    /** Why not, or nothing. */
    Q_INVOKABLE QString install(const QStringList &files);
    Q_INVOKABLE QString remove(const QString &family);
    Q_INVOKABLE static bool isFont(const QString &file);
    /** What can be written with it, as text, a page of it at a time. */
    Q_INVOKABLE QStringList letters(const QString &face, const QString &style) const;
    /** [[what, which]]: who made it, and under which terms. */
    Q_INVOKABLE static QVariantList about(const QString &file);
    static QString home();
    static QList<Face> parse(const QByteArray &list, const QString &mine);

signals:
    void changed();

private:
    static QByteArray ask(const QString &program, const QStringList &args);
    QList<Face> m_faces;
    QString m_search, m_only;
    bool m_visiting = false;
    QHash<QString, QStringList> m_lent;     // what this window alone has: file, and its families
};
