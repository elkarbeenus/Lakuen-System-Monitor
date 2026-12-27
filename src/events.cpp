#include "events.h"
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <unistd.h>

QString Event::title() const
{
    switch (kind) {
    case Gpu: return L("The graphics card hung or was reset", "Grafikkarte hing oder wurde zurückgesetzt");
    case Hardware: return L("Hardware error reported", "Hardware-Fehler gemeldet");
    case Drive: return L("Error on a drive", "Fehler auf einem Laufwerk");
    case Kernel: return L("Error in the system core", "Fehler im Systemkern");
    case OutOfMemory: return L("%1 was ended: memory full", "%1 wurde beendet: Speicher voll").arg(program);
    case PowerLoss: return L("The PC went off without shutting down", "Der PC ging ohne Herunterfahren aus");
    case Program: break;
    }
    return L("%1 crashed", "%1 ist abgestürzt").arg(program);
}
QString Event::advice() const
{
    switch (kind) {
    case Gpu: return L("Often a driver or game bug, sometimes overclocking, undervolting or power supply.", "Oft ein Fehler im Treiber oder Spiel, manchmal Übertakten, Undervolting oder das Netzteil.");
    case Hardware: return L("The processor or memory reported a fault itself. Try the RAM one step slower and check overclocking.", "Prozessor oder Speicher haben selbst einen Fehler gemeldet. Stell den RAM testweise eine Stufe langsamer und prüf Übertaktungen.");
    case Drive: return L("Back up important data and check cable and drive.", "Sichere wichtige Daten und prüf Kabel und Laufwerk.");
    case Kernel: return L("If it happens again, look at drivers and memory.", "Wenn es wieder passiert, schau dir Treiber und Arbeitsspeicher an.");
    case OutOfMemory: return L("Close other programs or lower the texture quality.", "Schließ andere Programme oder stell die Texturen niedriger.");
    case PowerLoss: return L("Freeze, power cut or the power button held down. The journal cannot tell these apart.", "Einfrieren, Stromausfall oder lange gedrückter Einschaltknopf. Das Protokoll kann das nicht unterscheiden.");
    case Program: break;
    }
    return signal == "SIGABRT" ? L("The program stopped itself after an error.", "Das Programm hat sich nach einem Fehler selbst beendet.")
         : signal == "SIGSEGV" || signal == "SIGBUS" ? L("The program accessed memory it must not use. Usually a bug in the program.", "Das Programm griff auf Speicher zu, den es nicht nutzen darf. Meist ein Fehler im Programm.") : QString();
}
QJsonObject Event::json() const { return {{"ms", ms}, {"kind", int(kind)}, {"program", program}, {"signal", signal}, {"text", QJsonArray::fromStringList(text)}, {"count", count}, {"before", before}}; }
Event Event::from(const QJsonObject &o)
{
    Event e; e.ms = qint64(o["ms"].toDouble()); e.kind = Kind(std::clamp(o["kind"].toInt(), 0, int(Program))); e.program = o["program"].toString(); e.signal = o["signal"].toString();
    for (const auto &x : o["text"].toArray()) e.text << x.toString();
    e.count = std::max(1, o["count"].toInt(1)); e.before = o["before"].toObject();
    return e;
}

