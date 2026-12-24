#include "recorder.h"
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>

QString Recorder::folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/lakuen-system-monitor/recordings"; }
bool Recorder::start(const Snapshot &s)
{
    if (!QDir().mkpath(folder())) return false;
    m_f.setFileName(folder() + "/" + QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss") + ".csv");
    if (!m_f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    m_keys = History::flatten(s).keys(); m_stats.clear(); m_begin = s.ms; m_len = 0;
    m_f.write("time,top_gpu_program," + m_keys.join(',').toUtf8() + "\n");
    return true;
}
void Recorder::add(const Snapshot &s, const QString &app)
{
    if (!active() || !ok(s.cpu.usage)) return;
    const auto m = History::flatten(s);
    QString name = app; name.replace('"', "\"\"");
    QByteArray l = QDateTime::fromMSecsSinceEpoch(s.ms).toString(Qt::ISODateWithMs).toUtf8() + ",\"" + name.toUtf8() + "\"";
    for (const QString &k : m_keys) { const double v = m.value(k, NaN); l += ","; if (ok(v)) l += QByteArray::number(v, 'f', std::abs(v) < 1e5 ? 2 : 0); m_stats[k].add(v); }
    m_f.write(l + "\n"); m_f.flush();
    m_len = (s.ms - m_begin) / 1000;
}
void Recorder::stop() { m_f.close(); }
