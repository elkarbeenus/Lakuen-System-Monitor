// Small checks for the parts that would do harm silently if wrong.
#include "history.h"
#include "recorder.h"
#include "sampler.h"
#include "updater.h"
#include <QCoreApplication>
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

    Reader r; r.sample(true); QThread::msleep(300); const Snapshot x = r.sample(true);   // the machine this runs on
    CHECK(x.cpu.usage >= 0 && x.cpu.usage <= 100);
    CHECK(x.cpu.core.size() > 0 && x.mem.total > 1e8 && x.mem.available <= x.mem.total);
    CHECK(x.hasProcs && x.procs.size() > 3);
    std::printf(bad ? "%d failed\n" : "all good\n", bad);
    return bad != 0;
}
