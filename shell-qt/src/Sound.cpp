#include "Sound.h"

#include "daily/Tones.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <cmath>

static QString s(const char *t) { return QString::fromLatin1(t); }

/* PipeWire keeps how much the wave is multiplied by; people are shown the cube
   root of that, which is nearer to how loud it sounds. wpctl does the same. */
static void loudness(const QJsonObject &info, QVariantMap &out)
{
    const QJsonObject p = info[s("params")][s("Props")][0].toObject();
    const QJsonArray each = p[s("channelVolumes")].toArray();
    double v = each.isEmpty() ? p[s("volume")].toDouble(1) : 0;
    for (const QJsonValue &c : each)
        v = qMax(v, c.toDouble());
    out.insert(s("volume"), qRound(std::cbrt(v) * 100));
    out.insert(s("muted"), p[s("mute")].toBool());
}

QVariantMap Sound::read(const QByteArray &json)
{
    const QJsonArray all = QJsonDocument::fromJson(json).array();
    QString sink, source;
    QHash<int, QJsonObject> devices;
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        const QString type = o[s("type")].toString();
        if (type.endsWith(QLatin1String(":Metadata")) && o[s("props")][s("metadata.name")].toString() == QLatin1String("default")) {
            for (const QJsonValue &m : o[s("metadata")].toArray()) {
                if (m[s("key")].toString() == QLatin1String("default.audio.sink")) sink = m[s("value")][s("name")].toString();
                if (m[s("key")].toString() == QLatin1String("default.audio.source")) source = m[s("value")][s("name")].toString();
            }
        } else if (type.endsWith(QLatin1String(":Device"))
                   && o[s("info")][s("props")][s("media.class")].toString() == QLatin1String("Audio/Device")) {
            devices.insert(o[s("id")].toInt(), o[s("info")].toObject());
        }
    }

    const auto number = [](const QJsonValue &v) { return v.isString() ? v.toString().toInt() : v.toInt(-1); };
    QVariantList outputs, inputs, programs, cards;
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        if (!o[s("type")].toString().endsWith(QLatin1String(":Node")))
            continue;
        const QJsonObject info = o[s("info")].toObject(), p = info[s("props")].toObject();
        const QString kind = p[s("media.class")].toString(), name = p[s("node.name")].toString();
        QVariantMap it{{"id", o[s("id")].toInt()}, {"name", name}};
        loudness(info, it);
        if (kind == QLatin1String("Stream/Output/Audio")) {
            const QString app = p[s("application.name")].toString();
            it.insert(s("title"), app.isEmpty() ? name : app);
            it.insert(s("what"), p[s("media.name")].toString());
            programs.append(it);
            continue;
        }
        const bool out = kind == QLatin1String("Audio/Sink") || kind == QLatin1String("Audio/Duplex");
        const bool in = kind == QLatin1String("Audio/Source") || kind == QLatin1String("Audio/Duplex") || kind == QLatin1String("Audio/Source/Virtual");
        // What the sound system keeps for when there is nothing: no card was found.
        if ((!out && !in) || name == QLatin1String("auto_null"))
            continue;
        const QString title = p[s("node.description")].toString();
        it.insert(s("title"), title.isEmpty() ? name : title);
        const int card = number(p[s("device.id")]);
        it.insert(s("card"), card);
        const auto ways = [&](const QString &direction) {
            QVariantList list;
            const QJsonObject params = devices.value(card)[s("params")].toObject();
            const int mine = number(p[s("card.profile.device")]);
            int now = -1;
            for (const QJsonValue &r : params[s("Route")].toArray())
                if (r[s("direction")].toString() == direction && (mine < 0 || r[s("device")].toInt(-1) == mine))
                    now = r[s("index")].toInt();
            for (const QJsonValue &r : params[s("EnumRoute")].toArray()) {
                bool here = mine < 0;
                for (const QJsonValue &d : r[s("devices")].toArray())
                    here = here || d.toInt() == mine;
                if (r[s("direction")].toString() == direction && here)
                    list.append(QVariantMap{{"index", r[s("index")].toInt()}, {"title", r[s("description")].toString()},
                                            {"device", mine}, {"on", r[s("index")].toInt() == now},
                                            {"plugged", r[s("available")].toString() != QLatin1String("no")}});
            }
            return list;
        };
        if (out) {
            it.insert(s("first"), name == sink);
            it.insert(s("ways"), ways(s("Output")));
            outputs.append(it);
        }
        if (in) {
            it.insert(s("first"), name == source);
            it.insert(s("ways"), ways(s("Input")));
            inputs.append(it);
        }
    }

    for (auto d = devices.cbegin(); d != devices.cend(); ++d) {
        const QJsonObject p = d.value()[s("props")].toObject(), params = d.value()[s("params")].toObject();
        QVariantList modes;
        for (const QJsonValue &m : params[s("EnumProfile")].toArray())
            if (m[s("available")].toString() != QLatin1String("no"))
                modes.append(QVariantMap{{"index", m[s("index")].toInt()}, {"title", m[s("description")].toString()}});
        cards.append(QVariantMap{{"id", d.key()}, {"title", p[s("device.description")].toString()},
                                 {"now", params[s("Profile")][0][s("index")].toInt(-1)}, {"modes", modes}});
    }
    std::sort(cards.begin(), cards.end(), [](const QVariant &a, const QVariant &b) { return a.toMap()[s("id")].toInt() < b.toMap()[s("id")].toInt(); });
    return {{"outputs", outputs}, {"inputs", inputs}, {"programs", programs}, {"cards", cards}};
}

