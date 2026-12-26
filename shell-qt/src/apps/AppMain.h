#pragma once

#include <QGuiApplication>
#include <QStringList>

/** Whether this is run as one of the desktop's own programs, and which. */
QString appWanted(int argc, char **argv);
int runApp(QGuiApplication &app, const QString &name, const QStringList &args);
