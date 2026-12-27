#include "Scan.h"

#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>

static constexpr qsizetype MOST_KEPT = 64 << 20;

Scan::~Scan()
{
    if (m_nmap) {
        m_nmap->disconnect(this);
        m_nmap->terminate();
        if (!m_nmap->waitForFinished(1500)) {
            m_nmap->kill();
            m_nmap->waitForFinished(500);
        }
    }
}

bool Scan::installed() const { return !QStandardPaths::findExecutable(QStringLiteral("nmap")).isEmpty(); }

static QStringList split(const QString &targets)
{
    // Commas are nmap's own inside an address (10.0.0.1,5): only spaces part.
    return targets.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
}

QString Scan::wrong(const QString &targets, const QString &ports) const
{
    const QStringList all = split(targets);
    if (all.isEmpty())
        return QStringLiteral("Say what to scan: an address, a name or a network");
    if (all.size() > 64)
        return QStringLiteral("That is more than 64 targets");
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_\\[][A-Za-z0-9_.:,/*%\\-\\[\\]]*$"));
    for (const QString &t : all)
        if (!ok.match(t).hasMatch() || t.size() > 255)
            return QStringLiteral("\"%1\" is not an address, a name or a network").arg(t.left(40));
    static const QRegularExpression list(QStringLiteral("^[0-9]+(-[0-9]+)?(,[0-9]+(-[0-9]+)?)*$"));
    if (!ports.trimmed().isEmpty()) {
        if (!list.match(ports.trimmed()).hasMatch())
            return QStringLiteral("Ports are written like 22,80,8000-8100");
        for (const QString &p : ports.trimmed().split(QRegularExpression(QStringLiteral("[-,]"))))
            if (p.toULongLong() > 65535)
                return QStringLiteral("Ports go up to 65535");
    }
    return {};
}

QStringList Scan::arguments(const QString &targets, const QString &kind, const QString &ports) const
{
    QStringList a;
    if (kind == QLatin1String("find")) a << "-sn";
    else if (kind == QLatin1String("services")) a << "-sV";
    else if (kind == QLatin1String("deep")) a << "-sV" << "-sC" << "-p-";
    else if (kind == QLatin1String("weak")) a << "-sV" << "--script" << "vuln";
    else a << "-F";
    const QString p = ports.trimmed();
    if (!p.isEmpty() && kind != QLatin1String("find")) {
        a.removeAll(QStringLiteral("-F"));
        a.removeAll(QStringLiteral("-p-"));
        a << "-p" << p;
    }
    if (targets.contains(QLatin1Char(':')))
        a << "-6";
    a << "-T4";
    return a + split(targets);
}

QString Scan::command(const QString &targets, const QString &kind, const QString &ports) const
{
    return QStringLiteral("nmap ") + arguments(targets, kind, ports).join(QLatin1Char(' '));
}

void Scan::start(const QString &targets, const QString &kind, const QString &ports)
{
    if (m_nmap)
        return;
    m_error = wrong(targets, ports);
    if (!m_error.isEmpty()) {
        emit changed();
        return;
    }
    m_hosts.clear();
    m_host.clear(), m_port.clear(), m_ports.clear();
    m_raw.clear(), m_summary.clear();
    m_xml.clear();
    m_portion = 0;
    m_stopped = m_inPort = false;
    m_doing = QStringLiteral("Starting");

    auto *p = new QProcess(this);
    m_nmap = p;
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] { feed(p->readAllStandardOutput()); });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus how) {
        feed(p->readAllStandardOutput());
        const QString said = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
        m_nmap = nullptr;
        p->deleteLater();
        if (m_stopped)
            m_summary = QStringLiteral("Stopped. What was found so far is kept");
        else if (how != QProcess::NormalExit || code != 0)
            m_error = said.isEmpty() ? QStringLiteral("nmap ended with an error")
                                     : said.section(QLatin1Char('\n'), 0, 0);
        else if (m_hosts.isEmpty())
            m_summary = QStringLiteral("Nothing answered") +
                (said.isEmpty() ? QString() : QStringLiteral(". ") + said.section(QLatin1Char('\n'), 0, 0));
        m_doing.clear();
        m_portion = 0;
        emit changed();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_nmap = nullptr;
        p->deleteLater();
        m_doing.clear();
        m_error = QStringLiteral("nmap is not installed");
        emit changed();
    });
    p->setStandardInputFile(QProcess::nullDevice());
    p->start(QStringLiteral("nmap"), QStringList{"-oX", "-", "--stats-every", "1s", "--noninteractive"}
                                         + arguments(targets, kind, ports));
    emit changed();
    emit hostsChanged();
}

void Scan::stop()
{
    if (!m_nmap)
        return;
    m_stopped = true;
    m_nmap->terminate();
}

/* Read as it is written, so that each machine turns up when it is done and not
   when they all are. */
void Scan::feed(const QByteArray &xml)
{
    if (xml.isEmpty())
        return;
    if (m_raw.size() < MOST_KEPT)
        m_raw += xml;
    m_xml.addData(xml);
    bool hosts = false;
    while (!m_xml.atEnd()) {
        const auto t = m_xml.readNext();
        const auto a = [this](const char *n) { return m_xml.attributes().value(QLatin1String(n)).toString(); };
        const auto name = m_xml.name();
        if (t == QXmlStreamReader::StartElement) {
            if (name == QLatin1String("taskprogress")) {
                m_portion = qBound(0.0, a("percent").toDouble() / 100, 1.0);
                m_doing = a("task");
            } else if (name == QLatin1String("taskbegin")) {
                m_portion = 0;
                m_doing = a("task");
            } else if (name == QLatin1String("host")) {
                m_host.clear();
                m_ports.clear();
            } else if (name == QLatin1String("status")) {
                m_host["state"] = a("state");
            } else if (name == QLatin1String("address")) {
                if (a("addrtype") == QLatin1String("mac")) {
                    m_host["mac"] = a("addr");
                    m_host["vendor"] = a("vendor");
                } else {
                    m_host["address"] = a("addr");
                }
            } else if (name == QLatin1String("hostname") && m_host.value("name").toString().isEmpty()) {
                m_host["name"] = a("name");
            } else if (name == QLatin1String("port")) {
                m_inPort = true;
                m_port = {{"port", a("portid").toInt()}, {"proto", a("protocol")}, {"state", ""},
                          {"service", ""}, {"version", ""}, {"notes", ""}};
            } else if (name == QLatin1String("state") && m_inPort) {
                m_port["state"] = a("state");
            } else if (name == QLatin1String("service") && m_inPort) {
                m_port["service"] = (a("tunnel") == QLatin1String("ssl") ? QStringLiteral("ssl/") : QString()) + a("name");
                m_port["version"] = QStringList{a("product"), a("version"), a("extrainfo")}
                                        .join(QLatin1Char(' ')).simplified();
            } else if (name == QLatin1String("script")) {
                // Other people's servers wrote this. It is shown as plain text only.
                const QString note = a("id") + QStringLiteral(": ") + a("output").trimmed();
                QVariantMap &to = m_inPort ? m_port : m_host;
                const QString had = to.value("notes").toString();
                if (had.size() < 20000)
                    to["notes"] = had.isEmpty() ? note : had + QLatin1Char('\n') + note;
            } else if (name == QLatin1String("osmatch") && m_host.value("os").toString().isEmpty()) {
                m_host["os"] = a("name");
            } else if (name == QLatin1String("finished")) {
                m_summary = QStringLiteral("Took %1 s").arg(a("elapsed"));
            } else if (name == QLatin1String("hosts")) {
                m_summary = QStringLiteral("%1 of %2 answered. ").arg(a("up"), a("total")) + m_summary;
            }
        } else if (t == QXmlStreamReader::EndElement) {
            if (name == QLatin1String("port")) {
                m_inPort = false;
                m_ports.append(m_port);
            } else if (name == QLatin1String("host") && m_host.value("state") != QLatin1String("down")) {
                m_host["ports"] = m_ports;
                int open = 0;
                for (const QVariant &p : std::as_const(m_ports))
                    open += p.toMap().value("state") == QLatin1String("open");
                m_host["open"] = open;
                for (const char *k : {"name", "vendor", "mac", "os", "notes", "address"})
                    if (!m_host.contains(QLatin1String(k)))
                        m_host[QLatin1String(k)] = QString();
                m_hosts.append(m_host);
                hosts = true;
            }
        }
    }
    emit changed();
    if (hosts)
        emit hostsChanged();
}

QString Scan::ownNetwork() const
{
    // The way out, and then the network it goes through.
    QFile f(QStringLiteral("/proc/net/route"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QString by;
    QList<QStringList> rows;
    for (const QByteArray &l : f.readAll().split('\n')) {
        const QStringList c = QString::fromLatin1(l).simplified().split(QLatin1Char(' '));
        if (c.size() < 8 || c[0] == QLatin1String("Iface"))
            continue;
        rows.append(c);
        if (by.isEmpty() && c[1] == QLatin1String("00000000") && c[7] == QLatin1String("00000000"))
            by = c[0];
    }
    for (const QStringList &c : std::as_const(rows)) {
        const quint32 mask = qFromBigEndian(qToLittleEndian(c[7].toUInt(nullptr, 16)));
        const quint32 net = qFromBigEndian(qToLittleEndian(c[1].toUInt(nullptr, 16)));
        if ((!by.isEmpty() && c[0] != by) || net == 0 || mask == 0 || (net >> 16) == 0xa9fe)
            continue;
        return QStringLiteral("%1.%2.%3.%4/%5").arg(net >> 24).arg(net >> 16 & 255).arg(net >> 8 & 255)
            .arg(net & 255).arg(qPopulationCount(mask));
    }
    return {};
}

QString Scan::save(const QString &path) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(m_raw) != m_raw.size() || !f.commit())
        return QStringLiteral("Not saved. ") + f.errorString();
    return {};
}
