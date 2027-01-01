#include "Fonts.h"

#include <QCollator>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QMap>
#include <QMimeDatabase>
#include <QProcess>
#include <QRawFont>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>

#define s(x) QStringLiteral(x)

static const QString FORMAT = s("%{file}\t%{family[0]}\t%{style[0]}\t%{spacing}\t%{variable}\n");

Fonts::Fonts(QObject *parent) : QObject(parent) {}

QString Fonts::home() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + s("/fonts"); }

bool Fonts::isFont(const QString &file)
{
    const QString m = QMimeDatabase().mimeTypeForFile(file).name();
    return m.startsWith(s("font/")) || m.startsWith(s("application/x-font")) || m.startsWith(s("application/font")) || m == s("application/vnd.ms-opentype");
}

QByteArray Fonts::ask(const QString &program, const QStringList &args)
{
    QProcess p;
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    e.insert(s("LC_ALL"), s("C.UTF-8"));
    p.setProcessEnvironment(e);
    p.start(program, args);
    return p.waitForFinished(20000) ? p.readAllStandardOutput() : QByteArray();
}

QList<Fonts::Face> Fonts::parse(const QByteArray &list, const QString &mine)
{
    QMap<QString, Face> by;
    for (const QByteArray &l : list.split('\n')) {
        const QList<QByteArray> f = l.split('\t');
        // A family that is one of the desktop's own parts begins with a dot.
        if (f.size() < 5 || f[1].isEmpty() || f[1].startsWith('.')) continue;
        Face &x = by[QString::fromUtf8(f[1])];
        x.family = x.face = QString::fromUtf8(f[1]);
        const QString file = QString::fromUtf8(f[0]), style = QString::fromUtf8(f[2]);
        if (x.file.isEmpty()) x.file = file;
        if (!x.files.contains(file)) x.files << file;
        if (!style.isEmpty() && f[4] != "True" && !x.styles.contains(style)) x.styles << style;
        x.mono |= f[3].toInt() >= 90;
        x.mine |= file.startsWith(mine + u'/');
    }
    const auto weight = [](const QString &n) {
        static const char *const order[] = {"thin", "hairline", "extralight", "extra light", "ultralight", "light", "regular", "book", "roman", "normal", "medium", "semibold", "semi bold", "demi", "extrabold", "extra bold", "ultrabold", "bold", "black", "heavy"};
        int at = 6;
        const QString l = n.toLower();
        for (int i = int(std::size(order)) - 1; i >= 0; --i) if (l.startsWith(QLatin1String(order[i]))) { at = i; break; }
        return at * 2 + (l.contains(s("italic")) || l.contains(s("oblique")));
    };
    for (Face &x : by) std::stable_sort(x.styles.begin(), x.styles.end(), [&](const QString &a, const QString &b) { return weight(a) < weight(b); });
    QList<Face> out = by.values();
    QCollator c;
    c.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(out.begin(), out.end(), [&](const Face &a, const Face &b) { return c.compare(a.family, b.family) < 0; });
    return out;
}

void Fonts::read()
{
    m_faces = parse(ask(s("fc-list"), {s("--format"), FORMAT}), home());
    m_visiting = false;
    emit changed();
}

int Fonts::visit(const QStringList &files)
{
    QStringList good;
    for (const QString &f : files) {
        if (!isFont(f)) continue;
        if (!m_lent.contains(f)) {
            const int id = QFontDatabase::addApplicationFont(f);
            if (id < 0) continue;
            m_lent[f] = QFontDatabase::applicationFontFamilies(id);
        }
        good << f;
    }
    if (good.isEmpty()) return 0;
    m_faces = parse(ask(s("fc-scan"), QStringList{s("--format"), FORMAT} + good), home());
    if (m_faces.isEmpty()) for (const QString &f : std::as_const(good)) for (const QString &n : m_lent[f]) m_faces << Face{n, f, n, QFontDatabase::styles(n), {f}, false, false};
    // What Qt calls it is what it is drawn with.
    for (Face &x : m_faces) { const QStringList &n = m_lent[x.file]; if (!n.isEmpty() && !n.contains(x.face)) x.face = n[0]; }
    m_visiting = true;
    emit changed();
    return int(good.size());
}

QVariantList Fonts::all() const
{
    QVariantList out;
    for (const Face &x : m_faces) {
        if (!m_visiting && ((m_only == s("mine") && !x.mine) || (m_only == s("mono") && !x.mono))) continue;
        if (!m_visiting && !m_search.trimmed().isEmpty() && !x.family.contains(m_search.trimmed(), Qt::CaseInsensitive)) continue;
        out << QVariantMap{{"family", x.family}, {"face", x.face}, {"mono", x.mono}, {"mine", x.mine}, {"styles", x.styles}, {"files", x.files}, {"file", x.file}};
    }
    return out;
}

