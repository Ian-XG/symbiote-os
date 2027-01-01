#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

/** Which program opens what, in the kinds people think in. */
class Defaults : public QObject
{
    Q_OBJECT
    /** [{ kind, title, note, now, apps: [{ id, name }] }] */
    Q_PROPERTY(QVariantList kinds MEMBER m_kinds NOTIFY changed)

public:
    explicit Defaults(QObject *parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE void look();
    Q_INVOKABLE void choose(const QString &kind, const QString &id);

    /** The programs in what `gio mime` says, the one in use first. Sets `now`
     *  to that one, or to nothing. */
    static QStringList read(const QString &said, QString *now);

signals:
    void changed();

private:
    QVariantList m_kinds;
    bool m_looking = false;
};
