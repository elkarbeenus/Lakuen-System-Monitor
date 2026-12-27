#pragma once
#include "i18n.h"
#include <QMetaType>
#include <QStringList>
#include <QVector>
#include <memory>

struct Core { double usage = NaN, mhz = NaN; int coreId = 0; };

struct Cpu {
    QString model, governor, epp, driver, boost;
    QStringList governors, epps;
    int cores = 0, threads = 0;
    double usage = NaN, user = NaN, system = NaN, iowait = NaN;
    double mhzAvg = NaN, mhzMax = NaN, mhzLimit = NaN, temp = NaN, watts = NaN;
    double load1 = NaN, load5 = NaN, load15 = NaN, ctxPerSec = NaN, irqPerSec = NaN;
    double psiCpu = NaN, psiMem = NaN, psiIo = NaN;
    int procs = 0, tasks = 0, running = 0;
    QString cacheL2, cacheL3;
    QVector<Core> core;
};

struct Gpu {
    QString card, name, driver, pci, vbios, vramVendor, pcie, perfLevel, sysPath, hwmonPath;
    double busy = NaN, memBusy = NaN, videoBusy = NaN;
    double sclk = NaN, sclkMax = NaN, mclk = NaN, mclkMax = NaN, fclk = NaN, socclk = NaN;
    double vramTotal = NaN, vramUsed = NaN, gttTotal = NaN, gttUsed = NaN;
    double tEdge = NaN, tJunction = NaN, tMem = NaN;
    double watts = NaN, cap = NaN, capMin = NaN, capMax = NaN, capDefault = NaN;
    double fanRpm = NaN, fanPct = NaN, millivolt = NaN;
};

struct Module { QString slot, type, vendor, part; double size = 0; int speed = 0, configured = 0, rated = 0; };

struct Memory {
    double total = 0, available = 0, free = 0, apps = 0, cache = 0, shared = 0, dirty = 0;
    double swapTotal = 0, swapUsed = 0, zramData = NaN, zramReal = NaN;
    double swapInRate = NaN, swapOutRate = NaN;
    QVector<Module> modules;
    int channels = 0;
    double usedPct() const { return total > 0 ? (total - available) / total * 100 : NaN; }
};

struct Volume { QString mount, fs, device; double total = 0, used = 0; };
struct Disk {
    QString dev, model, kind;
    double size = 0, read = 0, write = 0, util = 0, temp = NaN;
    QVector<Volume> volumes;
};
struct Net {
    QString dev, state, ip, kind;
    bool physical = false;
    double rx = 0, tx = 0, rxTotal = 0, txTotal = 0, linkMbit = NaN, signalDbm = NaN;
};
enum class Kind { Temp, Fan, Volt, Power, Freq, Current, Duty };
struct Sensor { QString id, chip, label; Kind kind = Kind::Temp; double value = NaN; };

struct Proc {
    qint64 key = 0;            // pid, or a stable id for a group
    int pid = 0, count = 1, threads = 0, nice = 0;
    quint64 start = 0;
    QString name, cmd, user;
    char state = '?';
    bool kernel = false, mine = false;
    double cpu = 0, gpu = NaN, ram = 0, vram = NaN, read = 0, write = 0;   // cpu: percent of the whole CPU
};

struct Battery { bool present = false; QString status; double percent = NaN, watts = NaN, health = NaN; int cycles = 0; };

// Frame rate of the running game; worst = longest single frame in ms, unknown for PengVIn
struct Frames { QString source, game; double fps = NaN, worst = NaN; };

struct Snapshot {
    qint64 ms = 0;             // wall clock
    Cpu cpu;
    QVector<Gpu> gpus;
    Memory mem;
    QVector<Disk> disks;
    QVector<Net> nets;
    QVector<Sensor> sensors;
    Battery battery;
    Frames frames;
    bool hasProcs = false;     // procs were scanned for this snapshot
    QVector<Proc> procs;
    qint64 uptime = 0;

    double diskRead() const { double s = 0; for (auto &d : disks) s += d.read; return s; }
    double diskWrite() const { double s = 0; for (auto &d : disks) s += d.write; return s; }
    double netRx() const { double s = 0; for (auto &n : nets) if (n.physical) s += n.rx; return s; }
    double netTx() const { double s = 0; for (auto &n : nets) if (n.physical) s += n.tx; return s; }
    const Gpu *gpu() const;    // the busiest-class GPU: the one with the most VRAM
};
using Snap = std::shared_ptr<const Snapshot>;
Q_DECLARE_METATYPE(Snap)

class History;
Snapshot demoSnapshot(qint64 ms);      // invented data for screenshots
void demoRun(int which, History &out);
QVector<Proc> groupByName(const QVector<Proc> &in);
