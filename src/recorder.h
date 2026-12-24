#pragma once
#include "history.h"
#include <QElapsedTimer>
#include <QFile>

// Writes every measurement to a CSV file and keeps min / average / max.
class Recorder {
public:
    struct Stat { double min = NaN, max = NaN, sum = 0; int n = 0; void add(double v) { if (!ok(v)) return; min = n ? std::min(min, v) : v; max = n ? std::max(max, v) : v; sum += v; n++; } double avg() const { return n ? sum / n : NaN; } };
    static QString folder();
    bool start(const Snapshot &s);
    void add(const Snapshot &s, const QString &topGpuApp);
    void stop();
    bool active() const { return m_f.isOpen(); }
    QString path() const { return m_f.fileName(); }
    qint64 seconds() const { return m_len; }
    const QMap<QString, Stat> &stats() const { return m_stats; }
private:
    QFile m_f; QStringList m_keys; QMap<QString, Stat> m_stats; qint64 m_begin = 0, m_len = 0;
};
