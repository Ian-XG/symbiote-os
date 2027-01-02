#include "Models.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <algorithm>
#include <sys/stat.h>

static QString s(const char *t) { return QString::fromLatin1(t); }
static QJsonObject json(const QByteArray &d) { return QJsonDocument::fromJson(d).object(); }

QString Models::base() { return qEnvironmentVariable("SYMBIOTE_MODELS_AT", s("http://127.0.0.1:11434")); }
QString Models::folder() { return qEnvironmentVariable("OLLAMA_MODELS", QDir::homePath() + s("/.ollama/models")); }

/* Each was asked for in Ollama's registry on 2 January 2027, and the sizes are
 * the ones it gave: models, what reads pictures and the rest. */
QVariantList Models::chosen()
{
    struct Size { const char *tag, *quant; qint64 bytes; };
    struct One { const char *group, *title, *name, *about, *params, *licence; QList<Size> sizes; };
    static const QList<One> all = {
        {"Small, for any computer", "Gemma 3, 270M", "gemma3", "The smallest worth trying. Knows little", "270 M", "Gemma Terms", {{"270m", "Q8", 291554440}}},
        {"Small, for any computer", "Qwen 3, 0.6B", "qwen3", "Small and quick", "0.75 B", "Apache 2.0", {{"0.6b", "Q4_K_M", 522653277}, {"0.6b-q8_0", "Q8", 832291421}}},
        {"Small, for any computer", "Llama 3.2, 1B", "llama3.2", "To write and sum up, in several languages", "1.2 B", "Llama 3.2", {{"1b-instruct-q4_K_M", "Q4_K_M", 807709300}, {"1b", "Q8", 1321097844}}},
        {"Small, for any computer", "Qwen 3.5, 2B", "qwen3.5", "Reads pictures too", "1.9 B", "Apache 2.0", {{"2b-q4_K_M", "Q4_K_M", 1945781181}, {"2b", "Q8", 2683396637}}},
        {"For 8 GB of memory", "Llama 3.2, 3B", "llama3.2", "To write and sum up, in several languages", "3.2 B", "Llama 3.2", {{"3b-instruct-q3_K_M", "Q3_K_M", 1687174260}, {"3b", "Q4_K_M", 2019392628}, {"3b-instruct-q8_0", "Q8", 3421914228}}},
        {"For 8 GB of memory", "Granite 4.1, 3B", "granite4.1", "From IBM, for documents and tasks", "3.4 B", "Apache 2.0", {{"3b", "Q4_K_M", 2099519864}, {"3b-q8_0", "Q8", 3619709304}}},
        {"For 8 GB of memory", "Ministral 3, 3B", "ministral-3", "From Mistral. Reads pictures too", "3.8 B", "Apache 2.0", {{"3b", "Q4_K_M", 2953840294}, {"3b-instruct-2512-q8_0", "Q8", 4468901542}}},
        {"For 8 GB of memory", "Qwen 3.5, 4B", "qwen3.5", "A good one to begin with. Reads pictures too", "4.2 B", "Apache 2.0", {{"4b", "Q4_K_M", 3324173757}, {"4b-q8_0", "Q8", 5157983677}}},
        {"For 16 GB of memory", "Gemma 4, E4B", "gemma4", "From Google. Reads pictures too", "7.5 B", "Apache 2.0", {{"e4b-it-qat", "Q4, trained for it", 6146501256}, {"e4b", "Q4_K_M", 6583656264}, {"e4b-it-q8_0", "Q8", 9022806344}}},
        {"For 16 GB of memory", "Qwen 3.5, 9B", "qwen3.5", "Reads pictures too", "9.0 B", "Apache 2.0", {{"9b", "Q4_K_M", 6550825373}, {"9b-q8_0", "Q8", 10449217949}}},
        {"For 16 GB of memory", "Gemma 4, 12B", "gemma4", "From Google. Reads pictures too", "11.9 B", "Apache 2.0", {{"12b-it-qat", "Q4, trained for it", 7151003208}, {"12b", "Q4_K_M", 8021618699}, {"12b-it-q8_0", "Q8", 12844771528}}},
        {"For 32 GB of memory", "GPT-OSS, 20B", "gpt-oss", "From OpenAI. Reasons before it answers", "20.9 B", "Apache 2.0", {{"20b", "MXFP4", 13793441427}}},
        {"For 32 GB of memory", "Qwen 3.8, 27B", "qwen3.8", "Reads pictures too", "27.3 B", "Apache 2.0", {{"27b", "Q4_K_M", 17741871939}, {"27b-q8_0", "Q8", 29978241837}}},
        {"For 32 GB of memory", "Gemma 4, 26B", "gemma4", "From Google. Reads pictures too", "25.2 B", "Apache 2.0", {{"26b", "Q4_K_M", 18731025387}}},
        {"To write programs", "Qwen 2.5 Coder, 1.5B", "qwen2.5-coder", "Small, for short pieces", "1.5 B", "Apache 2.0", {{"1.5b", "Q4_K_M", 986061602}, {"1.5b-instruct-q8_0", "Q8", 1646586146}}},
        {"To write programs", "Qwen 2.5 Coder, 7B", "qwen2.5-coder", "For 8 to 16 GB of memory", "7.6 B", "Apache 2.0", {{"7b", "Q4_K_M", 4683087074}, {"7b-instruct-q8_0", "Q8", 8098538722}}},
        {"To write programs", "Qwen 3 Coder, 30B", "qwen3-coder", "For 32 GB of memory", "30.5 B", "Apache 2.0", {{"30b", "Q4_K_M", 18556700222}}},
        {"To translate", "TranslateGemma, 4B", "translategemma", "From Google, made to translate", "4.3 B", "Gemma Terms", {{"4b", "Q4_K_M", 3298875218}, {"4b-it-q8_0", "Q8", 4946528850}}},
    };
    QVariantList out;
    for (const One &o : all) {
        QVariantList sizes;
        for (const Size &z : o.sizes) sizes << QVariantMap{{s("name"), s(o.name) + u':' + s(z.tag)}, {s("quant"), s(z.quant)}, {s("size"), double(z.bytes)}};
        out << QVariantMap{{s("group"), s(o.group)}, {s("title"), s(o.title)}, {s("about"), s(o.about)}, {s("params"), s(o.params)}, {s("licence"), s(o.licence)}, {s("sizes"), sizes}};
    }
    return out;
}

