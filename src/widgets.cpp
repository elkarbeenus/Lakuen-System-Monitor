#include "widgets.h"
#include <QGridLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
#include <algorithm>

int Graph::windowSeconds = 60;

QString theme::sheet()
{
    return R"(
* { font-size: 13px; }
QWidget { color: #efefef; background: transparent; }
QMainWindow, QDialog, QMessageBox, #root { background: #101216; }
#side { background: #14161b; }
#h1 { font-size: 21px; font-weight: 600; }
#h2 { font-size: 14px; font-weight: 600; }
#dim { color: #a0a6b1; }
#card { background: #1a1d23; border-radius: 10px; }
#nav { background: transparent; text-align: left; padding: 8px 12px; border: none; border-radius: 7px; color: #c3c8d1; }
#nav:hover { background: #1e2128; }
#nav:checked { background: #272c37; color: #ffffff; font-weight: 600; }
QPushButton { background: #2a2f39; border: 1px solid #383e4a; border-radius: 6px; padding: 6px 14px; }
QPushButton:hover { background: #343a46; }
QPushButton:focus, QComboBox:focus, QLineEdit:focus, QSpinBox:focus, QCheckBox:focus { border: 1px solid #338ced; }
QPushButton:disabled, QComboBox:disabled, QSpinBox:disabled { color: #6c7380; background: #1f232a; }
#primary { background: #2370cd; border-color: #2370cd; font-weight: 600; }
#primary:hover { background: #257de0; }
#danger { background: #7d2526; border-color: #a83132; }
#danger:disabled { background: #2a1d20; border-color: #3d2628; color: #7d6668; }
#banner { background: #18324f; border-radius: 8px; }
QLineEdit, QComboBox, QSpinBox { background: #14161b; border: 1px solid #383e4a; border-radius: 6px; padding: 5px 9px; min-height: 18px; }
QComboBox QAbstractItemView { background: #1a1d23; selection-background-color: #2370cd; border: 1px solid #383e4a; }
QComboBox::drop-down { border: none; width: 24px; } QComboBox::down-arrow { image: url(:/down.svg); width: 12px; height: 12px; }
QSpinBox::up-button, QSpinBox::down-button { border: none; width: 20px; background: transparent; } QSpinBox::up-arrow { image: url(:/up.svg); width: 10px; height: 10px; } QSpinBox::down-arrow { image: url(:/down.svg); width: 10px; height: 10px; }
QTableView, QTableWidget { background: #1a1d23; alternate-background-color: #1d2027; border: none; border-radius: 10px; selection-background-color: #23446b; gridline-color: transparent; }
QHeaderView { background: #1a1d23; }
QHeaderView::section { background: #1a1d23; color: #a0a6b1; border: none; border-bottom: 1px solid #2c313b; padding: 7px 3px; font-weight: 600; }
QTableView::item { padding: 3px 8px; }
QScrollArea { border: none; }
QScrollBar:vertical { width: 10px; background: transparent; } QScrollBar:horizontal { height: 10px; background: transparent; }
QScrollBar::handle { background: #3a404c; border-radius: 5px; min-height: 30px; min-width: 30px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; } QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QCheckBox { spacing: 8px; border: 1px solid transparent; }
QCheckBox::indicator { width: 17px; height: 17px; border-radius: 4px; border: 1px solid #596172; background: #14161b; }
QCheckBox::indicator:checked { background: #338ced; border-color: #338ced; image: url(:/check.svg); }
QSlider::groove:horizontal { height: 4px; background: #2c313b; border-radius: 2px; }
QSlider::sub-page:horizontal { background: #338ced; border-radius: 2px; }
QSlider::handle:horizontal { width: 16px; margin: -6px 0; border-radius: 8px; background: #efefef; }
QToolTip { background: #242831; color: #efefef; border: 1px solid #383e4a; padding: 4px; }
QMenu { background: #1a1d23; border: 1px solid #383e4a; } QMenu::item { padding: 6px 22px; } QMenu::item:selected { background: #2370cd; }
QProgressBar { background: #14161b; border: none; border-radius: 4px; height: 8px; } QProgressBar::chunk { background: #338ced; border-radius: 4px; }
)";
}

QPixmap icon(const QString &name, const QColor &c, int px, qreal dpr)
{
    static const QHash<QString, const char *> P{
        {"home", "<path d='M4 11l8-7 8 7v9H4z'/><path d='M10 20v-6h4v6'/>"},
        {"cpu", "<rect x='6' y='6' width='12' height='12' rx='2'/><path d='M9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4'/>"},
        {"gpu", "<rect x='3' y='6' width='19' height='11' rx='2'/><circle cx='9' cy='11.5' r='2.6'/><circle cx='16' cy='11.5' r='2.6'/><path d='M3 4v17'/>"},
        {"ram", "<rect x='2' y='7' width='20' height='9' rx='1.5'/><path d='M6 10v3M10 10v3M14 10v3M18 10v3M5 16v3M9 16v3M15 16v3M19 16v3'/>"},
        {"disk", "<rect x='3' y='4' width='18' height='16' rx='2'/><path d='M3 14h18M7 17h2M17 17h.1'/>"},
        {"net", "<path d='M7 20V5M3 9l4-4 4 4M17 4v15M13 15l4 4 4-4'/>"},
        {"procs", "<path d='M8 6h13M8 12h13M8 18h13M3.5 6h.1M3.5 12h.1M3.5 18h.1'/>"},
        {"temp", "<path d='M14 14V5a2 2 0 0 0-4 0v9a4 4 0 1 0 4 0z'/><path d='M12 9v8'/>"},
        {"control", "<path d='M4 7h9M17 7h3M4 17h3M11 17h9'/><circle cx='15' cy='7' r='2'/><circle cx='9' cy='17' r='2'/>"},
        {"fps", "<path d='M2 13h4l3-8 5 14 3-6h5'/>"},
        {"crash", "<path d='M13 2L5 13.5h6L10 22l9-12h-6.5z'/>"},
        {"rec", "<circle cx='12' cy='12' r='9'/><circle cx='12' cy='12' r='3.5' fill='COL'/>"},
        {"info", "<rect x='3' y='4' width='18' height='12' rx='2'/><path d='M8 20h8M12 16v4'/>"},
        {"settings", "<circle cx='12' cy='12' r='3'/><path d='M12 2.5v4M12 17.5v4M2.5 12h4M17.5 12h4M5.3 5.3l2.8 2.8M15.9 15.9l2.8 2.8M5.3 18.7l2.8-2.8M15.9 8.1l2.8-2.8'/>"},
        {"good", "<circle cx='12' cy='12' r='9'/><path d='M8 12.5l3 3 5-6'/>"},
        {"note", "<circle cx='12' cy='12' r='9'/><path d='M12 11v5M12 7.6v.1'/>"},
        {"warn", "<path d='M12 3.5L22 20H2z'/><path d='M12 10v4.5M12 17.2v.1'/>"},
    };
    QString svg = QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='COL' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'>%1</svg>").arg(P.value(name));
    svg.replace("COL", c.name());
    QPixmap pm(QSize(px, px) * dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    QSvgRenderer(svg.toUtf8()).render(&p);
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

static QFont sized(QFont f, int px, bool bold = false) { f.setPixelSize(px); f.setWeight(bold ? QFont::DemiBold : QFont::Normal); return f; }
static void cardBg(QPainter &p, const QRectF &r, bool over = false)
{
    p.setPen(Qt::NoPen); p.setBrush(over ? QColor("#20242c") : theme::card); p.drawRoundedRect(r, 10, 10);
}
static double niceMax(double v)
{
    if (!(v > 0)) return 1;
    const double e = std::pow(10, std::floor(std::log10(v)));
    for (double m : {1.0, 2.0, 5.0, 10.0}) if (v <= m * e) return m * e;
    return 10 * e;
}

// Points of a series inside the visible time window, at most one per pixel (the highest, or the lowest).
static QVector<QPolygonF> curve(const History *h, const QString &key, const QRectF &r, double max, int seconds, bool low = false)
{
    QVector<QPolygonF> out;
    const auto *v = h->series(key);
    if (!v || h->times().isEmpty() || max <= 0) return out;
    const auto &t = h->times();
    const qint64 now = t.last(), from = now - seconds * 1000LL;
    int i = int(std::lower_bound(t.begin(), t.end(), from) - t.begin());
    if (i > 0) i--;
    QPolygonF cur; qint64 lastT = 0;
    for (; i < t.size() && i < v->size(); i++) {
        const double val = (*v)[i];
        if (!ok(val) || (lastT && t[i] - lastT > 12000)) { if (!cur.isEmpty()) out.append(cur); cur.clear(); if (!ok(val)) continue; }
        const double x = std::max(r.left(), r.right() - double(now - t[i]) / (seconds * 1000.0) * r.width());
        const double y = r.bottom() - std::clamp(val / max, 0.0, 1.0) * r.height();
        if (!cur.isEmpty() && x - cur.last().x() < 1.0) cur.last().setY(low ? std::max(cur.last().y(), y) : std::min(cur.last().y(), y));
        else cur.append({x, y});
        lastT = t[i];
    }
    if (!cur.isEmpty()) out.append(cur);
    return out;
}
static void drawCurve(QPainter &p, const QVector<QPolygonF> &polys, const QRectF &r, const QColor &c, bool wash, double width = 2)
{
    for (const QPolygonF &l : polys) {
        if (wash && l.size() > 1) {
            QPolygonF a = l; a.append({l.last().x(), r.bottom()}); a.append({l.first().x(), r.bottom()});
            QColor f = c; f.setAlphaF(0.12f);
            p.setPen(Qt::NoPen); p.setBrush(f); p.drawPolygon(a);
        }
        p.setBrush(Qt::NoBrush); p.setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.drawPolyline(l);
    }
}

Graph::Graph(const QString &title, const History *h, QVector<Line> lines, Fmt fmt, double fixedMax, QWidget *parent)
    : QWidget(parent), m_title(title), m_h(h), m_lines(std::move(lines)), m_fmt(fmt), m_max(fixedMax)
{
    setMouseTracking(true); setAccessibleName(title);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
}

int Graph::span() const { return m_whole && m_h->times().size() > 1 ? std::max(10, int((m_h->times().last() - m_h->times().first()) / 1000)) : windowSeconds; }

void Graph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int windowSeconds = span();
    cardBg(p, rect());
    p.setFont(sized(font(), 13, true)); p.setPen(theme::text);
    p.drawText(QRect(14, 10, width() - 28, 18), Qt::AlignLeft | Qt::AlignVCenter, m_title);

    // Legend with current values; text stays in text colours, the dash carries the identity
    p.setFont(sized(font(), 12));
    double x = 14; const int ly = 32;
    for (const Line &l : m_lines) {
        const QString s = (m_lines.size() > 1 ? l.name + "  " : QString()) + (m_whole ? (m_lines.size() > 1 ? QString() : l.name) : m_fmt(m_h->last(l.key)));
        const int w = p.fontMetrics().horizontalAdvance(s);
        if (x + w + 20 > width() - 8 && x > 14) break;
        p.setPen(QPen(l.color, 3, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(x + 1, ly + 8), QPointF(x + 11, ly + 8));
        p.setPen(theme::dim); p.drawText(QRectF(x + 18, ly, w + 4, 16), Qt::AlignVCenter, s);
        x += w + 36;
    }

    double max = m_max;
    if (max <= 0) {
        const qint64 from = m_h->times().isEmpty() ? 0 : m_h->times().last() - windowSeconds * 1000LL;
        for (const Line &l : m_lines)
            if (const auto *v = m_h->series(l.key))
                for (int i = v->size() - 1; i >= 0 && m_h->times()[i] >= from; i--) if (ok((*v)[i])) max = std::max(max, double((*v)[i]));
        if (m_fmt == &rate) max = std::max(max, 9e4);     // an idle drive still needs a readable axis
        max = niceMax(max * 1.05);
    }
    p.setFont(sized(font(), 11));
    int axis = 0;
    for (int i = 0; i <= 2; i++) axis = std::max(axis, p.fontMetrics().horizontalAdvance(m_fmt(max * i / 2)));
    const QRectF r(14, 58, width() - 28 - axis - 8, height() - 58 - 26);
    for (int i = 0; i <= 2; i++) {
        const double y = r.bottom() - r.height() * i / 2;
        p.setPen(QPen(theme::line, 1)); p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        p.setPen(theme::faint); p.drawText(QRectF(r.right() + 8, y - 8, axis + 4, 16), Qt::AlignVCenter | Qt::AlignLeft, m_fmt(max * i / 2));
    }
    auto ago = [](int s) { return s < 120 ? QString("%1 s").arg(s) : s < 7200 ? QString("%1 min").arg(s / 60) : QString("%1 h").arg(num(s / 3600.0, 1)); };
    p.drawText(QRectF(r.left(), r.bottom() + 4, 120, 16), Qt::AlignLeft | Qt::AlignVCenter, m_whole ? QString("0") : QString::fromUtf8("−") + ago(windowSeconds));
    p.drawText(QRectF(r.right() - 80, r.bottom() + 4, 80, 16), Qt::AlignRight | Qt::AlignVCenter, m_whole ? ago(windowSeconds) : L("now", "jetzt"));

    p.save(); p.setClipRect(r.adjusted(-1, -2, 1, 2));
    for (const Line &l : m_lines) drawCurve(p, curve(m_h, l.key, r, max, windowSeconds, l.low), r, l.color, m_lines.size() == 1);
    p.restore();

    const auto &t = m_h->times();
    if (m_mouse < r.left() || m_mouse > r.right() || t.isEmpty()) return;
    const qint64 want = t.last() - qint64((r.right() - m_mouse) / r.width() * windowSeconds * 1000);
    int i = int(std::lower_bound(t.begin(), t.end(), want) - t.begin());
    if (i > 0 && (i >= t.size() || want - t[i - 1] < t[i] - want)) i--;
    const double cx = r.right() - double(t.last() - t[i]) / (windowSeconds * 1000.0) * r.width();
    if (cx < r.left() - 2) return;
    p.setPen(QPen(theme::dim, 1)); p.drawLine(QPointF(cx, r.top()), QPointF(cx, r.bottom()));
    QStringList rows{m_whole ? L("after %1", "nach %1").arg(duration((t[i] - t.first()) / 1000)) : L("%1 s ago", "vor %1 s").arg((t.last() - t[i]) / 1000)};
    for (const Line &l : m_lines) {
        const auto *v = m_h->series(l.key);
        const double val = v ? double((*v)[i]) : NaN;
        rows << (m_lines.size() > 1 ? l.name + "  " : QString()) + m_fmt(val);
        if (!ok(val)) continue;
        p.setPen(QPen(theme::card, 2)); p.setBrush(l.color);
        p.drawEllipse(QPointF(cx, r.bottom() - std::clamp(val / max, 0.0, 1.0) * r.height()), 5, 5);
    }
    p.setFont(sized(font(), 12));
    int w = 0;
    for (const QString &s : rows) w = std::max(w, p.fontMetrics().horizontalAdvance(s));
    QRectF b(cx + 12, r.top(), w + 34, rows.size() * 17 + 10);
    if (b.right() > width() - 6) b.moveRight(cx - 12);
    if (b.bottom() > height() - 4) b.moveBottom(height() - 4);
    p.setPen(QPen(theme::line, 1)); p.setBrush(theme::raised); p.drawRoundedRect(b, 6, 6);
    for (int k = 0; k < rows.size(); k++) {
        const double y = b.top() + 5 + k * 17;
        if (k) { p.setPen(QPen(m_lines[k - 1].color, 3, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(b.left() + 9, y + 8), QPointF(b.left() + 17, y + 8)); }
        p.setPen(k ? theme::text : theme::dim); p.drawText(QRectF(b.left() + (k ? 25 : 9), y, w + 20, 17), Qt::AlignVCenter, rows[k]);
    }
}

Tile::Tile(const QString &title, const QColor &c, const History *h, const QString &key, double max) : m_title(title), m_key(key), m_c(c), m_h(h), m_max(max)
{
    setCursor(Qt::PointingHandCursor); setFocusPolicy(Qt::TabFocus); setAccessibleName(title);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}
void Tile::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Space) emit clicked();
    else QWidget::keyPressEvent(e);
}
void Tile::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    cardBg(p, rect(), m_over);
    if (hasFocus()) { p.setPen(QPen(theme::blue, 1.5)); p.setBrush(Qt::NoBrush); p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 9, 9); }
    double max = m_max;
    if (max <= 0 && m_h->series(m_key)) {
        const auto *v = m_h->series(m_key);
        for (int i = std::max(0, int(v->size()) - 130); i < v->size(); i++) if (ok((*v)[i])) max = std::max(max, double((*v)[i]));
        max = std::max(1e5, max * 1.1);
    }
    const QRectF sp(14, 74, width() - 28, height() - 74 - 12);
    drawCurve(p, curve(m_h, m_key, sp, max, 60), sp, m_c, true);
    p.setPen(QPen(m_c, 4, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(16, 15), QPointF(16, 25));
    p.setFont(sized(font(), 13)); p.setPen(theme::dim); p.drawText(QRect(26, 10, width() - 40, 20), Qt::AlignVCenter, m_title);
    p.setFont(sized(font(), 25, true)); p.setPen(theme::text);
    p.drawText(QRect(14, 30, width() - 28, 32), Qt::AlignVCenter, m_value);
    const int used = p.fontMetrics().horizontalAdvance(m_value) + 28;
    p.setFont(sized(font(), 12)); p.setPen(theme::dim);
    p.drawText(QRect(used, 34, width() - used - 14, 28), Qt::AlignRight | Qt::AlignVCenter, p.fontMetrics().elidedText(m_sub, Qt::ElideRight, width() - used - 14));
}

void TopList::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    cardBg(p, rect());
    p.setFont(sized(font(), 14, true)); p.setPen(theme::text);
    p.drawText(QRect(14, 10, width() - 28, 20), Qt::AlignVCenter, p.fontMetrics().elidedText(m_title, Qt::ElideRight, width() - 28));
    p.setFont(sized(font(), 13));
    if (m_rows.isEmpty()) { p.setPen(theme::dim); p.drawText(QRect(14, 40, width() - 28, 60), Qt::AlignTop | Qt::TextWordWrap, m_empty); return; }
    double y = 40;
    for (const Row &r : m_rows) {
        const int vw = p.fontMetrics().horizontalAdvance(r.value);
        p.setPen(theme::text); p.drawText(QRectF(14, y, width() - 40 - vw, 18), Qt::AlignVCenter, p.fontMetrics().elidedText(r.name, Qt::ElideRight, width() - 40 - vw));
        p.setPen(theme::dim); p.drawText(QRectF(width() - 14 - vw - 2, y, vw + 2, 18), Qt::AlignVCenter | Qt::AlignRight, r.value);
        const QRectF track(14, y + 21, width() - 28, 6);
        p.setPen(Qt::NoPen); p.setBrush(theme::raised); p.drawRoundedRect(track, 3, 3);
        const double w = track.width() * std::clamp(r.part, 0.0, 1.0);
        if (w >= 1) { p.setBrush(m_c); p.drawRoundedRect(QRectF(track.topLeft(), QSizeF(std::max(6.0, w), 6)), 3, 3); }
        y += 38;
    }
}

int CoreGrid::columns(int w) const
{
    const int n = std::max(1, int(m_c.size()));
    int c = std::clamp(w / 118, 1, n);
    while (c > 1 && n % c) c--;                           // full rows only
    return c;
}
int CoreGrid::heightForWidth(int w) const { const int c = columns(w); return m_c.isEmpty() ? 70 : int((m_c.size() + c - 1) / c) * 88 - 8; }
void CoreGrid::paintEvent(QPaintEvent *)
{
    if (m_c.isEmpty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int c = columns(width());
    const double w = (width() - (c - 1) * 8.0) / c;
    QHash<int, int> cnt;
    for (int i = 0; i < m_c.size(); i++) {
        const Core &k = m_c[i];
        const QRectF r(i % c * (w + 8), i / c * 88, w, 80);
        p.setPen(Qt::NoPen); p.setBrush(theme::raised); p.drawRoundedRect(r, 7, 7);
        const QRectF g = r.adjusted(0, 42, 0, 0);
        p.save(); QPainterPath cl; cl.addRoundedRect(r, 7, 7); p.setClipPath(cl);
        drawCurve(p, curve(m_h, QString("cpu.core%1").arg(i), g, 100, 60), g, theme::blue, true, 1.5);
        p.restore();
        p.setFont(sized(font(), 11)); p.setPen(theme::dim);
        const int th = cnt[k.coreId]++;
        p.drawText(r.adjusted(8, 5, -8, 0), Qt::AlignLeft | Qt::AlignTop, L("Core %1", "Kern %1").arg(k.coreId) + (th ? QString::fromUtf8("·%1").arg(th + 1) : QString()));
        p.drawText(r.adjusted(8, 24, -8, 0), Qt::AlignLeft | Qt::AlignTop, mhz(k.mhz));
        p.setFont(sized(font(), 13, true)); p.setPen(theme::text);
        p.drawText(r.adjusted(8, 4, -8, 0), Qt::AlignRight | Qt::AlignTop, pct(k.usage));
    }
}

void Stack::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    double sum = 0;
    for (auto &x : m_p) sum += std::max(0.0, x.value);
    if (sum <= 0) return;
    QPainterPath cl; cl.addRoundedRect(QRectF(0, 2, width(), 20), 4, 4);
    p.save(); p.setClipPath(cl); p.setPen(Qt::NoPen);
    double x = 0;
    for (auto &s : m_p) {
        const double w = width() * std::max(0.0, s.value) / sum;
        if (w > 2) { p.setBrush(s.color); p.drawRect(QRectF(x, 2, w - 2, 20)); }
        x += w;
    }
    p.restore();
    p.setFont(sized(font(), 12));
    double lx = 0;
    for (auto &s : m_p) {
        const QString t = s.name + "  " + m_f(s.value);
        const int w = p.fontMetrics().horizontalAdvance(t);
        if (lx + w + 16 > width()) break;
        p.setPen(Qt::NoPen); p.setBrush(s.color); p.drawRoundedRect(QRectF(lx, 37, 10, 10), 3, 3);
        p.setPen(theme::dim); p.drawText(QRectF(lx + 16, 33, w + 4, 18), Qt::AlignVCenter, t);
        lx += w + 38;
    }
}

Card::Card(const QString &title)
{
    setObjectName("card");
    box = new QVBoxLayout(this);
    box->setContentsMargins(14, 12, 14, 14); box->setSpacing(10);
    if (!title.isEmpty()) { auto *l = new QLabel(title); l->setObjectName("h2"); box->addWidget(l); }
}

Facts::Facts(int columns) : m_grid(new QGridLayout(this)), m_cols(columns)
{
    m_grid->setContentsMargins(0, 0, 0, 0); m_grid->setHorizontalSpacing(16); m_grid->setVerticalSpacing(7);
    for (int i = 0; i < columns; i++) m_grid->setColumnStretch(i * 2 + 1, 1);
}
void Facts::set(const QString &label, const QString &value)
{
    QLabel *&v = m_v[label];
    if (!v) {
        const int n = m_v.size() - 1;
        auto *l = new QLabel(label); l->setObjectName("dim");
        v = new QLabel; v->setWordWrap(true); v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_grid->addWidget(l, n / m_cols, n % m_cols * 2, Qt::AlignTop); m_grid->addWidget(v, n / m_cols, n % m_cols * 2 + 1, Qt::AlignTop);
    }
    const QString t = value.isEmpty() ? QString::fromUtf8("–") : value;
    if (v->text() != t) v->setText(t);
}

InsightList::InsightList() : m_box(new QVBoxLayout(this)) { m_box->setContentsMargins(0, 0, 0, 0); m_box->setSpacing(8); }
void InsightList::set(const QVector<Insight> &v)
{
    QString sig;
    for (auto &i : v) sig += QString::number(i.level) + i.title + i.text;
    if (sig == m_sig) return;
    m_sig = sig;
    while (QLayoutItem *it = m_box->takeAt(0)) { if (it->widget()) it->widget()->deleteLater(); delete it; }
    for (const Insight &i : v) {
        auto *f = new QFrame; f->setObjectName("card");
        auto *h = new QHBoxLayout(f); h->setContentsMargins(14, 10, 14, 10); h->setSpacing(12);
        const QColor c = i.level == Insight::Good ? theme::good : i.level == Insight::Warn ? theme::warn : i.level == Insight::Critical ? theme::critical : theme::blue;
        auto *ic = new QLabel; ic->setPixmap(icon(i.level == Insight::Good ? "good" : i.level == Insight::Info ? "note" : "warn", c, 24, devicePixelRatioF()));
        auto *t = new QLabel(QString("<b>%1</b><br><span style='color:#a0a6b1'>%2</span>").arg(i.title.toHtmlEscaped(), i.text.toHtmlEscaped())); t->setWordWrap(true); t->setTextFormat(Qt::RichText);
        h->addWidget(ic, 0, Qt::AlignVCenter); h->addWidget(t, 1);
        m_box->addWidget(f);
    }
}
