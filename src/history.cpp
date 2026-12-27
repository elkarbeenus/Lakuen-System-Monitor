#include "history.h"
#include <algorithm>

QMap<QString, double> History::flatten(const Snapshot &s)
{
    QMap<QString, double> m;
    m["cpu.usage"] = s.cpu.usage; m["cpu.temp"] = s.cpu.temp; m["cpu.mhz"] = s.cpu.mhzAvg; m["cpu.mhz.max"] = s.cpu.mhzMax;
    m["cpu.user"] = s.cpu.user; m["cpu.system"] = s.cpu.system; m["cpu.iowait"] = s.cpu.iowait;
    double top = NaN;
    for (int i = 0; i < s.cpu.core.size(); i++) {
        const double u = s.cpu.core[i].usage;
        m[QString("cpu.core%1").arg(i)] = u;
        if (ok(u)) top = ok(top) ? std::max(top, u) : u;
    }
    m["cpu.topcore"] = top;
    for (const Gpu &g : s.gpus) {
        const QString p = g.card + ".";
        m[p + "usage"] = g.busy; m[p + "vram"] = g.vramUsed; m[p + "vram.pct"] = ok(g.vramTotal) && g.vramTotal > 0 ? g.vramUsed / g.vramTotal * 100 : NaN; m[p + "sclk"] = g.sclk; m[p + "mclk"] = g.mclk; m[p + "watts"] = g.watts;
        m[p + "temp"] = g.tEdge; m[p + "junction"] = g.tJunction; m[p + "memtemp"] = g.tMem; m[p + "fan"] = g.fanRpm; m[p + "membusy"] = g.memBusy;
    }
    m["ram.used"] = s.mem.total - s.mem.available; m["ram.pct"] = s.mem.usedPct(); m["swap.used"] = s.mem.swapUsed;
    m["swap.rate"] = s.mem.swapInRate + s.mem.swapOutRate;
    m["disk.read"] = s.diskRead(); m["disk.write"] = s.diskWrite(); m["net.rx"] = s.netRx(); m["net.tx"] = s.netTx();
    for (const Disk &d : s.disks) { m["disk." + d.dev + ".read"] = d.read; m["disk." + d.dev + ".write"] = d.write; }
    for (const Net &n : s.nets) { m["net." + n.dev + ".rx"] = n.rx; m["net." + n.dev + ".tx"] = n.tx; }
    m["frames.fps"] = s.frames.fps; m["frames.worst"] = s.frames.worst;
    if (s.battery.present) { m["battery.pct"] = s.battery.percent; m["battery.watts"] = s.battery.watts; }
    return m;
}

void History::push(const Snapshot &s)
{
    const auto f = flatten(s);
    const int n = m_t.size();
    m_t.append(s.ms);
    for (auto it = f.begin(); it != f.end(); ++it) {
        auto &v = m_v[it.key()];
        while (v.size() < n) v.append(float(NaN));
        v.append(float(it.value()));
    }
    for (auto &v : m_v) while (v.size() < m_t.size()) v.append(float(NaN));
    if (m_t.size() > Keep + 600) {
        m_t.remove(0, 600);
        for (auto &v : m_v) v.remove(0, 600);
    }
}

double History::avg(const QString &key, int seconds) const
{
    const auto *v = series(key);
    if (!v || m_t.isEmpty()) return NaN;
    double sum = 0; int n = 0;
    for (int i = m_t.size() - 1; i >= 0 && m_t[i] >= m_t.last() - seconds * 1000LL; i--)
        if (ok((*v)[i])) { sum += (*v)[i]; n++; }
    return n ? sum / n : NaN;
}
double History::last(const QString &key) const { const auto *v = series(key); return v && !v->isEmpty() ? double(v->last()) : NaN; }