Models::Models(QObject *parent) : QObject(parent)
{
    connect(&m_pull, &QProcess::readyReadStandardOutput, this, &Models::read);
    connect(&m_pull, &QProcess::finished, this, [this] { read(); ended(); });
    connect(&m_pull, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { m_why = s("curl is not here"); ended(); } });
}

Models::~Models()
{
    m_pull.disconnect(this);
    if (m_pull.state() != QProcess::NotRunning) { m_pull.terminate(); if (!m_pull.waitForFinished(1000)) { m_pull.kill(); m_pull.waitForFinished(500); } }
}

static qint64 halves(bool sweep)
{
    qint64 all = 0;
    const QFileInfoList l = QDir(Models::folder() + s("/blobs")).entryInfoList({s("sha256-*-partial*")}, QDir::Files);
    for (const QFileInfo &f : l) {
        // It is as long as the whole from the beginning: what counts is what it takes on the disk.
        struct stat st;
        if (!::stat(QFile::encodeName(f.filePath()).constData(), &st)) all += qint64(st.st_blocks) * 512;
        if (sweep) QFile::remove(f.filePath());
    }
    return all;
}

QVariantMap Models::machine() const
{
    qint64 kb = 0;
    QFile f(qEnvironmentVariable("SYMBIOTE_MEMINFO", s("/proc/meminfo")));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &l : f.readAll().split('\n')) if (l.startsWith("MemTotal:")) kb = l.mid(9).trimmed().split(' ').value(0).toLongLong();
    QDir d(folder());
    while (!d.exists() && d.path() != u"/") d = QDir(QFileInfo(d.path()).path());
    const QStorageInfo disk(d);
    const QByteArray kind = disk.fileSystemType();
    return {{s("memory"), double(kb) * 1024}, {s("room"), double(disk.bytesAvailable())}, {s("kept"), kind != "overlay" && kind != "tmpfs"}, {s("half"), m_at.isEmpty() ? double(halves(false)) : 0.0}};
}