// ------------------------------------------------------------------ last readings
void BlackBox::add(const Snapshot &s, const QString &program)
{
    if (s.ms - m_last < 5000 && s.ms >= m_last) return;
    m_last = s.ms;
    const QString path = m_dir + "/blackbox.jsonl";
    if (!m_f.isOpen()) { QDir().mkpath(m_dir); m_f.setFileName(path); if (!m_f.open(QIODevice::WriteOnly | QIODevice::Append)) return; }
    if (m_f.size() > Limit) { m_f.close(); QFile::remove(path + ".1"); QFile::rename(path, path + ".1"); if (!m_f.open(QIODevice::WriteOnly | QIODevice::Append)) return; }
    QJsonObject o{{"ms", s.ms}};
    auto put = [&](const char *k, double v) { if (ok(v)) o[k] = std::round(v * 10) / 10; };
    put("cpu", s.cpu.usage); put("cpu_temp", s.cpu.temp); put("ram", s.mem.usedPct()); put("fps", s.frames.fps);
    if (const Gpu *g = s.gpu()) { put("gpu", g->busy); put("hotspot", g->tJunction); put("vram_temp", g->tMem); put("watts", g->watts); if (g->vramTotal > 0) put("vram", g->vramUsed / g->vramTotal * 100); }
    if (!program.isEmpty()) o["program"] = program;
    m_f.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n"); m_f.flush();
    if (++m_n % 2 == 0) fdatasync(m_f.handle());
}
QJsonObject BlackBox::before(qint64 ms) const
{
    QJsonObject best; qint64 t = 0;
    for (const char *n : {"/blackbox.jsonl.1", "/blackbox.jsonl"}) {
        QFile f(m_dir + n);
        if (!f.open(QIODevice::ReadOnly)) continue;
        while (!f.atEnd()) {
            const QJsonObject o = QJsonDocument::fromJson(f.readLine()).object();
            const qint64 x = qint64(o["ms"].toDouble());
            if (x && x <= ms && x >= ms - 60000 && x > t) { t = x; best = o; }
        }
    }
    return best;
}

// ------------------------------------------------------------------ journal
CrashWatch::CrashWatch(const QString &dir, QObject *parent) : QObject(parent), box(dir), m_dir(dir) {}
QString CrashWatch::folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/lakuen-system-monitor/crashes"; }

static QString messageOf(const QJsonObject &o)
{
    if (!o["MESSAGE"].isArray()) return o["MESSAGE"].toString();
    QByteArray b; for (const auto &x : o["MESSAGE"].toArray()) b += char(x.toInt());   // journald sends odd bytes as numbers
    return QString::fromUtf8(b);
}

std::optional<Event> CrashWatch::parse(const QJsonObject &o)
{
    Event e; e.ms = o["__REALTIME_TIMESTAMP"].toString().toLongLong() / 1000;
    if (!e.ms) return {};
    const QString m = messageOf(o);
    if (o.contains("COREDUMP_COMM") || o.contains("COREDUMP_EXE")) {
        e.kind = Event::Program;
        e.program = o["COREDUMP_EXE"].toString().section('/', -1);
        if (e.program.isEmpty() || e.program.startsWith("python") || e.program.startsWith("wine")) e.program = o["COREDUMP_COMM"].toString();
        e.signal = o["COREDUMP_SIGNAL_NAME"].toString();
        if (e.program.isEmpty()) return {};
        e.text << m.section('\n', 0, 0);
        return e;
    }
    if (o["_TRANSPORT"].toString() != "kernel") return {};
    static const auto ci = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression gpu("(amdgpu|\\[drm).*(ring \\S+ timeout|gpu reset|wedged|page fault|vram is lost|gpu recovery)|i915.*gpu hang|nvrm: xid", ci),
        hw("\\[Hardware Error\\]|machine check exception", ci), oom("Out of memory: Killed process \\d+ \\((.*?)\\)"),
        drive("I/O error, dev (?!loop|sr|fd)|critical (medium|target) error|EXT4-fs error|BTRFS (error|critical)|nvme.*(controller is down|timeout, (aborting|reset))", ci),
        kern("kernel BUG at|^Oops|BUG: (unable to handle|kernel NULL|soft lockup)|soft lockup - CPU|general protection fault, probably|Kernel panic");
    if (const auto x = oom.match(m); x.hasMatch()) { e.kind = Event::OutOfMemory; e.program = x.captured(1); }
    else if (gpu.match(m).hasMatch()) e.kind = Event::Gpu;
    else if (hw.match(m).hasMatch()) e.kind = Event::Hardware;
    else if (drive.match(m).hasMatch()) e.kind = Event::Drive;
    else if (kern.match(m).hasMatch()) e.kind = Event::Kernel;
    else return {};
    e.text << m;
    return e;
}

