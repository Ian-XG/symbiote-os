#pragma once

#include <QByteArray>
#include <QVariant>

/** What is in a property list of a Mac, in the binary form: maps, lists, words,
    numbers, dates (as seconds since 1970) and bytes. Nothing if it is broken. */
QVariant readPlist(const QByteArray &file);
