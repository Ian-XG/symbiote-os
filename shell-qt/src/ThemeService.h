#pragma once

#include <QObject>
#include <QProcess>

/*
 * Light or dark, for everything that is not the shell.
 *
 * The shell repaints itself; the title bars, Files, the terminal, the browser
 * and the lock screen are other programs with settings of their own, and
 * symbiote-theme writes them all. It does nothing when they already agree, so
 * asking on every start is cheap.
 */
class ThemeService : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    Q_INVOKABLE void apply(bool dark)
    {
        QProcess::startDetached(QStringLiteral("symbiote-theme"),
                                {dark ? QStringLiteral("dark") : QStringLiteral("light")});
    }
};
