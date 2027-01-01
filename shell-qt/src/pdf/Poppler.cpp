#include "../daily/Pdf.h"

#include <QColor>
#include <QDateTime>
#include <QFont>

#include <poppler-annotation.h>
#include <poppler-form.h>
#include <poppler-link.h>
#include <poppler-qt6.h>

using namespace Pdf;

class PopplerDocument : public Document
{
public:
    QString open(const QString &path, const QString &password) override
    {
        Poppler::setDebugErrorFunction([](const QString &, const QVariant &) {}, {});
        m_doc = Poppler::Document::load(path, password.toUtf8(), password.toUtf8());
        if (!m_doc) return QStringLiteral("It is damaged, or it is not a PDF");
        if (m_doc->isLocked()) return QStringLiteral("password");
        m_doc->setRenderHint(Poppler::Document::Antialiasing);
        m_doc->setRenderHint(Poppler::Document::TextAntialiasing);
        m_doc->setRenderHint(Poppler::Document::ThinLineSolid);
        m_doc->setPaperColor(Qt::white);
        if (m_doc->numPages() < 1) return QStringLiteral("There is no page in it");
        return {};
    }
    int pages() const override { return m_doc->numPages(); }
    QSizeF size(int i) const override
    {
        const auto p = m_doc->page(i);
        const QSizeF s = p ? p->pageSizeF() : QSizeF();
        return s.width() > 1 && s.height() > 1 ? s : QSizeF(595, 842);
    }
    QString label(int i) const override
    {
        const auto p = m_doc->page(i);
        return p ? p->label() : QString();
    }
    QImage draw(int i, double scale, const QRect &part) override
    {
        const auto p = m_doc->page(i);
        if (!p) return {};
        const double dpi = 72 * scale;
        return part.isEmpty() ? p->renderToImage(dpi, dpi) : p->renderToImage(dpi, dpi, part.x(), part.y(), part.width(), part.height());
    }
    QList<Letter> letters(int i) override
    {
        QList<Letter> out;
        const auto p = m_doc->page(i);
        if (!p) return out;
        for (const auto &w : p->textList()) {
            const QString t = w->text();
            for (int k = 0; k < t.size(); ++k) {
                // Two halves of one letter go together.
                if (t[k].isLowSurrogate() && !out.isEmpty()) { out.last().text += t[k]; continue; }
                out.append({w->charBoundingBox(k), QString(t[k]), false, false});
            }
            if (!out.isEmpty()) {
                out.last().space = w->hasSpaceAfter();
                out.last().line = !w->nextWord();
            }
        }
        return out;
    }
    QList<Spot> links(int i) override
    {
        QList<Spot> out;
        const auto p = m_doc->page(i);
        if (!p) return out;
        const QSizeF s = p->pageSizeF();
        for (const auto &l : p->links()) {
            Spot o;
            const QRectF a = l->linkArea().normalized();      // in parts of the page
            o.box = QRectF(a.x() * s.width(), a.y() * s.height(), a.width() * s.width(), a.height() * s.height());
            if (l->linkType() == Poppler::Link::Goto) {
                const auto *g = static_cast<const Poppler::LinkGoto *>(l.get());
                if (g->isExternal()) continue;
                place(g->destination(), o.page, o.top);
            } else if (l->linkType() == Poppler::Link::Browse) {
                o.url = static_cast<const Poppler::LinkBrowse *>(l.get())->url();
            } else {
                continue;       // those that start programs are not followed
            }
            if (o.page >= 0 || !o.url.isEmpty()) out.append(o);
        }
        return out;
    }
    QList<Field> fields(int i) override
    {
        QList<Field> out;
        const auto p = m_doc->page(i);
        if (!p) return out;
        const QSizeF s = p->pageSizeF();
        for (const auto &f : p->formFields()) {
            if (!f->isVisible()) continue;
            Field o;
            o.id = f->id();
            const QRectF a = f->rect().normalized();
            o.box = QRectF(a.x() * s.width(), a.y() * s.height(), a.width() * s.width(), a.height() * s.height());
            o.locked = f->isReadOnly();
            o.label = f->uiName().isEmpty() ? f->name() : f->uiName();
            if (f->type() == Poppler::FormField::FormText) {
                const auto *t = static_cast<const Poppler::FormFieldText *>(f.get());
                o.kind = QStringLiteral("text");
                o.value = t->text();
                o.lines = t->textType() == Poppler::FormFieldText::Multiline;
                o.most = t->maximumLength();
                o.size = t->getFontSize();
                if (t->isPassword()) o.kind = QStringLiteral("secret");
            } else if (f->type() == Poppler::FormField::FormButton) {
                const auto *b = static_cast<const Poppler::FormFieldButton *>(f.get());
                if (b->buttonType() == Poppler::FormFieldButton::Push) continue;
                o.kind = b->buttonType() == Poppler::FormFieldButton::Radio ? QStringLiteral("radio") : QStringLiteral("box");
                o.value = b->state() ? QStringLiteral("1") : QString();
            } else if (f->type() == Poppler::FormField::FormChoice) {
                const auto *c = static_cast<const Poppler::FormFieldChoice *>(f.get());
                o.kind = QStringLiteral("choice");
                o.choices = c->choices();
                const QList<int> now = c->currentChoices();
                o.value = !now.isEmpty() ? o.choices.value(now.first()) : c->isEditable() ? c->editChoice() : QString();
            } else {
                continue;
            }
            out.append(o);
        }
        return out;
    }
    bool fill(int i, int id, const QString &value) override
    {
        const auto p = m_doc->page(i);
        if (!p) return false;
        for (const auto &f : p->formFields()) {
            if (f->id() != id || f->isReadOnly()) continue;
            if (f->type() == Poppler::FormField::FormText) {
                static_cast<Poppler::FormFieldText *>(f.get())->setText(value);
            } else if (f->type() == Poppler::FormField::FormButton) {
                static_cast<Poppler::FormFieldButton *>(f.get())->setState(!value.isEmpty());
            } else if (f->type() == Poppler::FormField::FormChoice) {
                auto *c = static_cast<Poppler::FormFieldChoice *>(f.get());
                const int at = int(c->choices().indexOf(value));
                if (at >= 0) c->setCurrentChoices({at});
                else if (c->isEditable()) c->setEditChoice(value);
                else return false;
            }
            return true;
        }
        return false;
    }
    bool mark(int i, const Mark &m) override
    {
        const auto p = m_doc->page(i);
        if (!p) return false;
        const QSizeF s = p->pageSizeF();
        const auto rel = [&s](const QPointF &q) { return QPointF(q.x() / s.width(), q.y() / s.height()); };
        const auto relr = [&rel](const QRectF &r) { return QRectF(rel(r.topLeft()), rel(r.bottomRight())); };
        std::unique_ptr<Poppler::Annotation> a;
        Poppler::Annotation::Style style;
        style.setColor(m.colour);
        if (m.kind == QLatin1String("ink")) {
            auto ink = std::make_unique<Poppler::InkAnnotation>();
            QList<QVector<QPointF>> paths;
            QRectF all;
            for (const auto &l : m.lines) {
                QVector<QPointF> to;
                for (const QPointF &q : l) {
                    to << rel(q);
                    const QRectF dot(q - QPointF(m.width, m.width), QSizeF(2 * m.width, 2 * m.width));
                    all = all.isNull() ? dot : all | dot;
                }
                paths << to;
            }
            ink->setBoundary(relr(all));
            ink->setInkPaths(paths);
            style.setWidth(m.width);
            a = std::move(ink);
        } else if (m.kind == QLatin1String("text") || m.kind == QLatin1String("note")) {
            const bool on = m.kind == QLatin1String("text");
            auto t = std::make_unique<Poppler::TextAnnotation>(on ? Poppler::TextAnnotation::InPlace : Poppler::TextAnnotation::Linked);
            t->setBoundary(relr(m.boxes.value(0)));
            t->setContents(m.text);
            if (on) {
                QFont f(QStringLiteral("Helvetica"));
                f.setPointSizeF(m.width);
                t->setTextFont(f);
                t->setTextColor(m.colour);
                style.setColor(Qt::transparent);        // the paper behind it is the page's
                style.setWidth(0);
            } else {
                t->setTextIcon(QStringLiteral("Note"));
            }
            a = std::move(t);
        } else {
            auto h = std::make_unique<Poppler::HighlightAnnotation>();
            h->setHighlightType(m.kind == QLatin1String("underline") ? Poppler::HighlightAnnotation::Underline
                                : m.kind == QLatin1String("strike")  ? Poppler::HighlightAnnotation::StrikeOut
                                                                     : Poppler::HighlightAnnotation::Highlight);
            QList<Poppler::HighlightAnnotation::Quad> quads;
            QRectF all;
            for (const QRectF &b : m.boxes) {
                Poppler::HighlightAnnotation::Quad q;
                const QRectF r = relr(b);
                q.points[0] = r.bottomLeft(); q.points[1] = r.bottomRight(); q.points[2] = r.topRight(); q.points[3] = r.topLeft();
                q.capStart = q.capEnd = false;
                q.feather = 0.1;
                quads << q;
                all = all.isNull() ? r : all | r;
            }
            h->setHighlightQuads(quads);
            h->setBoundary(all);
            a = std::move(h);
        }
        a->setStyle(style);
        a->setUniqueName(m.name);
        a->setCreationDate(QDateTime::currentDateTime());
        a->setModificationDate(QDateTime::currentDateTime());
        a->setFlags(Poppler::Annotation::Flags());
        p->addAnnotation(a.get());
        return true;
    }
    QList<Mark> marks(int i) override
    {
        QList<Mark> out;
        const auto p = m_doc->page(i);
        if (!p) return out;
        const QSizeF s = p->pageSizeF();
        for (const auto &a : p->annotations()) {
            Mark m;
            switch (a->subType()) {
            case Poppler::Annotation::AText: m.kind = static_cast<const Poppler::TextAnnotation *>(a.get())->textType() == Poppler::TextAnnotation::InPlace ? QStringLiteral("text") : QStringLiteral("note"); break;
            case Poppler::Annotation::AHighlight: m.kind = QStringLiteral("highlight"); break;
            case Poppler::Annotation::AInk: m.kind = QStringLiteral("ink"); break;
            case Poppler::Annotation::ALine: case Poppler::Annotation::AGeom: case Poppler::Annotation::AStamp: m.kind = QStringLiteral("drawing"); break;
            default: continue;
            }
            const QRectF r = a->boundary().normalized();
            m.boxes << QRectF(r.x() * s.width(), r.y() * s.height(), r.width() * s.width(), r.height() * s.height());
            m.text = a->contents();
            m.name = a->uniqueName();
            out << m;
        }
        return out;
    }
    bool unmark(int i, const QString &name) override
    {
        const auto p = m_doc->page(i);
        if (!p) return false;
        for (auto &a : p->annotations())
            if (a->uniqueName() == name) {
                p->removeAnnotation(a.release());       // which also deletes it
                return true;
            }
        return false;
    }
    QVariantList outline() override
    {
        QVariantList out;
        walk(m_doc->outline(), 0, out);
        return out;
    }
    QVariantMap about() override
    {
        QVariantMap m;
        for (const QString &k : m_doc->infoKeys()) {
            const QString v = m_doc->info(k).simplified();
            if (!v.isEmpty()) m.insert(k.toLower(), v);
        }
        for (const char *k : {"CreationDate", "ModDate"}) {
            const QDateTime d = m_doc->date(QLatin1String(k));
            if (d.isValid()) m.insert(QString::fromLatin1(k).toLower(), d.toLocalTime());
        }
        const auto v = m_doc->getPdfVersion();
        m.insert(QStringLiteral("version"), QStringLiteral("%1.%2").arg(v.major).arg(v.minor));
        m.insert(QStringLiteral("locked"), m_doc->isEncrypted());
        return m;
    }
    bool may(const QString &what) const override
    {
        return what == QLatin1String("copy") ? m_doc->okToCopy() : what == QLatin1String("mark") ? m_doc->okToAddNotes()
             : what == QLatin1String("fill") ? m_doc->okToFillForm() : what == QLatin1String("print") ? m_doc->okToPrint() : false;
    }
    bool save(const QString &to) override
    {
        const auto c = m_doc->pdfConverter();
        c->setOutputFileName(to);
        c->setPDFOptions(Poppler::PDFConverter::WithChanges);
        return c->convert();
    }

private:
    static void place(const Poppler::LinkDestination &d, int &page, double &top)
    {
        page = d.pageNumber() - 1;
        top = d.isChangeTop() ? qBound(0.0, d.top(), 1.0) : 0;
    }
    void walk(const QVector<Poppler::OutlineItem> &in, int level, QVariantList &out)
    {
        if (level > 12) return;
        for (const Poppler::OutlineItem &i : in) {
            if (out.size() > 5000) return;
            int page = -1;
            double top = 0;
            if (const auto d = i.destination()) place(*d, page, top);
            out << QVariantMap{{QStringLiteral("title"), i.name().simplified()}, {QStringLiteral("level"), level}, {QStringLiteral("page"), page}, {QStringLiteral("top"), top}};
            if (i.hasChildren()) walk(i.children(), level + 1, out);
        }
    }
    std::unique_ptr<Poppler::Document> m_doc;
};

extern "C" Q_DECL_EXPORT Pdf::Document *symbiote_pdf_2() { return new PopplerDocument; }
