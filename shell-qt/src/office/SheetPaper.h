#pragma once

#include "SheetCore.h"

#include <QByteArray>

/** The whole book on paper, sheet after sheet. */
QByteArray pdfOf(SheetCore &book, QString *why);