QVariantMap Models::fits(double size, double memory)
{
    // What it is made of is all in memory, with some more for what is being
    // said. The desktop and what is open want theirs.
    const double need = size + std::max(0.5e9, size * 0.1), free = memory - 2.5e9;
    if (memory <= 0) return {{s("v"), s("tight")}, {s("t"), QString()}};
    if (need <= free * 0.75) return {{s("v"), s("yes")}, {s("t"), s("Fits in the memory of this computer")}};
    if (need <= free) return {{s("v"), s("tight")}, {s("t"), s("Just fits, with little else open")}};
    return {{s("v"), s("no")}, {s("t"), s("Too large for the memory of this computer")}};
}

void Models::ask(const QStringList &args, Then then, int seconds)
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p, then](int code, QProcess::ExitStatus how) { p->deleteLater(); then(how == QProcess::NormalExit ? code : -1, p->readAllStandardOutput()); });
    connect(p, &QProcess::errorOccurred, this, [p, then](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { p->deleteLater(); then(-1, {}); } });
    p->start(s("curl"), QStringList{s("-sL"), s("--proto-redir"), s("=https"), s("--max-time"), QString::number(seconds)} + args);
}

void Models::start()
{
    if (m_state == u"starting") return;
    m_state = s("starting");
    m_error.clear();
    emit changed();
    auto *p = new QProcess(this);
    const auto over = [this, p](bool good) {
        p->deleteLater();
        m_state = good ? s("ready") : s("failed");
        if (!good) m_error = QString::fromUtf8(p->readAllStandardError()).trimmed().section(u'\n', -1);
        if (!good && m_error.isEmpty()) m_error = s("Ollama is not on this system");
        emit changed();
        if (good) { refresh(); next(); }
    };
    connect(p, &QProcess::finished, this, [over](int code, QProcess::ExitStatus how) { over(!code && how == QProcess::NormalExit); });
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(false); });
    p->start(qEnvironmentVariable("SYMBIOTE_MODELS", s("symbiote-models")), QStringList());
}

void Models::refresh()
{
    ask({base() + s("/api/tags")}, [this](int code, const QByteArray &out) {
        if (code) { m_state = s("failed"); m_error = s("Ollama does not answer"); emit changed(); return; }
        QVariantList l;
        const QJsonArray all = json(out).value(s("models")).toArray();
        for (const QJsonValue &v : all) {
            const QJsonObject o = v.toObject(), d = o.value(s("details")).toObject();
            const QString name = o.value(s("name")).toString();
            l << QVariantMap{{s("name"), name}, {s("title"), name.startsWith(s("hf.co/")) ? name.section(u'/', 2) : name}, {s("size"), o.value(s("size")).toDouble()},
                             {s("params"), d.value(s("parameter_size")).toString()}, {s("quant"), d.value(s("quantization_level")).toString()}, {s("speed"), m_speeds.value(name)}};
        }
        m_mine = l;
        emit changed();
    });
}

void Models::tell(const QString &name, const QVariantMap &what)
{
    if (what.isEmpty()) m_jobs.remove(name); else m_jobs[name] = what;
    emit jobsChanged();
}

QString Models::get(const QString &name, double size)
{
    static const QRegularExpression ok(s("^[A-Za-z0-9][A-Za-z0-9._/-]*:[A-Za-z0-9._-]+$"));
    if (!ok.match(name).hasMatch()) return s("That is not the name of a model");
    if (m_at == name || std::any_of(m_queue.cbegin(), m_queue.cend(), [&](const Want &w) { return w.name == name; })) return {};
    const double room = machine().value(s("room")).toDouble();
    if (size > 0 && size + 500e6 > room) return s("It does not fit on the disk");
    m_queue << Want{name, qint64(size)};
    tell(name, {{s("state"), s("waiting")}, {s("had"), 0}, {s("size"), size}});
    if (m_state == u"ready") next(); else start();
    return {};
}

