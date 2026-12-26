#pragma once

#include "OfficeFile.h"

class Deck : public OfficeFile
{
    Q_OBJECT
public:
    using OfficeFile::OfficeFile;
    QString ending() const override { return QStringLiteral(".pptx"); }

protected:
    QString read(const QString &path, QStringList *losses) override;
    QByteArray bytes(const QString &path, QString *why) override;
};
