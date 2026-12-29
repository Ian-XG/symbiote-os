#include "KeyboardService.h"

#include <QFile>
#include <QDir>
#include <QProcess>
#include <QTextStream>
#include <QRegularExpression>

KeyboardService::KeyboardService(QObject *parent) : QObject(parent)
{
    // What the session started with: the one chosen in the installer, if any.
    m_active = qEnvironmentVariable("XKB_DEFAULT_LAYOUT");
    if (m_active.isEmpty())
        m_active = QStringLiteral("us");

    // What was chosen in Settings goes before it. "es,us" is the first of them.
    QFile f(configPath());
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        static const QRegularExpression re(
            QStringLiteral("^XKB_DEFAULT_LAYOUT=(.+)$"),
            QRegularExpression::MultilineOption);
        const auto m = re.match(QString::fromUtf8(f.readAll()));
        if (m.hasMatch())
            m_active = m.captured(1).trimmed();
    }
    m_active = m_active.section(QLatin1Char(','), 0, 0);
}

QVariantList KeyboardService::layouts() const
{
    /* A short list rather than the whole XKB database. Presenting four hundred
       layouts to somebody who wants their own keyboard to work is not help. */
    QList<QPair<QString, QString>> known = {
        {QStringLiteral("us"),    QStringLiteral("English (US)")},
        {QStringLiteral("latam"), QStringLiteral("Spanish (Latin America)")},
        {QStringLiteral("es"),    QStringLiteral("Spanish (Spain)")},
        {QStringLiteral("gb"),    QStringLiteral("English (UK)")},
        {QStringLiteral("fr"),    QStringLiteral("French")},
        {QStringLiteral("de"),    QStringLiteral("German")},
        {QStringLiteral("it"),    QStringLiteral("Italian")},
        {QStringLiteral("pt"),    QStringLiteral("Portuguese")},
        {QStringLiteral("br"),    QStringLiteral("Portuguese (Brazil)")},
        {QStringLiteral("ch"),    QStringLiteral("Swiss")},
        {QStringLiteral("be"),    QStringLiteral("Belgian")},
        {QStringLiteral("nl"),    QStringLiteral("Dutch")},
        {QStringLiteral("dk"),    QStringLiteral("Danish")},
        {QStringLiteral("no"),    QStringLiteral("Norwegian")},
        {QStringLiteral("se"),    QStringLiteral("Swedish")},
        {QStringLiteral("fi"),    QStringLiteral("Finnish")},
        {QStringLiteral("pl"),    QStringLiteral("Polish")},
        {QStringLiteral("cz"),    QStringLiteral("Czech")},
        {QStringLiteral("tr"),    QStringLiteral("Turkish")},
        {QStringLiteral("jp"),    QStringLiteral("Japanese")},
    };
    // The installer offers them all, so the one in use may not be here.
    if (std::none_of(known.cbegin(), known.cend(), [this](const auto &k) { return k.first == m_active; }))
        known.prepend({m_active, m_active.toUpper()});

    QVariantList out;
    for (const auto &k : known) {
        QVariantMap m;
        m["code"] = k.first;
        m["name"] = k.second;
        out.append(m);
    }
    return out;
}

QString KeyboardService::configPath() const
{
    return QDir::homePath() + QStringLiteral("/.config/labwc/environment");
}

void KeyboardService::setLayout(const QString &code)
{
    if (code.isEmpty())
        return;

    const QString path = configPath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    /* Rewrite only our own lines. The file is the compositor's environment and
       may hold anything else the session needs. */
    QStringList lines;
    QFile in(path);
    if (in.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString all = QString::fromUtf8(in.readAll());
        for (const QString &l : all.split(QLatin1Char('\n'))) {
            if (!l.startsWith(QLatin1String("XKB_DEFAULT_LAYOUT="))
                && !l.startsWith(QLatin1String("XKB_DEFAULT_VARIANT=")))
                lines << l;
        }
        in.close();
    }
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
        lines.removeLast();
    lines << QStringLiteral("XKB_DEFAULT_LAYOUT=%1").arg(code);
    /* The installer may have chosen a variant, which belongs to the layout it
       was chosen with. On another one it would mean something else, or nothing. */
    lines << QStringLiteral("XKB_DEFAULT_VARIANT=");

    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream ts(&out);
    ts << lines.join(QLatin1Char('\n')) << '\n';
    out.close();

    m_active = code;
    emit changed();
    QProcess::startDetached(QStringLiteral("labwc"), {QStringLiteral("--reconfigure")});
}
