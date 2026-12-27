// Small checks for the parts that would do harm silently if wrong.
#include "analysis.h"
#include "events.h"
#include "history.h"
#include <QDateTime>
#include <QDir>
#include <QTemporaryDir>
#include "recorder.h"
#include "sampler.h"
#include "updater.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QThread>
#include <cstdio>
static int bad = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); bad++; } } while (0)
int main(int c, char **v)
{
    QCoreApplication app(c, v);
    CHECK(Updater::isNewer("v1.0.1", "1.0.0"));
    CHECK(Updater::isNewer("v1.10.0", "1.9.9"));
    CHECK(!Updater::isNewer("v1.0.0", "1.0.0"));
    CHECK(!Updater::isNewer("v0.9.9", "1.0.0"));
    CHECK(!Updater::isNewer("nonsense", "1.0.0"));
    CHECK(Updater::tagFrom("/a/b/releases/tag/v1.2.3") == "v1.2.3");
    CHECK(Updater::tagFrom("/a/b/releases").isEmpty() && Updater::tagFrom("/a/b/releases/tag/v1/../x").isEmpty());
    const QByteArray sha(64, 'a');
    CHECK(Updater::shaFor(sha + "  x.AppImage\n") == QString::fromLatin1(sha));
    CHECK(Updater::shaFor("<html>").isEmpty());
    CHECK(Updater::shaFor(QByteArray(63, 'a') + "  x").isEmpty());

    CHECK(Reader::ratedSpeed("F4-3200C16-8GIS") == 3200);
    CHECK(Reader::ratedSpeed("DDR4 3200") == 3200);
    CHECK(Reader::ratedSpeed("CMK32GX5M2B6000C36") == 6000);
    CHECK(Reader::ratedSpeed("M471A1K43CB1-CTD") == 0);
    const auto m = Reader::parseDmi("E:MEMORY_DEVICE_0_SIZE=8589934592\nE:MEMORY_DEVICE_0_LOCATOR=DIMM_A1\nE:MEMORY_DEVICE_0_SPEED_MTS=2133\n"
                                    "E:MEMORY_DEVICE_0_CONFIGURED_SPEED_MTS=2133\nE:MEMORY_DEVICE_0_PART_NUMBER=F4-3200C16-8GIS\nE:MEMORY_DEVICE_1_LOCATOR=DIMM_A2\n");
    CHECK(m.size() == 1);                                // the empty slot does not count
    CHECK(m.value(0).configured == 2133 && m.value(0).rated == 3200);

    History h; Snapshot s = demoSnapshot(1000000); s.mem.modules = m; h.push(s);
    bool xmp = false;
    for (const Insight &i : analyse(s, h, {})) xmp |= i.text.contains("XMP");
    CHECK(xmp);

    Proc a; a.name = "x"; a.cpu = 1; a.key = 5; Proc b = a; b.key = 6; b.gpu = 3;
    const auto g = groupByName({a, b});
    CHECK(g.size() == 1 && g[0].count == 2 && g[0].cpu == 2 && g[0].gpu == 3);

    QStandardPaths::setTestModeEnabled(true);
    Recorder rec;
    CHECK(rec.start(s));
    s.ms += 1000; rec.add(s, "a \"quoted\", name"); s.ms += 1000; rec.add(s, "b"); rec.stop();
    CHECK(!rec.active() && rec.seconds() == 2 && rec.stats().value("cpu.usage").n == 2);
    QFile csv(rec.path());
    CHECK(csv.open(QIODevice::ReadOnly));
    const auto lines = csv.readAll().trimmed().split('\n');
    CHECK(lines.size() == 3 && lines[0].startsWith("time,top_gpu_program,") && lines[1].contains("\"a \"\"quoted\"\", name\""));
    CHECK(lines[0].count(',') == lines[2].count(','));
    csv.close(); csv.remove();

    // frame rate: MangoHud and PengVIn
    FrameReader::Mango mh;
    CHECK(!mh.header("os,cpu,gpu"));
    CHECK(mh.header("fps,frametime,cpu_load,elapsed\n"));
    CHECK(mh.frametime("60.0,16.6,40,123\n") == 16.6 && !ok(mh.frametime("60.0,16")) && !ok(mh.frametime("x,y,z,1")));
    FrameReader::Peng pv;
    const QByteArray e1 = "\x1b[2m2026-12-27T18:22:32.961145Z\x1b[0m INFO texture residency: held seconds=250 \x1b[3mframe\x1b[0m\x1b[2m=\x1b[0m1000 held_named=62";
    pv.line(e1); CHECK(!ok(pv.fps));
    pv.line("2026-12-27T18:22:37.961145Z  INFO texture residency: held seconds=255 frame=1300 x=1"); CHECK(std::abs(pv.fps - 60) < 0.01);
    pv.line("2026-12-27T18:22:38.0Z INFO the title's frontend menu changed in_menu=true"); CHECK(pv.menu && !ok(pv.fps));
    pv.line("2026-12-27T18:22:42.961145Z  INFO texture residency: frame=1500 x"); CHECK(!ok(pv.fps));
    QTemporaryDir tmp;
    {
        const QString file = tmp.path() + "/Game.exe_2026-12-27_20-00-00.csv"; QFile f(file); CHECK(f.open(QIODevice::WriteOnly));
        f.write("os,cpu,gpu,ram,kernel,driver,cpuscheduler\na,b,c,d,e,f,g\nfps,frametime,elapsed\n60,16,1\n"); f.flush();
        FrameReader fr(tmp.path()); const qint64 now = QDateTime::currentMSecsSinceEpoch();
        fr.poll(now); f.write("100,10,2\n20,50,3\n100,1"); f.flush();
        const Frames x = fr.poll(now + 1000);
        CHECK(x.source == "MangoHud" && x.game == "Game.exe" && x.worst == 50 && std::abs(x.fps - 2000.0 / 60) < 0.01);
        f.write("0,4\n"); f.flush(); CHECK(fr.poll(now + 2000).fps == 100);
        CHECK(!ok(fr.poll(now + 3000).fps)); CHECK(fr.poll(now + 60000).source.isEmpty());
    }

    // stutter: a steady run with one dip while the drive is loading, written by the recorder and read back
    Snapshot d = demoSnapshot(970010000);                 // a quiet moment of the demo
    Recorder rr; CHECK(rr.start(d));
    for (int i = 0; i < 120; i++) { d.ms += 1000; const bool dip = i == 60 || i == 61; d.frames.fps = dip ? 20 : 60; d.frames.worst = dip ? 140 : 18; d.disks[0].read = dip ? 9e8 : 1e6; rr.add(d, "g,\"x"); }
    rr.stop();
    Run run; CHECK(loadRun(rr.path(), run)); QFile::remove(rr.path());
    const RunReport rep = examine(run.h);
    CHECK(rep.dips.size() == 1 && rep.dips.value(0).seconds == 2 && rep.dips.value(0).usual == 60 && rep.worst == 140 && rep.min == 20 && rep.low == 20);
    CHECK(std::abs(rep.minutes - 119 / 60.0) < 0.01);
    CHECK(rep.dips.value(0).causes.join(' ').contains("drive"));
    CHECK(examine(History()).dips.isEmpty() && !loadRun("/nowhere", run));
    History o; overlay(run.h, History(), "frames.fps", o); CHECK(o.times().size() == 120 && !ok(rangeOf(o, "b").avg) && rangeOf(o, "a").min == 20);
    History d0, d1; demoRun(0, d0); demoRun(1, d1); overlay(d0, d1, "frames.fps", o);
    CHECK(o.series("a") && o.times().size() == 1800 && ok(rangeOf(o, "a").avg) && rangeOf(o, "b").avg > rangeOf(o, "a").avg);

    // crashes
    auto kernel = [](const QString &m) { return QJsonObject{{"__REALTIME_TIMESTAMP", "1766860000000000"}, {"_TRANSPORT", "kernel"}, {"MESSAGE", m}}; };
    auto kind = [&](const QString &m) { const auto e = CrashWatch::parse(kernel(m)); return e ? int(e->kind) : -1; };
    CHECK(kind("amdgpu 0000:09:00.0: amdgpu: ring gfx_0.0.0 timeout, signaled seq=10, emitted seq=12") == Event::Gpu);
    CHECK(kind("amdgpu 0000:09:00.0: amdgpu: [gfxhub] page fault (src_id:0 ring:24 vmid:3 pasid:32780)") == Event::Gpu);
    CHECK(kind("amdgpu 0000:09:00.0: VM memory stats for proc pengvin(1) task x(2) is non-zero when fini") == -1);
    CHECK(kind("mce: [Hardware Error]: CPU 5: Machine Check: 0 Bank 5") == Event::Hardware);
    CHECK(kind("mce: CPU supports 32 MCE banks") == -1 && kind("EDAC MC: Ver: 3.0.0") == -1);
    CHECK(kind("I/O error, dev nvme0n1, sector 12 op 0x0:(READ)") == Event::Drive && kind("I/O error, dev loop3, sector 1") == -1);
    CHECK(kind("BUG: kernel NULL pointer dereference, address: 0") == Event::Kernel);
    const auto oom = CrashWatch::parse(kernel("Out of memory: Killed process 77 (game (x86).exe) total-vm:1kB")); CHECK(oom && oom->kind == Event::OutOfMemory && oom->program.startsWith("game"));
    const auto core = CrashWatch::parse({{"__REALTIME_TIMESTAMP", "1766860000000000"}, {"_TRANSPORT", "journal"}, {"COREDUMP_EXE", "/app/brave/brave"}, {"COREDUMP_COMM", "brave"}, {"COREDUMP_SIGNAL_NAME", "SIGABRT"}, {"MESSAGE", "Process 1 (brave) dumped core.\nmore"}});
    CHECK(core && core->program == "brave" && core->signal == "SIGABRT" && core->text == QStringList{"Process 1 (brave) dumped core."});
    CHECK(CrashWatch::cleanEnd("a\nJournal stopped\n") && !CrashWatch::cleanEnd("audit: something\n"));
    {
        QTemporaryDir cd; CrashWatch w(cd.path()); const qint64 now = QDateTime::currentMSecsSinceEpoch();
        Snapshot q = demoSnapshot(now - 20000); w.box.add(q, "Game"); q.ms += 1000; q.cpu.temp = 1; w.box.add(q, "too soon"); q.ms += 9000; w.box.add(q, "Game2");
        CHECK(w.box.before(now)["program"].toString() == "Game2" && w.box.before(now - 15000)["program"].toString() == "Game" && w.box.before(now + 100000).isEmpty());
        auto entry = [](qint64 ms, const QString &m) { return QJsonDocument(QJsonObject{{"__REALTIME_TIMESTAMP", QString::number(ms * 1000)}, {"_TRANSPORT", "kernel"}, {"MESSAGE", m}}).toJson(QJsonDocument::Compact) + "\n"; };
        const QByteArray hang = entry(now, "amdgpu: ring gfx timeout") + entry(now + 500, "amdgpu: GPU reset begin!");
        w.take(hang); w.take(hang);                       // the same lines twice count once
        CHECK(w.events().size() == 1 && w.events()[0].count == 2 && w.events()[0].before["program"].toString() == "Game2" && w.verdict(1).size() == 1);
        w.takeLastBoot(entry(now - 5000, "nothing special")); CHECK(w.events().size() == 2 && w.events()[0].kind == Event::PowerLoss);
        w.takeLastBoot(entry(now - 500000, "Journal stopped")); w.takeLastBoot(""); CHECK(w.events().size() == 2);
        CrashWatch again(cd.path()); int told = 0; QObject::connect(&again, &CrashWatch::changed, [&] { told++; }); again.load();
        CHECK(told == 1 && again.events().size() == 2 && again.events()[1].text.size() == 2);
        const Event back = Event::from(w.events()[1].json()); CHECK(back.ms == now && back.kind == Event::Gpu && back.text.size() == 2);
    }

    Reader r; r.sample(true); QThread::msleep(300); const Snapshot x = r.sample(true);   // the machine this runs on
    CHECK(x.cpu.usage >= 0 && x.cpu.usage <= 100);
    CHECK(x.cpu.core.size() > 0 && x.mem.total > 1e8 && x.mem.available <= x.mem.total);
    CHECK(x.hasProcs && x.procs.size() > 3);
    std::printf(bad ? "%d failed\n" : "all good\n", bad);
    return bad != 0;
}