QVector<Insight> analyse(const Snapshot &s, const History &h, const QVector<Proc> &procs)
{
    QVector<Insight> out;
    const Gpu *g = s.gpu();
    const double cpu = h.avg("cpu.usage", 10), top = h.avg("cpu.topcore", 10), gpu = g ? h.avg(g->card + ".usage", 10) : NaN;
    const double watts = g ? h.avg(g->card + ".watts", 10) : NaN;
    const Proc *game = nullptr;                          // the program using the GPU most
    for (const Proc &p : procs) if (ok(p.gpu) && (!game || p.gpu > game->gpu)) game = &p;
    if (game && game->gpu < 20) game = nullptr;
    const QString who = game ? game->name : QString();

    // What is the limit right now?
    if (ok(gpu) && gpu >= 94) {
        const bool pl = ok(watts) && ok(g->cap) && g->cap > 0 && watts >= g->cap * 0.97;
        out.append({Insight::Info, L("The graphics card is the limit", "Die Grafikkarte ist am Limit"),
                    (who.isEmpty() ? L("The GPU is fully used.", "Die GPU ist voll ausgelastet.") : L("%1 uses the GPU fully.", "%1 lastet die GPU voll aus.").arg(who)) + " " +
                    (pl ? L("It also runs at its power limit of %1.", "Sie läuft dabei an ihrem Powerlimit von %1.").arg(watt(g->cap))
                        : L("Lower resolution or graphics settings give more fps.", "Weniger Auflösung oder Grafikdetails bringen mehr fps."))});
    } else if (game && ok(gpu) && gpu < 88 && (cpu >= 80 || top >= 92)) {
        out.append({Insight::Info, L("The processor is probably the limit", "Vermutlich bremst der Prozessor"),
                    (cpu >= 80 ? L("All cores together are at %1, the GPU only at %2.", "Alle Kerne zusammen liegen bei %1, die GPU nur bei %2.").arg(pct(cpu), pct(gpu))
                               : L("One core is at %1 while the GPU is only at %2.", "Ein Kern liegt bei %1, die GPU nur bei %2.").arg(pct(top), pct(gpu))) + " " +
                    L("Lower graphics settings will hardly help %1.", "Weniger Grafikdetails helfen %1 dann kaum.").arg(who)});
    } else if (cpu >= 90) {
        out.append({Insight::Info, L("The processor is fully used", "Der Prozessor ist voll ausgelastet"), L("See below which program is responsible.", "Unten siehst du, welches Programm das ist.")});
    }

    if (g && ok(g->vramTotal) && g->vramTotal > 2e9 && g->vramUsed / g->vramTotal > 0.93)
        out.append({Insight::Warn, L("Video memory is almost full", "Der Grafikspeicher ist fast voll"),
                    L("%1 of %2 used. Stutter is likely; lower the texture quality.", "%1 von %2 belegt. Ruckler sind wahrscheinlich, stell die Texturen niedriger.").arg(bytes(g->vramUsed), bytes(g->vramTotal))});
    if (s.mem.total > 0 && s.mem.available / s.mem.total < 0.08)
        out.append({Insight::Warn, L("Memory is almost full", "Der Arbeitsspeicher ist fast voll"), L("Only %1 left. Close programs you do not need.", "Nur noch %1 frei. Schließ Programme, die du nicht brauchst.").arg(bytes(s.mem.available))});
    if (h.avg("swap.rate", 10) > 30e6 && s.cpu.psiMem > 2)
        out.append({Insight::Warn, L("The system is swapping", "Das System lagert Speicher aus"), L("Programs are waiting for memory. This causes stutter.", "Programme warten auf Speicher. Das verursacht Ruckler.")});

    auto hot = [&](const QString &what, double t, double warn, double crit) {
        if (!ok(t) || t < warn) return;
        out.append({t >= crit ? Insight::Critical : Insight::Warn, L("%1 is hot: %2", "%1 ist heiß: %2").arg(what, degC(t)),
                    L("Check fans, dust and airflow.", "Prüf Lüfter, Staub und Luftstrom.")});
    };
    hot(L("The processor", "Der Prozessor"), h.avg("cpu.temp", 10), 88, 95);
    if (g) {
        hot(L("The GPU hotspot", "Der GPU-Hotspot"), h.avg(g->card + ".junction", 10), 100, 108);
        hot(L("The video memory", "Der Grafikspeicher"), h.avg(g->card + ".memtemp", 10), 98, 106);
    }
    for (const Disk &d : s.disks) hot(d.model, d.temp, 72, 82);

    for (const Disk &d : s.disks)
        for (const Volume &v : d.volumes) {
            if (v.total < 2e10 || v.used / v.total < 0.95) continue;       // small system partitions are full on purpose
            out.append({Insight::Warn, L("%1 is almost full", "%1 ist fast voll").arg(v.mount), L("Only %1 of %2 free.", "Nur noch %1 von %2 frei.").arg(bytes(v.total - v.used), bytes(v.total))});
        }

    int conf = 0, rated = 0;
    for (const Module &m : s.mem.modules) {
        conf = conf ? std::min(conf, m.configured) : m.configured;
        rated = rated ? std::min(rated, m.rated) : m.rated;
    }
    if (conf && rated > conf * 1.05)
        out.append({Insight::Warn, L("Your memory runs below its rating", "Dein RAM läuft langsamer, als er kann"),
                    L("It runs at %1 MT/s, the modules are sold as %2 MT/s. Turn on XMP / DOCP / EXPO in the BIOS.",
                      "Er läuft mit %1 MT/s, die Riegel sind laut Teilenummer für %2 MT/s gemacht. Im BIOS XMP / DOCP / EXPO einschalten.").arg(conf).arg(rated)});
    if (out.isEmpty())
        out.append({Insight::Good, L("Everything looks fine", "Alles im grünen Bereich"), L("Nothing is limiting your system right now.", "Im Moment bremst nichts dein System.")});
    std::stable_sort(out.begin(), out.end(), [](const Insight &a, const Insight &b) { return a.level > b.level; });
    return out;
}
