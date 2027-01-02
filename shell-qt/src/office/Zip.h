#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

/* The container of .docx, .xlsx and .pptx.
 *
 * Reads only what it is asked for, and refuses what would unpack to more than
 * the machine can hold: these files arrive by mail. */
class Zip
{
public:
    /** Returns why not, or nothing. */
    QString open(const QString &path);
    /** The same of one that is in here already. */
    QString take(const QByteArray &all);
    QStringList names() const { return m_at.keys(); }
    bool has(const QString &name) const { return m_at.contains(name.toLower()); }
    QByteArray file(const QString &name) const;

    struct Part { QString name; QByteArray bytes; };
    static QByteArray pack(const QList<Part> &parts);

private:
    struct Entry { quint32 at, packed, size, crc; quint16 method; };
    QByteArray m_all;
    QHash<QString, Entry> m_at;
};

/** The relations of a part: id to { target, type }, with targets made absolute. */
struct Rel { QString target, type; bool outside = false; };
QHash<QString, Rel> relsOf(const Zip &zip, const QString &part);
/** "word/document.xml" and "../media/a.png" to "media/a.png". */
QString joinPart(const QString &from, const QString &target);