bool CrashWatch::cleanEnd(const QByteArray &l)
{
    for (const char *x : {"Journal stopped", "Shutting down.", "System is rebooting", "System is powering down", "The system will reboot now", "The system will power off now", "Reached target System Power Off", "Reached target System Reboot", "Reached target System Shutdown"})
        if (l.contains(x)) return true;
    return false;
}

void CrashWatch::add(const Event &n)
{
    for (int i = m_events.size() - 1; i >= 0 && n.ms - m_events[i].ms < 120000; i--) {
        Event &e = m_events[i];
        if (e.kind != n.kind || e.program != n.program) continue;    // one hang writes many lines
        e.count++; for (const QString &t : n.text) if (e.text.size() < 8 && !e.text.contains(t)) e.text << t;
        return;
    }
    Event e = n; e.before = box.before(e.ms);
    auto at = std::upper_bound(m_events.begin(), m_events.end(), e, [](const Event &a, const Event &b) { return a.ms < b.ms; });
    m_events.insert(at, e);
    while (m_events.size() > 500) m_events.removeFirst();
    if (m_live && e.severe()) emit severe(e);
}

void CrashWatch::take(const QByteArray &out)
{
    bool any = false;
    for (const QByteArray &l : out.split('\n')) {
        const QJsonObject o = QJsonDocument::fromJson(l).object();
        const qint64 us = o["__REALTIME_TIMESTAMP"].toString().toLongLong();
        if (us <= m_us) continue;                         // seen before
        m_us = us; any = true;
        if (const auto e = parse(o)) add(*e);
    }
    if (any) { save(); emit changed(); }
}

void CrashWatch::takeLastBoot(const QByteArray &out)
{
    qint64 last = 0; QByteArray text;
    for (const QByteArray &l : out.split('\n')) {
        const QJsonObject o = QJsonDocument::fromJson(l).object();
        if (o.isEmpty()) continue;
        last = std::max(last, o["__REALTIME_TIMESTAMP"].toString().toLongLong() / 1000);
        text += messageOf(o).toUtf8() + "\n";
    }
    if (!last || cleanEnd(text)) return;
    Event e; e.ms = last; e.kind = Event::PowerLoss; e.text = QStringList{L("Last entry in the journal:", "Letzter Eintrag im Protokoll:") + " " + QString::fromUtf8(text.trimmed().split('\n').last()).left(300)};
    add(e); save(); emit changed();
}

void CrashWatch::start()
{
    load();
    lastBoot();
    look();
    auto *t = new QTimer(this); connect(t, &QTimer::timeout, this, &CrashWatch::look); t->start(120000);
}

static QStringList base(const QString &fields) { return {"--no-pager", "-q", "-o", "json", "--output-fields=" + fields}; }

void CrashWatch::look()
{
    if (m_busy) return;
    m_busy = true;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        m_busy = false;
        const QByteArray out = p->readAllStandardOutput();
        const QString err = code ? QString::fromUtf8(p->readAllStandardError()).trimmed().section('\n', 0, 0) : QString();
        take(out);
        m_live = true;                                    // from now on finds are news
        if (err != m_error) { m_error = err; emit changed(); }
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) { if (e != QProcess::FailedToStart) return; m_busy = false; m_error = "journalctl"; emit changed(); p->deleteLater(); });
    QStringList a = base("MESSAGE,_TRANSPORT,COREDUMP_COMM,COREDUMP_EXE,COREDUMP_SIGNAL_NAME");
    a << "--since" << (m_us ? QString("@%1").arg(m_us / 1000000) : QString("-14days")) << "_TRANSPORT=kernel";
    for (int i = 0; i <= 4; i++) a << QString("PRIORITY=%1").arg(i);
    a << "+" << "MESSAGE_ID=fc2e22bc6ee647b6b90729ab34a250b1";      // systemd-coredump
    p->start("journalctl", a);
}

void CrashWatch::lastBoot()
{
    QFile f("/proc/sys/kernel/random/boot_id");
    const QString id = f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString();
    if (id.isEmpty() || id == m_boot) return;             // looked at once per start of the PC
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, id](int code) {
        m_boot = id;
        if (code == 0) takeLastBoot(p->readAllStandardOutput());
        save(); emit changed(); p->deleteLater();
    });
    p->start("journalctl", base("MESSAGE") << "-b" << "-1" << "-n" << "500");
}

