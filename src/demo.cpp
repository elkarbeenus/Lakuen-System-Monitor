#include "history.h"
#include <algorithm>
#include <cmath>
// Invented numbers. Used by --demo and for the pictures in the README, never mixed with real data.
Snapshot demoSnapshot(qint64 ms)
{
    const double t = ms / 1000.0;
    auto w = [&](double mid, double amp, double period, double ph = 0) {
        return mid + amp * (0.6 * std::sin(t * 6.283 / period + ph) + 0.4 * std::sin(t * 6.283 / (period * 0.37) + ph * 2.1));
    };
    const double G = 1073741824.0;
    Snapshot s;
    s.ms = ms; s.uptime = 93784; s.hasProcs = true;
    Cpu &c = s.cpu;
    c.model = "AMD Ryzen 7 (Demo)"; c.cores = 8; c.threads = 16; c.driver = "amd-pstate-epp"; c.governor = "powersave"; c.epp = "balance_performance"; c.boost = "1";
    c.governors = QStringList{"performance", "powersave"}; c.epps = QStringList{"performance", "balance_performance", "balance_power", "power"};
    c.cacheL2 = "512K"; c.cacheL3 = "98304K"; c.mhzLimit = 4550;
    double sum = 0;
    for (int i = 0; i < 16; i++) {
        Core k; k.coreId = i % 8;
        k.usage = std::clamp(w(i == 2 ? 88 : 52 - i, 16, 23 + i, i), 1.0, 100.0);
        k.mhz = w(4350, 90, 31, i); sum += k.usage; c.core.append(k);
    }
    c.usage = sum / 16; c.system = 7; c.user = c.usage - 7; c.iowait = 0.6;
    c.mhzAvg = w(4350, 60, 40); c.mhzMax = 4540; c.temp = w(71, 4, 50);
    c.load1 = 8.4; c.load5 = 7.9; c.load15 = 6.8; c.ctxPerSec = 61000; c.irqPerSec = 38000; c.psiCpu = 3.1; c.psiMem = 0; c.psiIo = 0.2;
    c.procs = 487; c.tasks = 2210; c.running = 9;
    Gpu g;
    g.card = "card0"; g.name = "AMD Radeon RX (Demo)"; g.driver = "amdgpu"; g.pci = "0000:09:00.0"; g.pcie = "PCIe 4.0 x16"; g.perfLevel = "auto"; g.vramVendor = "hynix";
    g.busy = std::clamp(w(93, 7, 27), 0.0, 100.0); g.memBusy = w(41, 9, 21); g.videoBusy = 0;
    g.sclk = w(2480, 140, 19); g.sclkMax = 2700; g.mclk = 1258; g.mclkMax = 1258; g.fclk = 2016; g.socclk = 1280;
    g.vramTotal = 16 * G; g.vramUsed = w(10.8, 0.4, 90) * G; g.gttTotal = 16 * G; g.gttUsed = 1.2 * G;
    g.tEdge = w(56, 2, 60); g.tJunction = w(70, 4, 40); g.tMem = w(78, 2, 80);
    g.watts = w(204, 16, 25); g.cap = 245; g.capMin = 171; g.capMax = g.capDefault = 245; g.fanRpm = w(1240, 60, 70); g.fanPct = 34; g.millivolt = w(905, 30, 22);
    s.gpus.append(g);
    Memory &m = s.mem;
    m.total = 31.2 * G; m.apps = w(16.4, 0.5, 80) * G; m.cache = 9.1 * G; m.free = m.total - m.apps - m.cache; m.available = m.free + 8.4 * G; m.shared = 0.3 * G; m.dirty = 0.01 * G;
    m.swapTotal = 15.6 * G; m.swapUsed = 0.9 * G; m.zramData = 0.9 * G; m.zramReal = 0.3 * G; m.swapInRate = m.swapOutRate = 0; m.channels = 2;
    m.modules = {{"DIMM_A2", "DDR4", "Demo", "DEMO-3600C16", 16 * G, 3600, 3600, 3600}, {"DIMM_B2", "DDR4", "Demo", "DEMO-3600C16", 16 * G, 3600, 3600, 3600}};
    Disk d; d.dev = "nvme0n1"; d.model = "Demo NVMe 1TB"; d.kind = "NVMe"; d.size = 1e12; d.read = std::max(0.0, w(120e6, 140e6, 17)); d.write = std::max(0.0, w(9e6, 9e6, 29)); d.util = 14; d.temp = 44;
    d.volumes = {{"/home", "ext4", "/dev/nvme0n1p8", 943 * G, 688 * G}, {"/", "btrfs", "/dev/nvme0n1p5", 5 * G, 3.7 * G}};
    s.disks.append(d);
    d = {}; d.dev = "mmcblk0"; d.model = "SD Demo 512GB"; d.kind = "SSD"; d.size = 512e9; d.volumes = {{"/run/media/games", "ext4", "/dev/mmcblk0p1", 476 * G, 301 * G}};
    s.disks.append(d);
    Net n; n.dev = "enp6s0"; n.kind = L("Cable", "Kabel"); n.state = "up"; n.ip = "192.0.2.10"; n.physical = true; n.linkMbit = 1000; n.rx = std::max(0.0, w(6e6, 5e6, 33)); n.tx = std::max(0.0, w(6e5, 4e5, 21)); n.rxTotal = 74e9; n.txTotal = 6e9;
    s.nets.append(n);
    s.sensors = {{"a/1", "k10temp", "Tctl", Kind::Temp, c.temp}, {"b/1", "amdgpu", "edge", Kind::Temp, g.tEdge}, {"b/2", "amdgpu", "junction", Kind::Temp, g.tJunction},
                 {"b/3", "amdgpu", "mem", Kind::Temp, g.tMem}, {"b/4", "amdgpu", "PPT", Kind::Power, g.watts}, {"b/5", "amdgpu", "fan1", Kind::Fan, g.fanRpm},
                 {"b/6", "amdgpu", "vddgfx", Kind::Volt, g.millivolt / 1000}, {"b/7", "amdgpu", "sclk", Kind::Freq, g.sclk}, {"c/1", "Demo NVMe 1TB", "Composite", Kind::Temp, 44}};
    s.frames = {"MangoHud", "DemoGame", w(74, 5, 33), w(19, 3, 7)};
    if (std::fmod(t, 97) < 2) { s.frames.fps = 33; s.frames.worst = 124; s.disks[0].read = 1.9e9; }
    if (std::fmod(t, 71) < 1) { s.frames.fps = 44; s.frames.worst = 71; s.gpus[0].busy = 61; s.cpu.core[2].usage = 100; }
    struct X { const char *n; double cpu, gpu, ram, vram, rd; int th; };
    int pid = 4000;
    for (const X &x : {X{"DemoGame.exe", c.usage * 0.8, g.busy * 0.94, 9.4, 9.6, d.read, 148}, X{"brave", 2.1, 1.6, 2.2, 0.5, 0, 61}, X{"steamwebhelper", 1.4, 0.8, 0.9, 0.2, 0, 44},
                       X{"steam", 0.7, NaN, 0.4, NaN, 2e4, 38}, X{"kwin_wayland", 0.9, 2.2, 0.2, 0.3, 0, 14}, X{"plasmashell", 0.4, 0.2, 0.5, 0.1, 0, 33},
                       X{"pipewire", 0.3, NaN, 0.03, NaN, 0, 3}, X{"wineserver", 1.1, NaN, 0.02, NaN, 0, 1}, X{"lakuen-system-monitor", 0.1, NaN, 0.09, NaN, 0, 5}}) {
        Proc p; p.key = p.pid = pid += 37; p.name = x.n; p.cmd = x.n; p.user = "deck"; p.state = 'S'; p.mine = true; p.threads = x.th;
        p.cpu = x.cpu; p.gpu = x.gpu; p.ram = x.ram * G; p.vram = x.vram * G; p.read = x.rd;
        s.procs.append(p);
    }
    return s;
}

void demoRun(int which, History &out)
{
    const qint64 from = 1766750400000LL + which * 86400000LL;
    for (int i = 0; i < 1500 + which * 300; i++) {
        Snapshot s = demoSnapshot(from + i * 1000);
        if (which) { s.frames.fps *= 1.14; s.frames.worst *= 0.85; s.gpus[0].tJunction -= 5; s.gpus[0].watts -= 12; s.cpu.temp -= 3; }
        out.push(s);
    }
}