void Models::next()
{
    if (!m_at.isEmpty() || m_queue.isEmpty() || m_state != u"ready") return;
    const Want w = m_queue.takeFirst();
    m_at = w.name;
    m_size = w.size;
    m_began = -1;
    m_layers.clear();
    m_line.clear();
    m_why.clear();
    m_stopped = m_good = false;
    m_since.start();
    m_told.invalidate();
    tell(m_at, {{s("state"), s("coming")}, {s("had"), 0}, {s("size"), double(m_size)}});
    emit changed();
    m_pull.start(s("curl"), {s("-sN"), s("-d"), QString::fromUtf8(QJsonDocument(QJsonObject{{s("model"), m_at}}).toJson(QJsonDocument::Compact)), base() + s("/api/pull")});
}

void Models::read()
{
    m_line += m_pull.readAllStandardOutput();
    for (qsizetype e; (e = m_line.indexOf('\n')) >= 0; m_line.remove(0, e + 1)) {
        const QJsonObject o = json(m_line.left(e));
        if (o.contains(s("error"))) { m_why = o.value(s("error")).toString(); continue; }
        const QString status = o.value(s("status")).toString(), digest = o.value(s("digest")).toString();
        if (status == u"success") m_good = true;
        if (!digest.isEmpty() && o.contains(s("total"))) m_layers[digest] = {qint64(o.value(s("total")).toDouble()), qint64(o.value(s("completed")).toDouble())};
        const bool checking = status.startsWith(s("verifying")) || status.startsWith(s("writing"));
        if (!checking && m_told.isValid() && m_told.elapsed() < 300) continue;
        m_told.start();
        const qint64 had = came();
        const double size = double(m_size);
        // From the first that came now: what was here already is not speed.
        if (m_began < 0 && had > 0) { m_began = had; m_since.restart(); }
        const double secs = m_since.elapsed() / 1000.0, speed = m_began >= 0 && secs > 1 ? double(had - m_began) / secs : 0;
        if (secs > 20) { m_began = had; m_since.restart(); }
        tell(m_at, {{s("state"), checking ? s("checking") : s("coming")}, {s("had"), double(had)}, {s("size"), size}, {s("speed"), speed}, {s("left"), speed > 1 ? (size - double(had)) / speed : 0}});
    }
}

/** How much there is of all its parts, as far as they are known. */
qint64 Models::came()
{
    qint64 had = 0, all = 0;
    for (const auto &[total, done] : std::as_const(m_layers)) { all += total; had += done; }
    m_size = std::max(m_size, all);
    return had;
}

/** What Ollama says, for people. */
static QString plain(const QString &why)
{
    if (why.contains(s("file does not exist")) || why.contains(s("not found")) || why.contains(s("does not exist"))) return s("There is no model by that name");
    if (why.contains(s("requires a newer version"))) return s("It needs a newer Ollama than this one");
    if (why.contains(s("no space left"))) return s("The disk is full");
    if (why.contains(s("no such host")) || why.contains(s("dial tcp")) || why.contains(s("timeout")) || why.contains(s("connection re"))) return s("There is no connection. What came is kept");
    if (why.contains(s("sharded"))) return s("That one is in several files, which Ollama does not read");
    if (why.contains(s("401")) || why.contains(s("403")) || why.contains(s("unauthorized"))) return s("Its makers want an account for that one");
    return why.left(160);
}

void Models::ended()
{
    if (m_at.isEmpty()) return;
    const QString name = m_at;
    const double had = double(came());
    m_at.clear();
    if (m_good) { tell(name, {}); emit said(name + s(" is here")); }
    else tell(name, {{s("state"), m_stopped ? s("stopped") : s("failed")}, {s("had"), had}, {s("size"), double(m_size)},
                     {s("error"), m_stopped ? QString() : m_why.isEmpty() ? s("It was cut. What came is kept") : plain(m_why)}});
    refresh();
    next();
}

void Models::stop(const QString &name)
{
    for (qsizetype i = 0; i < m_queue.size(); ++i) if (m_queue[i].name == name) { m_queue.removeAt(i); return tell(name, {}); }
    if (name != m_at) return tell(name, {});
    m_stopped = true;
    // It hears that nobody is listening any more, and keeps what it has.
    m_pull.terminate();
}

