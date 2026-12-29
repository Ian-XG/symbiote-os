#pragma once

#include <QObject>
#include <QVariantList>

/*
 * Keyboard layout.
 *
 * The image booted on the US layout with no way to change it. On any other
 * keyboard that means the symbols are not where the keycaps say — and the
 * first place it bites is typing a Wi-Fi password, where the characters are
 * masked and the failure looks like a wrong password rather than a wrong
 * layout.
 *
 * labwc reads XKB_DEFAULT_LAYOUT from ~/.config/labwc/environment when it
 * starts, and again when it is told to look at its settings afresh, so a layout
 * is in use as soon as it is chosen.
 */
class KeyboardService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString layout READ layout NOTIFY changed)
    Q_PROPERTY(QVariantList layouts READ layouts NOTIFY changed)

public:
    explicit KeyboardService(QObject *parent = nullptr);

    QString layout() const { return m_active; }
    QVariantList layouts() const;

    Q_INVOKABLE void setLayout(const QString &code);

signals:
    void changed();

private:
    QString configPath() const;

    QString m_active;
};
