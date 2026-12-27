#include "SheetPaper.h"

#include "SheetPaint.h"

#include <QBuffer>
#include <QMarginsF>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>

#include <algorithm>
#include <cmath>

QByteArray pdfOf(SheetCore &book, QString *why)
{
    QByteArray out;
    QBuffer to(&out);
    to.open(QIODevice::WriteOnly);
    QPdfWriter w(&to);
    w.setCreator(QStringLiteral("Symbiote Sheet"));
    w.setPageSize(QPageSize(QPageSize::A4));
    w.setResolution(96);                    // as on the screen, and drawn sharp all the same
    SheetRules rules(book);
    SheetPainter paint(book, rules);
    paint.inks.ink = QColor(0x11, 0x11, 0x11), paint.inks.paper = Qt::white, paint.inks.muted = QColor(0x70, 0x70, 0x70);
    QPainter p;
    int pages = 0;
    for (const SheetP &sheet : book.sheets) {
        const SheetData &s = *sheet;
        const Meta &m = s.meta;
        int rows = 0, cols = 0;
        s.used(&rows, &cols, true);
        for (const Chart &c : m.charts) rows = qMax(rows, c.r2 + 1), cols = qMax(cols, c.c2 + 1);
        if (m.hidden || !rows || !cols) continue;
        SheetAxis ra, ca;
        ra.set(m.rowHeight, m.heights, m.grown, m.hiddenRows, MAX_ROWS);
        ca.set(m.colWidth, m.widths, {}, m.hiddenCols, MAX_COLS);
        w.setPageOrientation(m.across ? QPageLayout::Landscape : QPageLayout::Portrait);
        w.setPageMargins(QMarginsF(14, 14, 14, 16), QPageLayout::Millimeter);
        if (!p.isActive()) { if (!p.begin(&w)) { *why = QStringLiteral("It could not be drawn"); return {}; } } else { w.newPage(); }
        ++pages;
        const QRectF page(0, 0, w.width(), w.height());
        // One or two columns too many are no reason for a second page.
        const double wide = ca.at(cols), fits = page.width() / wide, z = m.fitWide ? qBound(0.3, fits, 1.0) : fits >= 0.6 ? qMin(1.0, fits) : 1.0, head = 22;
        paint.zoom = z;
        paint.lines = m.printGrid;
        const double room = page.height() - head - 16, repeat = ra.at(m.repeatRows);
        bool first = true;
        int number = 0;
        // Pieces of columns, and in each as many rows as fit.
        for (int c = 0; c < cols;) {
            int c2 = c;
            while (c2 + 1 < cols && (ca.at(c2 + 2) - ca.at(c)) * z <= page.width() + 0.5) ++c2;
            for (int r = 0; r < rows;) {
                const double top = r > 0 && m.repeatRows && r >= m.repeatRows ? repeat * z : 0;
                int r2 = r;
                while (r2 + 1 < rows && (ra.at(r2 + 2) - ra.at(r)) * z <= room - top) ++r2;
                if (!first) { w.newPage(); ++pages; }
                first = false;
                if (pages > 5000) { *why = QStringLiteral("That would be more than 5,000 pages"); return {}; }
                QFont f(QStringLiteral("Inter"));
                f.setPixelSize(10);
                p.setFont(f);
                p.setPen(paint.inks.muted);
                p.drawText(QRectF(0, 0, page.width(), 14), Qt::AlignLeft | Qt::AlignVCenter, m.name);
                p.drawText(QRectF(0, page.height() - 12, page.width(), 12), Qt::AlignRight | Qt::AlignVCenter, QString::number(++number));
                if (top > 0) paint.cells(p, s, ra, ca, {0, c, m.repeatRows - 1, c2}, {0, head}, {0, head, page.width(), top});
                const QRectF body(0, head + top, qMin(page.width(), (ca.at(c2 + 1) - ca.at(c)) * z + 1), (ra.at(r2 + 1) - ra.at(r)) * z + 1);
                paint.cells(p, s, ra, ca, {r, c, r2, c2}, body.topLeft(), body);
                for (const Chart &h : m.charts) {
                    const QPointF a((ca.at(h.c1) + h.x1 - ca.at(c)) * z, (ra.at(h.r1) + h.y1 - ra.at(r)) * z + body.top()), b((ca.at(h.c2) + h.x2 - ca.at(c)) * z, (ra.at(h.r2) + h.y2 - ra.at(r)) * z + body.top());
                    if (!QRectF(a, b).intersects(body)) continue;
                    p.save();
                    p.setClipRect(QRectF(0, body.top(), page.width(), room - top));
                    p.setRenderHint(QPainter::Antialiasing);
                    paintChart(p, QRectF(a, b), h, book, s, paint.inks, z, false);
                    p.restore();
                }
                r = r2 + 1;
            }
            c = c2 + 1;
        }
    }
    if (!pages) { *why = QStringLiteral("There is nothing on any sheet yet"); return {}; }
    p.end();
    return out;
}
