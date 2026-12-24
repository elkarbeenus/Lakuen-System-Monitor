#pragma once
#include "types.h"
#include <QHash>
#include <QMap>

// Time series of the running session, one value per snapshot, NaN where nothing was measured.
class History {
public:
    static constexpr int Keep = 3900;
    void push(const Snapshot &s);
    double avg(const QString &key, int seconds) const;
    double last(const QString &key) const;
    const QVector<qint64> &times() const { return m_t; }
    const QVector<float> *series(const QString &key) const { auto it = m_v.constFind(key); return it == m_v.constEnd() ? nullptr : &*it; }
    static QMap<QString, double> flatten(const Snapshot &s);   // also used for recordings
private:
    QVector<qint64> m_t;
    QHash<QString, QVector<float>> m_v;
};

struct Insight { enum Level { Info, Good, Warn, Critical } level; QString title, text; };
QVector<Insight> analyse(const Snapshot &s, const History &h, const QVector<Proc> &procs);