void Models::sweep()
{
    if (!m_at.isEmpty()) return;
    halves(true);
    const QStringList names = m_jobs.keys();
    for (const QString &n : names) if (const QString st = m_jobs[n].toMap().value(s("state")).toString(); st == u"stopped" || st == u"failed") m_jobs.remove(n);
    emit jobsChanged();
    emit changed();
}

void Models::remove(const QString &name)
{
    ask({s("-f"), s("-X"), s("DELETE"), s("-d"), QString::fromUtf8(QJsonDocument(QJsonObject{{s("model"), name}}).toJson(QJsonDocument::Compact)), base() + s("/api/delete")},
        [this](int code, const QByteArray &) { if (code) emit said(s("It could not be deleted")); refresh(); });
}

void Models::find(const QString &words)
{
    const int turn = ++m_turn;
    const QString w = words.simplified();
    m_noFound.clear();
    if (w.size() < 2) { m_found.clear(); m_asking = false; emit foundChanged(); return; }
    m_asking = true;
    emit foundChanged();
    const QString at = qEnvironmentVariable("SYMBIOTE_HUB", s("https://huggingface.co"));
    ask({s("-f"), s("-A"), s("Symbiote-OS"), at + s("/api/models?filter=gguf&sort=downloads&direction=-1&limit=40&search=") + QString::fromLatin1(QUrl::toPercentEncoding(w))}, [this, turn](int code, const QByteArray &out) {
        if (turn != m_turn) return;
        m_asking = false;
        m_found.clear();
        const QJsonDocument d = QJsonDocument::fromJson(out);
        if (code || !d.isArray()) m_noFound = code == 22 ? s("Hugging Face does not want to answer now. Try again in a while") : s("There is no connection to Hugging Face");
        const QJsonArray all = d.array();
        for (const QJsonValue &v : all) {
            const QJsonObject o = v.toObject();
            const QString id = o.value(s("id")).toString();
            if (id.count(u'/') != 1) continue;
            QString licence;
            const QJsonArray tags = o.value(s("tags")).toArray();
            for (const QJsonValue &t : tags) if (t.toString().startsWith(s("license:"))) licence = t.toString().mid(8);
            const QJsonValue gated = o.value(s("gated"));
            m_found << QVariantMap{{s("repo"), id}, {s("title"), id.section(u'/', 1)}, {s("by"), id.section(u'/', 0, 0)}, {s("downloads"), o.value(s("downloads")).toDouble()},
                                   {s("licence"), licence}, {s("closed"), gated.isString() || gated.toBool()}};
        }
        if (m_found.isEmpty() && m_noFound.isEmpty()) m_noFound = s("Nothing by that name");
        emit foundChanged();
    });
}

QVariantList Models::sizesOf(const QString &repo, const QByteArray &list)
{
    static const QRegularExpression q(s("(?:^|[-._/])((?:UD-)?(?:I?Q|TQ)[1-9][A-Z0-9_]*|BF16|F16|F32)(-\\d{5}-of-\\d{5})?\\.gguf$"), QRegularExpression::CaseInsensitiveOption);
    QVariantList out;
    const QJsonArray all = QJsonDocument::fromJson(list).array();
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        const QString path = o.value(s("path")).toString(), file = path.section(u'/', -1);
        const auto m = q.match(file);
        // What reads the pictures goes with the model. And what is cut in parts Ollama does not take.
        if (!m.hasMatch() || file.startsWith(s("mmproj"), Qt::CaseInsensitive) || file.contains(s("imatrix")) || !m.captured(2).isEmpty()) continue;
        const QString quant = m.captured(1);
        if (std::any_of(out.cbegin(), out.cend(), [&](const QVariant &had) { return had.toMap().value(s("quant")) == quant; })) continue;
        out << QVariantMap{{s("name"), s("hf.co/") + repo + u':' + quant}, {s("quant"), quant}, {s("size"), o.value(s("size")).toDouble()}};
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value(s("size")).toDouble() < b.toMap().value(s("size")).toDouble(); });
    return out;
}

