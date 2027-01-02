// Models, against a server that answers what Ollama's and Hugging Face's do.
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include "../src/daily/Models.h"
#include "serve.h"

static int bad = 0, all = 0;
#define CHECK(x) do { ++all; if (!(x)) { ++bad; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static void put(const QString &p, const QByteArray &d, bool runs = false)
{
    QDir().mkpath(QFileInfo(p).path());
    QFile f(p);
    if (f.open(QIODevice::WriteOnly)) f.write(d);
    f.close();
    if (runs) f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}
template<typename F> static bool until(F f, int ms = 15000)
{
    QElapsedTimer t;
    t.start();
    while (!f() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20), QCoreApplication::processEvents();
    return f();
}

template<typename F> static bool anybody(const QList<QByteArray> &l, F f) { return std::any_of(l.cbegin(), l.cend(), f); }

int main(int argc, char **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    qputenv("SYMBIOTE_TESTING", "1");
    qputenv("no_proxy", "127.0.0.1");
    QCoreApplication app(argc, argv);
    const QString home = QDir::homePath();

    // ── the chosen ones ────────────────────────────────────────
    QSet<QString> names;
    const QVariantList chosen = Models::chosen();
    CHECK(chosen.size() > 12);
    for (const QVariant &v : chosen) {
        const QVariantMap m = v.toMap();
        CHECK(!m["licence"].toString().isEmpty() && !m["params"].toString().isEmpty() && !m["sizes"].toList().isEmpty());
        double last = 0;
        for (const QVariant &z : m["sizes"].toList()) {
            const QVariantMap s = z.toMap();
            CHECK(!names.contains(s["name"].toString()) && s["name"].toString().count(u':') == 1);
            names << s["name"].toString();
            CHECK(s["size"].toDouble() > last);
            last = s["size"].toDouble();
        }
    }

    // ── whether they fit ───────────────────────────────────────
    CHECK(Models::fits(2e9, 8e9)["v"] == "yes");
    CHECK(Models::fits(4.5e9, 8e9)["v"] == "tight");
    CHECK(Models::fits(6.5e9, 8e9)["v"] == "no");
    CHECK(Models::fits(6.5e9, 16.5e9)["v"] == "yes");
    CHECK(Models::fits(18e9, 33e9)["v"] == "yes");

    // ── what is in a repository ────────────────────────────────
    const QVariantList z = Models::sizesOf("who/what-GGUF", R"([{"path":"README.md","size":9},{"path":"mmproj-F16.gguf","size":5},{"path":"imatrix_unsloth.gguf","size":5},
        {"path":"what-Q8_0.gguf","size":800},{"path":"what-UD-Q4_K_XL.gguf","size":410},{"path":"what-Q4_K_M.gguf","size":400},{"path":"what-IQ4_XS.gguf","size":390},
        {"path":"BF16/what-BF16-00001-of-00002.gguf","size":900},{"path":"what.q5_k_m.gguf","size":500},{"path":"what-Q4_K_M.gguf.part","size":1},{"path":"MTP/what-Q4_K_M.gguf","size":3}])");
    QStringList got;
    for (const QVariant &v : z) got << v.toMap()["quant"].toString();
    CHECK(got == QStringList({"IQ4_XS", "Q4_K_M", "UD-Q4_K_XL", "q5_k_m", "Q8_0"}));
    CHECK(z.value(1).toMap()["name"] == "hf.co/who/what-GGUF:Q4_K_M");
    CHECK(Models::nameFor("/a/My Model (v2).Q4_K_M.gguf") == "my-model-v2-.q4_k_m");
    CHECK(Models::nameFor("/a/__..gguf").isEmpty());

    // ── with Ollama ────────────────────────────────────────────
    QByteArray here = R"({"models":[]})";
    std::atomic<bool> closed{false};
    Serve s([&](const QByteArray &q) -> QByteArray {
        if (q.startsWith("GET /api/tags")) return Serve::ok(here);
        if (q.startsWith("GET /api/models?")) return closed ? QByteArray("HTTP/1.1 429 Too many\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            : Serve::ok(R"([{"id":"who/what-GGUF","downloads":1234567,"tags":["gguf","license:mit"],"gated":false},{"id":"shut/one","downloads":3,"tags":[],"gated":"manual"},{"id":"bad"}])");
        if (q.startsWith("GET /api/models/who/what-GGUF/tree/main")) return Serve::ok(R"([{"path":"a-Q4_K_M.gguf","size":7}])");
        if (q.startsWith("GET /api/models/")) return Serve::ok("[]");
        if (q.startsWith("POST /api/generate")) return Serve::ok(R"({"response":"The sea.","eval_count":50,"eval_duration":4000000000})");
        if (q.startsWith("DELETE /api/delete")) { here = R"({"models":[]})"; return Serve::ok(""); }
        if (q.startsWith("POST /api/pull")) {
            if (q.contains("no-such")) return Serve::ok("{\"status\":\"pulling manifest\"}\n{\"error\":\"pull model manifest: file does not exist\"}\n");
            if (q.contains("slow")) { usleep(1200000); return Serve::ok("{\"status\":\"success\"}\n"); }
            if (q.contains("cut")) return Serve::ok("{\"status\":\"pulling manifest\"}\n{\"status\":\"pulling a\",\"digest\":\"sha256:a\",\"total\":1000,\"completed\":100}\n{\"status\":\"pulling a\",\"digest\":\"sha256:a\",\"total\":1000,\"completed\":400}\n{\"status\":\"pulling b\",\"digest\":\"sha256:b\",\"total\":10,\"completed\":10}\n");
            here = R"({"models":[{"name":"good:1b","size":1010,"details":{"parameter_size":"1B","quantization_level":"Q4_K_M"}},{"name":"hf.co/a/b:Q8_0","size":5,"details":{}}]})";
            return Serve::ok("{\"status\":\"pulling a\",\"digest\":\"sha256:a\",\"total\":1000,\"completed\":1000}\n{\"status\":\"verifying sha256 digest\"}\n{\"status\":\"success\"}\n");
        }
        return "HTTP/1.1 404 No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    });
    const QByteArray at = "http://127.0.0.1:" + QByteArray::number(s.port);
    qputenv("SYMBIOTE_MODELS_AT", at);
    qputenv("SYMBIOTE_HUB", at);
    qputenv("SYMBIOTE_MODELS", "false");

    Models m;
    QStringList said;
    QObject::connect(&m, &Models::said, [&](const QString &t) { said << t; });
    m.start();
    CHECK(until([&] { return m.property("state") == "failed"; }) && !m.property("error").toString().isEmpty());
    qputenv("SYMBIOTE_MODELS", "true");

    // Asked for before the server is there, it waits for it.
    const auto jobs = [&] { return m.property("jobs").toMap(); };
    const auto job = [&](const char *n) { return jobs().value(n).toMap(); };
    CHECK(m.get("good:1b", 1010).isEmpty() && job("good:1b")["state"] == "waiting");
    CHECK(m.get("cut:1b", 1010).isEmpty() && m.get("no-such:1b", 0).isEmpty());
    CHECK(until([&] { return jobs().size() == 2 && job("cut:1b")["state"] == "failed" && job("no-such:1b")["state"] == "failed"; }));
    CHECK(said == QStringList{"good:1b is here"});
    CHECK(job("cut:1b")["had"].toInt() == 410 && job("cut:1b")["size"].toInt() == 1010 && job("cut:1b")["error"].toString().contains("kept"));
    CHECK(job("no-such:1b")["error"] == "There is no model by that name");
    const auto mine = [&] { return m.property("mine").toList(); };
    CHECK(until([&] { return mine().size() == 2; }) && mine()[0].toMap()["quant"] == "Q4_K_M" && mine()[1].toMap()["title"] == "b:Q8_0");

    // Stopped, and what does not go at all
    CHECK(m.get("slow:1b", 10).isEmpty() && m.get("good:2b", 10).isEmpty());
    CHECK(until([&] { return job("slow:1b")["state"] == "coming"; }));
    m.stop("good:2b");
    CHECK(!jobs().contains("good:2b"));
    m.stop("slow:1b");
    CHECK(until([&] { return job("slow:1b")["state"] == "stopped"; }));
    CHECK(!m.get("x; rm", 1).isEmpty() && !m.get("--help:1", 1).isEmpty() && !m.get("big:1b", 1e18).isEmpty());

    // What is left of them
    qputenv("OLLAMA_MODELS", (home + "/models").toUtf8());
    put(home + "/models/blobs/sha256-aa-partial", QByteArray(200000, 'x'));
    put(home + "/models/blobs/sha256-aa-partial-0", "{}");
    put(home + "/models/blobs/sha256-bb", "whole");
    CHECK(m.machine()["half"].toDouble() >= 200000 && m.machine()["memory"].toDouble() > 1e9);
    m.sweep();
    CHECK(m.machine()["half"].toDouble() == 0 && QFile::exists(home + "/models/blobs/sha256-bb") && jobs().isEmpty());

    // How fast, and gone
    m.measure("good:1b");
    CHECK(until([&] { return !mine().isEmpty() && mine()[0].toMap()["speed"].toDouble() == 12.5; }));
    if (bad) for (const QByteArray &q : s.asked()) std::printf("  asked: %s\n", q.left(q.indexOf('\r')).constData());
    if (bad) std::printf("  said: %s\n", qPrintable(said.join(u'|')));
    m.remove("good:1b");
    CHECK(until([&] { return mine().isEmpty(); }));
    CHECK(s.asked().last().startsWith("GET /api/tags"));

    // ── Hugging Face ───────────────────────────────────────────
    m.find("what & co");
    CHECK(until([&] { return m.property("found").toList().size() == 2; }));
    CHECK(anybody(s.asked(), [](const QByteArray &q) { return q.contains("search=what%20%26%20co "); }));
    CHECK(m.property("found").toList()[0].toMap()["licence"] == "mit" && m.property("found").toList()[1].toMap()["closed"].toBool());
    m.look("who/what-GGUF");
    m.look("shut/one");
    const auto sizes = [&] { return m.property("sizes").toMap(); };
    CHECK(until([&] { return sizes()["who/what-GGUF"].toList().size() == 1 && sizes()["shut/one"].toString().startsWith("Nothing"); }));
    closed = true;
    m.find("again");
    CHECK(until([&] { return m.property("noFound").toString().contains("a while"); }));
    m.find("");
    CHECK(m.property("found").toList().isEmpty() && m.property("noFound").toString().isEmpty());

    // ── from a file ────────────────────────────────────────────
    put(home + "/ollama", "#!/bin/sh\ncat \"$4\" > " + home.toUtf8() + "/recipe; echo \"$1 $2 $3\" >> " + home.toUtf8() + "/recipe; [ \"$2\" != bad ] || { echo 'Error: unsupported'; exit 1; }\n", true);
    qputenv("SYMBIOTE_OLLAMA", (home + "/ollama").toUtf8());
    put(home + "/My one.gguf", "GGUF....");
    put(home + "/bad.gguf", "GGUF....");
    put(home + "/not.gguf", "PK");
    CHECK(!m.take(home + "/not.gguf").isEmpty() && !m.take(home + "/none.gguf").isEmpty());
    said.clear();
    CHECK(m.take(home + "/My one.gguf").isEmpty() && !m.take(home + "/bad.gguf").isEmpty());
    CHECK(until([&] { return said == QStringList{"my-one is here"}; }));
    QFile r(home + "/recipe");
    CHECK(r.open(QIODevice::ReadOnly) && r.readAll() == "FROM \"" + home.toUtf8() + "/My one.gguf\"\ncreate my-one -f\n");
    CHECK(m.take(home + "/bad.gguf").isEmpty() && until([&] { return said.size() == 2; }) && said[1].contains("unsupported"));

    std::printf("models: %d checks, %d failed\n", all, bad);
    return bad ? 1 : 0;
}
