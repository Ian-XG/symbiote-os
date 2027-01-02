#include "Defaults.h"

#include <QFile>
#include <QHash>
#include <QProcess>
#include <QStandardPaths>

namespace {
struct Kind { const char *key, *title, *note; QStringList types; };
const QList<Kind> &all()
{
    // The first of each is the one that is asked about.
    static const QList<Kind> k = {
        {"web", "Web pages", "Links, and .html", {"x-scheme-handler/https", "x-scheme-handler/http", "text/html", "application/xhtml+xml"}},
        {"mail", "Mail addresses", "Links with an address", {"x-scheme-handler/mailto"}},
        {"pdf", "PDF", ".pdf", {"application/pdf"}},
        {"pictures", "Pictures", ".jpg .png .gif .webp .svg", {"image/jpeg", "image/png", "image/gif", "image/webp", "image/bmp", "image/tiff", "image/svg+xml"}},
        {"video", "Video", ".mp4 .mkv .webm .mov .avi", {"video/mp4", "video/x-matroska", "video/webm", "video/quicktime", "video/x-msvideo", "video/mpeg"}},
        {"music", "Music", ".mp3 .flac .wav .ogg .m4a", {"audio/mpeg", "audio/flac", "audio/x-wav", "audio/ogg", "audio/mp4", "audio/x-m4a"}},
        {"text", "Text", ".txt .md", {"text/plain", "text/markdown"}},
        {"documents", "Documents", ".docx .odt .doc .pages", {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "application/vnd.oasis.opendocument.text", "application/msword", "application/vnd.apple.pages"}},
        {"sheets", "Spreadsheets", ".xlsx .ods .xls .numbers .csv", {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "application/vnd.oasis.opendocument.spreadsheet", "application/vnd.ms-excel", "text/csv", "application/vnd.apple.numbers"}},
        {"slides", "Presentations", ".pptx .odp .ppt .key", {"application/vnd.openxmlformats-officedocument.presentationml.presentation", "application/vnd.oasis.opendocument.presentation", "application/vnd.ms-powerpoint", "application/vnd.apple.keynote"}},
    };
    return k;
}

/** One line of a desktop entry's own part. "Name" without a language. */
QString says(const QString &id, const char *key)
{
    QFile f(QStandardPaths::locate(QStandardPaths::ApplicationsLocation, id));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    bool own = false;
    for (const QString &l : QString::fromUtf8(f.read(262144)).split(QLatin1Char('\n'))) {
        if (l.startsWith(QLatin1Char('[')))
            own = l.startsWith(QLatin1String("[Desktop Entry]"));
        else if (own && l.startsWith(QLatin1String(key) + QLatin1Char('=')))
            return l.section(QLatin1Char('='), 1).trimmed();
    }
    return {};
}
} // namespace

QStringList Defaults::read(const QString &said, QString *now)
{
    QStringList ids;
    now->clear();
    const QStringList lines = said.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        // "Default application for “x”: firefox.desktop", then one a line.
        const bool listed = lines[i].startsWith(QLatin1Char('\t')) || lines[i].startsWith(QLatin1Char(' '));
        const QString id = listed ? lines[i].trimmed() : lines[i].section(QLatin1Char(' '), -1).trimmed();
        if (!id.endsWith(QLatin1String(".desktop")))
            continue;
        if (i == 0 && !listed)
            *now = id;
        if (!ids.contains(id))
            ids << id;
    }
    return ids;
}

void Defaults::look()
{
    if (m_looking)
        return;
    m_looking = true;
    // All in one go: it is one short question for each.
    QStringList args{QStringLiteral("-c"), QStringLiteral("for t; do LC_ALL=C.UTF-8 gio mime \"$t\"; echo --; done"), QStringLiteral("-")};
    for (const Kind &k : all())
        args << k.types.first();
    auto *p = new QProcess(this);
    p->setStandardErrorFile(QProcess::nullDevice());
    const auto over = [this, p] {
        p->disconnect();
        p->deleteLater();
        m_looking = false;
        const QStringList said = QString::fromUtf8(p->readAllStandardOutput()).split(QStringLiteral("--\n"));
        QVariantList kinds;
        for (int i = 0; i < all().size(); ++i) {
            QString now;
            QVariantList apps;
            for (const QString &id : read(said.value(i), &now)) {
                const QString name = says(id, "Name");
                if (!name.isEmpty() && (id == now || says(id, "NoDisplay") != QLatin1String("true")))
                    apps << QVariantMap{{"id", id}, {"name", name}};
            }
            kinds << QVariantMap{{"kind", all()[i].key}, {"title", all()[i].title}, {"note", all()[i].note}, {"now", now}, {"apps", apps}};
        }
        if (kinds != m_kinds) {
            m_kinds = kinds;
            emit changed();
        }
    };
    connect(p, &QProcess::finished, this, over);
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(); });
    p->start(QStringLiteral("sh"), args);
}

void Defaults::choose(const QString &kind, const QString &id)
{
    for (const Kind &k : all()) {
        if (kind != QLatin1String(k.key))
            continue;
        // Only what it says it can open, or a player of MP4 alone would be
        // handed everything else as well.
        const QStringList can = says(id, "MimeType").split(QLatin1Char(';'), Qt::SkipEmptyParts);
        QStringList args{QStringLiteral("-c"), QStringLiteral("a=$1; shift; for t; do gio mime \"$t\" \"$a\"; done"), QStringLiteral("-"), id};
        for (const QString &t : k.types)
            if (t == k.types.first() || can.contains(t))
                args << t;
        auto *p = new QProcess(this);
        connect(p, &QProcess::finished, this, [this, p] { p->deleteLater(); look(); });
        p->start(QStringLiteral("sh"), args);
    }
}
