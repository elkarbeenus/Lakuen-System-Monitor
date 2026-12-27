#include "frames.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>

QString FrameReader::folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/lakuen-system-monitor/frames"; }
// With no_display MangoHud 0.8 never starts its log, so the display is transparent and moved off the screen
// (its recording dot ignores the transparency).
QString FrameReader::launchOption() { return "MANGOHUD_CONFIG=fps_only,alpha=0,background_alpha=0,offset_x=20000,autostart_log=1,log_interval=0,output_folder=" + folder() + " mangohud %command%"; }

bool FrameReader::Mango::header(const QByteArray &line)
{
    const auto c = line.trimmed().split(',');
    if (c.value(0) != "fps") return false;
    time = int(c.indexOf("frametime")); columns = int(c.size());
    return time > 0;
}
double FrameReader::Mango::frametime(const QByteArray &line) const
{
    const auto c = line.trimmed().split(',');
    if (time < 0 || c.size() != columns) return NaN;
    bool good = false; const double v = c[time].toDouble(&good);
    return good && v > 0 && v < 60000 ? v : NaN;
}

// PengVIn writes its frame counter about every five seconds, so this is an average over that time.
void FrameReader::Peng::line(QByteArray l)
{
    const bool count = l.contains("texture residency"), menuLine = l.contains("frontend menu changed");
    if (!count && !menuLine) return;
    static const QRegularExpression ansi("\x1b\\[[0-9;]*m"), num(" frame=(\\d+)");
    const QString s = QString::fromUtf8(l).remove(ansi);
    if (menuLine) { menu = s.contains("in_menu=true"); t = 0; fps = NaN; return; }
    const auto m = num.match(s);
    const QDateTime d = QDateTime::fromString(s.left(23) + "Z", Qt::ISODateWithMs);
    if (!m.hasMatch() || !d.isValid()) return;
    const qint64 now = d.toMSecsSinceEpoch(), f = m.captured(1).toLongLong();
    const double dt = (now - t) / 1000.0;
    fps = !menu && t && f > frame && dt > 1 && dt < 20 ? (f - frame) / dt : NaN;
    t = now; frame = f; at = now;
}

void FrameReader::open(const QString &path, bool mango)
{
    if (m_f.isOpen() && m_f.fileName() == path) return;
    close();
    m_f.setFileName(path);
    if (!m_f.open(QIODevice::ReadOnly)) return;
    m_isMango = mango; m_mango = {}; m_peng = {};
    if (mango) {
        for (int i = 0; i < 12 && !m_f.atEnd(); i++) if (m_mango.header(m_f.readLine(8192))) break;
        if (m_mango.time < 0) { close(); return; }        // header not written yet, or another file
        m_out.source = "MangoHud";
        static const QRegularExpression stamp("_\\d{4}-\\d\\d-\\d\\d_\\d\\d-\\d\\d-\\d\\d$");
        m_out.game = QFileInfo(path).completeBaseName().remove(stamp);
    } else { m_out.source = "PengVIn"; m_out.game = "PengVIn"; }
    if (m_f.size() - m_f.pos() > 65536) { m_f.seek(m_f.size() - 65536); m_f.readLine(); }   // only what happens now
}

void FrameReader::look(qint64 now)
{
    // MangoHud: the newest file that is still being written
    const auto files = QDir(m_folder).entryInfoList({"*.csv"}, QDir::Files, QDir::Time);
    for (const QFileInfo &f : files) {
        if (now - f.lastModified().toMSecsSinceEpoch() > 8000) break;
        if (!f.fileName().endsWith("_summary.csv")) { open(f.filePath(), true); if (m_f.isOpen()) return; }
    }
    // PengVIn: the log of the running process
    for (const QString &pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid[0].isDigit()) continue;
        QFile c("/proc/" + pid + "/comm");
        if (!c.open(QIODevice::ReadOnly) || c.readAll().trimmed() != "pengvin") continue;
        QString state;
        QFile e("/proc/" + pid + "/environ");
        if (e.open(QIODevice::ReadOnly)) for (const QByteArray &v : e.readAll().split('\0')) if (v.startsWith("XDG_STATE_HOME=")) state = QString::fromLocal8Bit(v.mid(15));
        if (state.isEmpty()) state = QDir::homePath() + "/.local/state";
        const auto logs = QDir(state + "/PengVIn/runs").entryInfoList({"*.log"}, QDir::Files, QDir::Time);
        if (!logs.isEmpty()) { open(logs.first().filePath(), false); return; }
    }
}

Frames FrameReader::poll(qint64 now)
{
    if (!m_looked || now - m_looked > 5000 || now < m_looked) { m_looked = now; if (!m_f.isOpen() || now - m_seen > 8000) look(now); }
    if (!m_f.isOpen()) return {};
    m_part += m_f.read(std::clamp<qint64>(m_f.size() - m_f.pos(), 0, 16 << 20));
    double sum = 0, worst = 0; int n = 0; bool any = false;
    int from = 0;
    for (int e; (e = int(m_part.indexOf('\n', from))) >= 0; from = e + 1) {
        const QByteArray l = m_part.mid(from, e - from);
        any = true;
        if (!m_isMango) { m_peng.line(l); continue; }
        const double ms = m_mango.frametime(l);
        if (ok(ms)) { sum += ms; worst = std::max(worst, ms); n++; }
    }
    m_part.remove(0, from);
    if (any || !m_seen) m_seen = now;
    if (now - m_seen > 30000) { close(); return {}; }      // the game is gone
    if (m_isMango) { m_out.fps = n ? 1000.0 * n / sum : NaN; m_out.worst = n ? worst : NaN; }
    else m_out.fps = now - m_peng.at < 8000 ? m_peng.fps : NaN;
    return m_out;
}
