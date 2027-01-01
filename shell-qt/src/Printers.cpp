#include "Printers.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>

#include <algorithm>

static bool has(const char *program)
{
    return !QStandardPaths::findExecutable(QString::fromLatin1(program)).isEmpty()
        || !QStandardPaths::findExecutable(QString::fromLatin1(program), {QStringLiteral("/usr/sbin"), QStringLiteral("/sbin")}).isEmpty();
}

Printers::Printers(QObject *parent)
    : QObject(parent)
    , m_dir(qEnvironmentVariable("SYMBIOTE_PRINTING_DIR", QStringLiteral("/var/lib/symbiote-printing")))
{
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &Printers::readState);
    readState();
}

QString Printers::state() const
{
    if (!m_error.isEmpty())
        return QStringLiteral("failed");
    const QString s = m_said.value(QStringLiteral("state"));
    // Somebody may have installed it in a terminal and never been in Settings.
    if (s.isEmpty() || s == QLatin1String("on"))
        return has("cupsd") || qEnvironmentVariableIsSet("SYMBIOTE_PRINTING_DIR") ? (s.isEmpty() && !has("cupsd") ? QStringLiteral("off") : QStringLiteral("on"))
                                                                                  : QStringLiteral("off");
    return s;
}

void Printers::readState()
{
    if (m_watch.directories().isEmpty() && QFile::exists(m_dir))
        m_watch.addPath(m_dir);
    QMap<QString, QString> said;
    QFile f(m_dir + QStringLiteral("/state"));
    if (f.open(QIODevice::ReadOnly))
        for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n')))
            if (const int eq = line.indexOf(QLatin1Char('=')); eq > 0)
                said.insert(line.left(eq), line.mid(eq + 1));
    if (said == m_said)
        return;
    const QString before = state();
    m_said = said;
    emit changed();
    if (state() == QLatin1String("on") && before != QLatin1String("on"))
        look();
}

void Printers::turn(bool on)
{
    if (busy())
        return;
    m_error.clear();
    m_asked = true;
    emit changed();
    QDBusMessage ask = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
        QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartUnit"));
    ask << QStringLiteral("symbiote-printing@%1.service").arg(on ? QStringLiteral("on") : QStringLiteral("off")) << QStringLiteral("replace");
    auto *wait = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            m_asked = false;
            m_error = QStringLiteral("It could not be started: %1").arg(w->error().message());
            emit changed();
            return;
        }
        // What it says next comes from the folder, which the first run has just made.
        QTimer::singleShot(700, this, [this] {
            m_asked = false;
            readState();
            emit changed();
        });
    });
}

QVariantList Printers::read(const QString &names, const QString &first)
{
    // "Brother_HL_L2350DW permanent ipp://localhost/printers/…", one a line.
    const QString chosen = first.section(QLatin1Char(':'), 1).trimmed();
    QVariantList out;
    for (const QString &l : names.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QStringList w = l.simplified().split(QLatin1Char(' '));
        static const QRegularExpression shape(QStringLiteral("^[^/#\\s-][^/#\\s]*$"));
        if (!shape.match(w[0]).hasMatch())
            continue;
        QString title = w[0];
        title.replace(QLatin1Char('_'), QLatin1Char(' '));
        out << QVariantMap{{"name", w[0]}, {"title", title.simplified()}, {"here", w.value(1) != QLatin1String("network")}, {"first", w[0] == chosen}};
    }
    if (out.size() == 1) {      // there is nothing to choose
        QVariantMap only = out[0].toMap();
        only["first"] = true;
        out[0] = only;
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("first").toBool() > b.toMap().value("first").toBool(); });
    return out;
}

void Printers::look()
{
    if (m_looking || !has("lpstat"))
        return;
    m_looking = true;
    emit listChanged();
    auto *p = new QProcess(this);
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    e.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p->setProcessEnvironment(e);
    const auto over = [this, p] {
        p->disconnect();
        p->deleteLater();
        const QString said = QString::fromUtf8(p->readAllStandardOutput());
        m_list = read(said.section(QStringLiteral("\n--\n"), 0, 0), said.section(QStringLiteral("\n--\n"), 1));
        m_looking = false;
        emit listChanged();
    };
    connect(p, &QProcess::finished, this, over);
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError why) { if (why == QProcess::FailedToStart) over(); });
    p->start(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral("timeout 15 lpstat -l -e; echo; echo --; timeout 5 lpstat -d")});
}

