#pragma once
#include <QDBusConnection>
#include <QObject>
#include <QProcess>
#include <QUrl>

/* "Show it in its folder", as Firefox and others ask for it. They ask over
 * D-Bus, and without an answer they open the folder with nothing selected, or
 * start Nautilus, which answers to the same name. */
class FileManagerService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")

public:
    explicit FileManagerService(QObject *parent = nullptr) : QObject(parent)
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.registerObject(QStringLiteral("/org/freedesktop/FileManager1"), this, QDBusConnection::ExportScriptableSlots))
            bus.registerService(QStringLiteral("org.freedesktop.FileManager1"));
    }

public slots:
    Q_SCRIPTABLE void ShowItems(const QStringList &uris, const QString &) { show(uris, true); }
    Q_SCRIPTABLE void ShowItemProperties(const QStringList &uris, const QString &) { show(uris, true); }
    Q_SCRIPTABLE void ShowFolders(const QStringList &uris, const QString &)
    {
        for (const QString &u : uris.mid(0, 5))
            show({u}, false);
    }

private:
    static void show(const QStringList &uris, bool select)
    {
        QStringList args{QStringLiteral("files")};
        if (select)
            args << QStringLiteral("--select");
        for (const QString &u : uris) {
            const QUrl url(u);
            if (url.isLocalFile())
                args << url.toLocalFile();
        }
        if (args.size() > (select ? 2 : 1))
            QProcess::startDetached(QStringLiteral("symbiote-app"), args);
    }
};