void Models::look(const QString &repo)
{
    if (m_sizes.value(repo).typeId() == QMetaType::QVariantList) return;
    m_sizes[repo] = s("Looking…");
    emit foundChanged();
    const QString at = qEnvironmentVariable("SYMBIOTE_HUB", s("https://huggingface.co"));
    ask({s("-f"), s("-A"), s("Symbiote-OS"), at + s("/api/models/") + repo + s("/tree/main?recursive=true")}, [this, repo](int code, const QByteArray &out) {
        const QVariantList l = sizesOf(repo, out);
        m_sizes[repo] = code ? QVariant(s("It could not be looked at. Try again in a while")) : l.isEmpty() ? QVariant(s("Nothing in it that Ollama reads")) : QVariant(l);
        emit foundChanged();
    });
}

void Models::measure(const QString &name)
{
    if (!m_busy.isEmpty()) return;
    m_busy = name;
    emit changed();
    const QJsonObject q{{s("model"), name}, {s("prompt"), s("Write two sentences about the sea.")}, {s("stream"), false}, {s("options"), QJsonObject{{s("num_predict"), 64}}}};
    ask({s("-d"), QString::fromUtf8(QJsonDocument(q).toJson(QJsonDocument::Compact)), base() + s("/api/generate")}, [this, name](int code, const QByteArray &out) {
        m_busy.clear();
        const QJsonObject o = json(out);
        const double n = o.value(s("eval_count")).toDouble(), ns = o.value(s("eval_duration")).toDouble();
        if (!code && n > 0 && ns > 0) m_speeds[name] = n / (ns / 1e9);
        else emit said(o.contains(s("error")) ? plain(o.value(s("error")).toString()) : s("It did not answer"));
        emit changed();
        refresh();
    }, 600);
}

QString Models::talk(const QString &name)
{
    return QProcess::startDetached(qEnvironmentVariable("SYMBIOTE_MODELS", s("symbiote-models")), {s("open"), name}) ? QString() : s("The terminal could not be opened");
}

QString Models::nameFor(const QString &file)
{
    QString n = QFileInfo(file).completeBaseName().toLower();
    n.replace(QRegularExpression(s("[^a-z0-9._-]+")), s("-"));
    while (!n.isEmpty() && !n[0].isLetterOrNumber()) n.remove(0, 1);
    return n.left(70);
}

QString Models::take(const QString &file)
{
    QFile f(file);
    const QString name = nameFor(file);
    if (!f.open(QIODevice::ReadOnly) || f.read(4) != "GGUF" || name.isEmpty()) return s("That is not a model. They are files that end in .gguf");
    if (file.contains(u'\n') || file.contains(u'"')) return s("Give it a simpler name first");
    if (!m_busy.isEmpty()) return s("One at a time");
    if (double(f.size()) + 500e6 > machine().value(s("room")).toDouble()) return s("It does not fit on the disk");
    if (m_state != u"ready") return s("Ollama has to be ready first");
    auto *dir = new QTemporaryDir;
    QFile recipe(dir->filePath(s("Modelfile")));
    if (!recipe.open(QIODevice::WriteOnly)) { delete dir; return s("It could not be written"); }
    recipe.write("FROM \"" + QFileInfo(file).absoluteFilePath().toUtf8() + "\"\n");
    recipe.close();
    m_busy = name;
    emit changed();
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    const auto over = [this, p, dir, name](bool good) {
        const QString why = QString::fromUtf8(p->readAllStandardOutput()).trimmed().section(u'\n', -1).remove(QRegularExpression(s("\\x1b\\[[0-9;?]*[a-zA-Z]")));
        p->deleteLater();
        delete dir;
        m_busy.clear();
        emit said(good ? name + s(" is here") : why.isEmpty() ? s("It could not be read") : plain(why));
        emit changed();
        refresh();
    };
    connect(p, &QProcess::finished, this, [over](int code, QProcess::ExitStatus how) { over(!code && how == QProcess::NormalExit); });
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(false); });
    p->start(qEnvironmentVariable("SYMBIOTE_OLLAMA", s("ollama")), {s("create"), name, s("-f"), recipe.fileName()});
    return {};
}