Sound::Sound(QObject *parent) : QObject(parent)
{
    m_again.setInterval(1500);
    connect(&m_again, &QTimer::timeout, this, &Sound::look);
    connect(&m_ask, &QProcess::finished, this, [this](int code) {
        const QByteArray said = m_ask.readAllStandardOutput();
        const QVariantMap r = read(said);
        const bool alive = code == 0 && !said.isEmpty();
        const QVariantList o = r.value(s("outputs")).toList(), i = r.value(s("inputs")).toList(),
                           p = r.value(s("programs")).toList(), c = r.value(s("cards")).toList();
        if (alive == m_alive && o == m_outputs && i == m_inputs && p == m_programs && c == m_cards)
            return;
        m_alive = alive; m_outputs = o; m_inputs = i; m_programs = p; m_cards = c;
        emit changed();
    });
    connect(&m_ask, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_alive) { m_alive = false; emit changed(); }
    });
    connect(&m_mic, &QProcess::readyReadStandardOutput, this, &Sound::hear);
}

Sound::~Sound()
{
    for (QProcess *p : {&m_ask, &m_mic, &m_test}) {
        p->disconnect(this);
        if (p->state() != QProcess::NotRunning) { p->kill(); p->waitForFinished(300); }
    }
}

void Sound::setWatching(bool on)
{
    if (on == m_watching)
        return;
    m_watching = on;
    if (on) { look(); m_again.start(); } else { m_again.stop(); setListening(false); }
    emit watchingChanged();
}

void Sound::look()
{
    if (m_ask.state() == QProcess::NotRunning)
        m_ask.start(s("pw-dump"), {s("--no-colors")});
}

void Sound::act(const QString &tool, const QStringList &args)
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] { p->deleteLater(); look(); });
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) p->deleteLater(); });
    p->start(tool, args);
}

void Sound::use(int id) { act(s("wpctl"), {s("set-default"), QString::number(id)}); }
void Sound::setVolume(int id, int percent) { act(s("wpctl"), {s("set-volume"), QString::number(id), QStringLiteral("%1%").arg(qBound(0, percent, 100))}); }
void Sound::mute(int id, bool on) { act(s("wpctl"), {s("set-mute"), QString::number(id), on ? s("1") : s("0")}); }
void Sound::setMode(int card, int index) { act(s("wpctl"), {s("set-profile"), QString::number(card), QString::number(index)}); }

void Sound::setWay(int card, int index)
{
    for (const QVariantList &list : {m_outputs, m_inputs})
        for (const QVariant &v : list)
            for (const QVariant &w : v.toMap().value(s("ways")).toList())
                if (v.toMap().value(s("card")).toInt() == card && w.toMap().value(s("index")).toInt() == index)
                    return act(s("pw-cli"), {s("set-param"), QString::number(card), s("Route"),
                        QStringLiteral("{ index: %1, device: %2, save: true }").arg(index).arg(w.toMap().value(s("device")).toInt())});
}

void Sound::setTrying(const QString &what)
{
    if (what == m_trying)
        return;
    m_trying = what;
    emit tryingChanged();
}

void Sound::tryOut(const QString &side)
{
    if (!m_trying.isEmpty())
        return;
    const QString file = Tones::side(side == QLatin1String("right"));
    setTrying(side);
    m_test.disconnect(this);
    connect(&m_test, &QProcess::finished, this, [this] { setTrying({}); });
    connect(&m_test, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) setTrying({}); });
    m_test.start(s("pw-play"), {file});
}

void Sound::tryIn()
{
    if (!m_trying.isEmpty())
        return;
    const QString file = Tones::folder() + s("heard.wav");
    QDir().mkpath(Tones::folder());
    QFile::remove(file);
    setTrying(s("recording"));
    m_test.disconnect(this);
    connect(&m_test, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) setTrying({}); });
    connect(&m_test, &QProcess::finished, this, [this, file] {
        if (m_trying == QLatin1String("recording") && QFile::exists(file)) {
            setTrying(s("playing"));
            m_test.start(s("pw-play"), {file});
        } else {
            QFile::remove(file);        // somebody's voice is not left lying about
            setTrying({});
        }
    });
    m_test.start(s("pw-record"), {s("--channels"), s("1"), file});
    // Asked to end, it finishes the file first.
    QTimer::singleShot(3000, &m_test, [this] { if (m_trying == QLatin1String("recording")) m_test.terminate(); });
}

// ── how loud it is at the microphone ───────────────────────────

void Sound::setListening(bool on)
{
    if (on == m_listening)
        return;
    m_listening = on;
    if (on) {
        m_mic.start(s("pw-record"), {s("--format"), s("s16"), s("--rate"), s("16000"), s("--channels"), s("1"), s("--latency"), s("60ms"), s("--raw"), s("-")});
    } else {
        m_mic.kill();
        m_mic.waitForFinished(300);
        m_level = 0;
        emit levelChanged();
    }
    emit listeningChanged();
}

void Sound::hear()
{
    const QByteArray b = m_mic.readAllStandardOutput();
    const qsizetype n = b.size() / 2;
    if (n < 64)
        return;
    double sum = 0;
    for (qsizetype i = 0; i < n; ++i) {
        const double v = qFromLittleEndian<qint16>(b.constData() + i * 2) / 32768.0;
        sum += v * v;
    }
    // From -60 dB, a quiet room, to 0. It falls slower than it rises, to be seen.
    const double db = 10 * std::log10(sum / double(n) + 1e-9);
    const double now = qBound(0.0, (db + 60) / 55, 1.0);
    m_level = now > m_level ? now : m_level * 0.82 + now * 0.18;
    emit levelChanged();
}