void Printers::prefer(const QString &name)
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] { p->deleteLater(); look(); });
    p->start(QStringLiteral("lpoptions"), {QStringLiteral("-d"), name});
}

void Printers::setUp() { QProcess::startDetached(QStringLiteral("system-config-printer"), {}); }

void Printers::testPage(const QString &name)
{
    for (const char *page : {"/usr/share/cups/data/default-testpage.pdf", "/usr/share/cups/data/testprint"})
        if (QFile::exists(QString::fromLatin1(page))) {
            QProcess::startDetached(QStringLiteral("lp"), {QStringLiteral("-d"), name, QStringLiteral("-t"), QStringLiteral("Test page"), QString::fromLatin1(page)});
            return;
        }
}

QString Printers::pages(const QString &said)
{
    QString s = said;
    s.remove(QRegularExpression(QStringLiteral("\\s")));
    static const QRegularExpression shape(QStringLiteral("^\\d{1,5}(-\\d{1,5})?([,;]\\d{1,5}(-\\d{1,5})?)*$"));
    s.replace(QLatin1Char(';'), QLatin1Char(','));
    return shape.match(s).hasMatch() ? s : QString();
}

QStringList Printers::options(const QVariantMap &how)
{
    QStringList out;
    const QString printer = how.value("printer").toString();
    if (!printer.isEmpty())
        out << QStringLiteral("-d") << printer;
    const int copies = qBound(1, how.value("copies", 1).toInt(), 999);
    if (copies > 1)
        out << QStringLiteral("-n") << QString::number(copies) << QStringLiteral("-o") << QStringLiteral("collate=true");
    const QString which = pages(how.value("pages").toString());
    if (!which.isEmpty())
        out << QStringLiteral("-P") << which;
    if (how.contains("both"))
        out << QStringLiteral("-o")
            << (!how.value("both").toBool() ? QStringLiteral("sides=one-sided")
                : how.value("landscape").toBool() ? QStringLiteral("sides=two-sided-short-edge") : QStringLiteral("sides=two-sided-long-edge"));
    if (how.value("grey").toBool())
        out << QStringLiteral("-o") << QStringLiteral("print-color-mode=monochrome");
    return out;
}

QString Printers::send(const QString &file, const QString &title, const QVariantMap &how)
{
    if (!has("lp"))
        return QStringLiteral("Printing is off. Settings → Printers turns it on");
    QProcess p;
    p.start(QStringLiteral("lp"), options(how) << QStringLiteral("-t") << title << QStringLiteral("--") << file);
    if (!p.waitForFinished(20000) || p.exitCode())
        return QStringLiteral("The printer did not take it: ") + QString::fromLocal8Bit(p.readAllStandardError()).section(QLatin1Char('\n'), 0, 0).trimmed().left(200);
    return {};
}

QString Printers::sendPicture(const QString &file, const QVariantMap &how)
{
    QImageReader r(file);
    r.setAutoTransform(true);
    r.setDecideFormatFromContent(true);
    const QImage im = r.read();
    if (im.isNull())
        return QStringLiteral("The picture could not be read");
    QTemporaryFile f;
    if (!f.open())
        return QStringLiteral("There is no room to prepare it");
    {
        QPdfWriter pdf(&f);
        // What people have in the tray: letter in most of America, A4 elsewhere.
        pdf.setPageSize(QPageSize(QLocale::system().measurementSystem() == QLocale::ImperialUSSystem ? QPageSize::Letter : QPageSize::A4));
        pdf.setPageOrientation(im.width() > im.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
        pdf.setPageMargins(QMarginsF(8, 8, 8, 8), QPageLayout::Millimeter);
        pdf.setResolution(300);
        QPainter g(&pdf);
        const QRect page(0, 0, pdf.width(), pdf.height());
        QRect to(QPoint(), im.size().scaled(page.size(), Qt::KeepAspectRatio));
        to.moveCenter(page.center());
        g.setRenderHint(QPainter::SmoothPixmapTransform);
        g.drawImage(to, im);
    }
    f.flush();
    return send(f.fileName(), QFileInfo(file).fileName(), how);
}
