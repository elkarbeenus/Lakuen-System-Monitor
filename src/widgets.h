#pragma once
#include "history.h"
#include <QFrame>
#include <QLabel>
#include <QMouseEvent>
#include <QPointer>
#include <QVBoxLayout>
#include <functional>

namespace theme {
inline const QColor bg("#101216"), side("#14161b"), card("#1a1d23"), raised("#242831"), line("#2c313b"), text("#efefef"), dim("#a0a6b1"), faint("#737a87");
inline const QColor blue("#338ced"), orange("#e76624"), aqua("#00a888"), yellow("#d28e05"), magenta("#e24d8b"), green("#0aac23"), violet("#9887ef"), red("#eb6263");
inline const QColor good("#0aac23"), warn("#fbb315"), critical("#dc3c3d");
QString sheet();
}
using Fmt = QString (*)(double);
QPixmap icon(const QString &name, const QColor &c, int px, qreal dpr);

// Line chart over time. One axis; hover shows all values at that moment.
class Graph : public QWidget {
    Q_OBJECT
public:
    struct Line { QString key, name; QColor color; bool low = false; };   // low: keep dips instead of peaks when points are thinned out
    Graph(const QString &title, const History *h, QVector<Line> lines, Fmt fmt, double fixedMax = 0, QWidget *parent = nullptr);
    void setMax(double m) { m_max = m; }
    void setWhole(bool on) { m_whole = on; update(); }     // the whole recording instead of the latest minutes
    void setHistory(const History *h) { m_h = h; update(); }
    int span() const;
    static int windowSeconds;                             // shared by all charts
    QSize sizeHint() const override { return {360, 190}; }
    QSize minimumSizeHint() const override { return {220, 170}; }
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override { m_mouse = e->position().x(); update(); }
    void leaveEvent(QEvent *) override { m_mouse = -1; update(); }
private:
    QString m_title; const History *m_h; QVector<Line> m_lines; Fmt m_fmt; double m_max; double m_mouse = -1; bool m_whole = false;
};

// Big number with a small curve; click opens the page behind it.
class Tile : public QWidget {
    Q_OBJECT
public:
    Tile(const QString &title, const QColor &c, const History *h, const QString &key, double max);
    void set(const QString &value, const QString &sub, double fill) { m_value = value; m_sub = sub; m_fill = fill; setAccessibleDescription(value + ", " + sub); update(); }
    void setMax(double m) { m_max = m; }
    void setKey(const QString &k) { m_key = k; }
    QSize sizeHint() const override { return {260, 128}; }
    QSize minimumSizeHint() const override { return {200, 128}; }
signals:
    void clicked();
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override { emit clicked(); }
    void keyPressEvent(QKeyEvent *e) override;
    void enterEvent(QEnterEvent *) override { m_over = true; update(); }
    void leaveEvent(QEvent *) override { m_over = false; update(); }
private:
    QString m_title, m_value, m_sub, m_key; QColor m_c; const History *m_h; double m_max, m_fill = NaN; bool m_over = false;
};

// Ranked list: who is using this part right now?
class TopList : public QWidget {
public:
    struct Row { QString name, value; double part; };     // part: 0..1
    TopList(const QString &title, const QColor &c) : m_title(title), m_c(c) { setAccessibleName(title); }
    void set(QVector<Row> r, const QString &empty = {}) { m_rows = std::move(r); m_empty = empty; update(); }
    QSize sizeHint() const override { return {260, 236}; }
    QSize minimumSizeHint() const override { return {200, 236}; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_title, m_empty; QColor m_c; QVector<Row> m_rows;
};

class CoreGrid : public QWidget {
public:
    explicit CoreGrid(const History *h) : m_h(h) { QSizePolicy p(QSizePolicy::Expanding, QSizePolicy::Fixed); p.setHeightForWidth(true); setSizePolicy(p); }
    void set(const QVector<Core> &c) { const bool n = c.size() != m_c.size(); m_c = c; if (n) updateGeometry(); update(); }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override;
    QSize sizeHint() const override { return {600, heightForWidth(600)}; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    int columns(int w) const;
    const History *m_h; QVector<Core> m_c;
};

// Stacked bar with legend, e.g. programs / cache / free.
class Stack : public QWidget {
public:
    struct Part { QString name; double value; QColor color; };
    void set(QVector<Part> p, Fmt f) { m_p = std::move(p); m_f = f; update(); }
    QSize sizeHint() const override { return {400, 62}; }
    QSize minimumSizeHint() const override { return {200, 62}; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVector<Part> m_p; Fmt m_f = nullptr;
};

class Card : public QFrame {
public:
    explicit Card(const QString &title = {});
    QVBoxLayout *box;
};

// Label / value pairs in columns.
class Facts : public QWidget {
public:
    explicit Facts(int columns = 2);
    void set(const QString &label, const QString &value);
private:
    class QGridLayout *m_grid; int m_cols; QHash<QString, QLabel *> m_v;
};

class InsightList : public QWidget {
public:
    InsightList();
    void set(const QVector<Insight> &v);
private:
    QVBoxLayout *m_box; QString m_sig;
};