void CrashWatch::load()
{
    QFile f(m_dir + "/events.json");
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_us = o["until_us"].toString().toLongLong(); m_boot = o["boot"].toString();
    m_events.clear();
    for (const auto &x : o["events"].toArray()) m_events.append(Event::from(x.toObject()));
    emit changed();
}
void CrashWatch::save() const
{
    QDir().mkpath(m_dir);
    QJsonArray a; for (const Event &e : m_events) a.append(e.json());
    QSaveFile f(m_dir + "/events.json");
    if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(QJsonObject{{"until_us", QString::number(m_us)}, {"boot", m_boot}, {"events", a}}).toJson()); f.commit(); }
}
void CrashWatch::forget() { m_events.clear(); save(); emit changed(); }

QVector<Insight> CrashWatch::verdict(int days) const
{
    const qint64 from = QDateTime::currentMSecsSinceEpoch() - days * 86400000LL;
    int n[int(Event::Program) + 1] = {}; QSet<QString> broken;
    for (const Event &e : m_events) {
        if (e.ms < from) continue;
        n[e.kind]++;
        if (e.kind == Event::Program && (e.signal == "SIGSEGV" || e.signal == "SIGBUS" || e.signal == "SIGILL")) broken << e.program;
    }
    const QString when = days == 1 ? L("in the last 24 hours", "in den letzten 24 Stunden") : L("in the last %1 days", "in den letzten %1 Tagen").arg(days);
    QVector<Insight> out;
    auto tell = [&](Event::Kind k, Insight::Level l, const QString &t) { Event e; e.kind = k; if (n[k]) out.append({l, t.arg(n[k]).arg(when), e.advice()}); };
    tell(Event::Hardware, Insight::Critical, L("Hardware errors: %1 %2", "Hardware-Fehler: %1 %2"));
    tell(Event::Drive, Insight::Critical, L("Drive errors: %1 %2", "Laufwerksfehler: %1 %2"));
    tell(Event::Gpu, Insight::Warn, L("Graphics card hangs: %1 %2", "Hänger der Grafikkarte: %1 %2"));
    tell(Event::Kernel, Insight::Warn, L("Errors in the system core: %1 %2", "Fehler im Systemkern: %1 %2"));
    tell(Event::PowerLoss, Insight::Warn, L("PC went off without shutting down: %1 %2", "PC ohne Herunterfahren aus: %1 %2"));
    if (broken.size() >= 3)
        out.append({Insight::Warn, L("%1 different programs crashed with memory errors %2", "%1 verschiedene Programme stürzten %2 mit Speicherfehlern ab").arg(broken.size()).arg(when),
                    L("That can be unstable RAM, but does not have to be. Try XMP / DOCP / EXPO one step slower and see if it stops.", "Das kann an instabilem RAM liegen, muss aber nicht. Stell XMP / DOCP / EXPO testweise eine Stufe langsamer und schau, ob es aufhört.")});
    return out;
}

void CrashWatch::demo()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), h = 3600000;
    const QJsonObject b{{"ms", now - 2 * h - 4000}, {"cpu", 71}, {"cpu_temp", 74}, {"gpu", 99}, {"hotspot", 83}, {"vram_temp", 86}, {"watts", 231}, {"vram", 97}, {"ram", 64}, {"fps", 58}, {"program", "DemoGame.exe"}};
    m_events = QVector<Event>{{now - 30 * h, Event::PowerLoss, {}, {}, QStringList{"demo"}, 1, {}}, {now - 9 * h, Event::Program, "demo-launcher", "SIGSEGV", QStringList{"Process 4711 (demo-launcher) of user 1000 dumped core."}, 1, {}},
                {now - 2 * h, Event::Gpu, {}, {}, QStringList{"amdgpu 0000:09:00.0: ring gfx_0.0.0 timeout, signaled seq=1234, emitted seq=1236", "amdgpu 0000:09:00.0: GPU reset begin!"}, 5, b}};
}