bool Fonts::has(const QString &family) const
{
    return !ask(s("fc-list"), {s(":family=") + QString(family).replace(s("\\"), s("\\\\")).replace(s("-"), s("\\-")).replace(s(":"), s("\\:")).replace(s(","), s("\\,")), s("file")}).trimmed().isEmpty();
}

static QByteArray sum(const QString &file)
{
    QFile f(file);
    QCryptographicHash h(QCryptographicHash::Sha256);
    return f.open(QIODevice::ReadOnly) && h.addData(&f) ? h.result() : QByteArray();
}

QString Fonts::install(const QStringList &files)
{
    const QString to = home();
    if (!QDir().mkpath(to)) return s("There is nowhere to put it");
    int put = 0;
    for (const QString &f : files) {
        if (!isFont(f)) continue;
        const QFileInfo i(f);
        QString at = to + u'/' + i.fileName();
        bool same = false;
        for (int n = 2; QFile::exists(at); ++n) {
            if (sum(at) == sum(f)) { same = true; break; }
            at = to + u'/' + i.completeBaseName() + s(" %1.").arg(n) + i.suffix();
        }
        if (same) { ++put; continue; }
        QFile in(f);
        QSaveFile out(at);
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) return s("It could not be put in");
        const QByteArray b = in.readAll();
        if (out.write(b) != b.size() || !out.commit()) return s("There is no room for it");
        QFile::setPermissions(at, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
        ++put;
    }
    if (!put) return s("That is not a font");
    ask(s("fc-cache"), {to});
    emit changed();
    return {};
}

QString Fonts::remove(const QString &family)
{
    const QString mine = home() + u'/';
    bool any = false;
    for (const Face &x : std::as_const(m_faces)) {
        if (x.family != family) continue;
        for (const QString &f : x.files) {
            if (!f.startsWith(mine)) continue;
            if (!QFile::moveToTrash(f)) return s("It could not be taken out");
            any = true;
        }
    }
    if (!any) return s("It came with the system, and stays");
    ask(s("fc-cache"), {home()});
    if (!m_visiting) read(); else emit changed();
    return {};
}

QStringList Fonts::letters(const QString &face, const QString &style) const
{
    QFont f(face);
    if (!style.isEmpty()) f.setStyleName(style);
    const QRawFont raw = QRawFont::fromFont(f);
    QStringList out;
    if (!raw.isValid()) return out;
    for (char32_t c = 0x21; c < 0x20000 && out.size() < 6000; ++c) {
        if ((c >= 0x7f && c <= 0xa0) || c == 0xad || (c >= 0xd800 && c <= 0xdfff) || (c >= 0xfe00 && c <= 0xfe0f)) continue;
        const QChar::Category k = QChar::category(c);
        if (k == QChar::Other_NotAssigned || k == QChar::Other_Control || k == QChar::Other_Format || k == QChar::Mark_NonSpacing || k == QChar::Separator_Space) continue;
        if (raw.supportsCharacter(c)) out << QString::fromUcs4(&c, 1);
    }
    return out;
}

QVariantList Fonts::about(const QString &file)
{
    const QRawFont raw(file, 12);
    const QByteArray t = raw.isValid() ? raw.fontTable("name") : QByteArray();
    QVariantList out;
    const auto u16 = [&](int at) { return at >= 0 && at + 2 <= t.size() ? qFromBigEndian<quint16>(t.constData() + at) : 0; };
    QHash<int, QString> said;
    const int n = u16(2), text = u16(4);
    for (int i = 0; i < n; ++i) {
        const int at = 6 + i * 12, platform = u16(at), language = u16(at + 4), id = u16(at + 6), len = u16(at + 8), from = text + u16(at + 10);
        if (platform != 3 || from + len > t.size() || (language != 0x409 && said.contains(id))) continue;
        QString v;
        for (int k = 0; k + 1 < len; k += 2) v += QChar(u16(from + k));
        if (!v.trimmed().isEmpty()) said[id] = v.simplified().left(600);
    }
    const auto row = [&](const QString &what, int id) { if (said.contains(id)) out << QVariant(QVariantList{what, said[id]}); };
    row(s("Version"), 5); row(s("Designer"), 9); row(s("Maker"), 8); row(s("Web"), 11); row(s("Copyright"), 0); row(s("Licence"), 13); row(s("What it is"), 10);
    out << QVariant(QVariantList{s("File"), file});
    return out;
}
