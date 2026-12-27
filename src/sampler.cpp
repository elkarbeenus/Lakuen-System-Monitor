#include "sampler.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

static QByteArray rd(const QByteArray &path)
{
    const int fd = ::open(path.constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return {};
    QByteArray out;
    char buf[16384];
    ssize_t n;
    while ((n = ::read(fd, buf, sizeof buf)) > 0) out.append(buf, n);
    ::close(fd);
    return out;
}
static QByteArray rd(const QString &path) { return rd(QFile::encodeName(path)); }
static QString rs(const QString &path) { return QString::fromUtf8(rd(path)).trimmed(); }
static double rn(const QByteArray &path, double scale = 1)
{
    bool good = false;
    const double v = rd(path).trimmed().toDouble(&good);
    return good ? v * scale : NaN;
}
static double rn(const QString &path, double scale = 1) { return rn(QFile::encodeName(path), scale); }
static QStringList ls(const QString &path, const QStringList &filter = {})
{
    return QDir(path).entryList(filter, QDir::Dirs | QDir::Files | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
}
static quint64 delta(quint64 now, quint64 before) { return now >= before ? now - before : 0; }

const Gpu *Snapshot::gpu() const
{
    const Gpu *best = nullptr;
    for (auto &g : gpus)
        if (!best || (ok(g.vramTotal) ? g.vramTotal : 0) > (ok(best->vramTotal) ? best->vramTotal : 0)) best = &g;
    return best;
}

QVector<Proc> groupByName(const QVector<Proc> &in)
{
    QHash<QString, int> at;
    QVector<Proc> out;
    auto add = [](double &a, double b) { if (ok(b)) a = ok(a) ? a + b : b; };
    for (const Proc &p : in) {
        const auto it = at.constFind(p.name);
        if (it == at.constEnd()) {
            at.insert(p.name, out.size());
            out.append(p);
            out.last().key = -qint64(qHash(p.name) & 0x7fffffffffff) - 1;
            continue;
        }
        Proc &o = out[*it];
        o.count++;
        o.threads += p.threads;
        o.cpu += p.cpu; o.ram += p.ram; o.read += p.read; o.write += p.write;
        add(o.gpu, p.gpu); add(o.vram, p.vram);
        if (o.user != p.user) o.user = QString::fromUtf8("…");
    }
    return out;
}

// ---------------------------------------------------------------- static data

int Reader::ratedSpeed(const QString &part)
{
    static const QRegularExpression re(
        "(?<!\\d)(2400|2666|2800|2933|3000|3200|3466|3600|3733|3800|4000|4133|4266|4400|4600|4800|5200|5600|6000|"
        "6200|6400|6600|6800|7000|7200|7600|7800|8000|8200|8400)(?!\\d)");
    const auto m = re.match(part);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

QVector<Module> Reader::parseDmi(const QByteArray &udev)
{
    QMap<int, QHash<QString, QString>> dev;
    static const QRegularExpression re("^E:MEMORY_DEVICE_(\\d+)_([A-Z_]+)=(.*)$");
    for (const QByteArray &line : udev.split('\n')) {
        const auto m = re.match(QString::fromUtf8(line));
        if (m.hasMatch()) dev[m.captured(1).toInt()][m.captured(2)] = m.captured(3).trimmed();
    }
    QVector<Module> out;
    for (const auto &d : dev) {
        Module m;
        m.size = d.value("SIZE").toDouble();
        if (m.size <= 0) continue;                       // empty slot
        m.slot = d.value("LOCATOR");
        m.type = d.value("TYPE");
        m.vendor = d.value("MANUFACTURER");
        m.part = d.value("PART_NUMBER");
        m.speed = d.value("SPEED_MTS").toInt();
        m.configured = d.value("CONFIGURED_SPEED_MTS").toInt();
        if (!m.configured) m.configured = m.speed;
        m.rated = std::max(m.speed, ratedSpeed(m.part));
        out.append(m);
    }
    return out;
}

Reader::Reader()
{
    readStatic();
    scanHwmon();
    m_clock.start();
    m_procClock.start();
}

void Reader::readStatic()
{
    QSet<QString> phys;
    for (const QByteArray &l : rd(QString("/proc/cpuinfo")).split('\n'))
        if (l.startsWith("model name")) { m_cpuStatic.model = QString::fromUtf8(l.mid(l.indexOf(':') + 1)).trimmed(); break; }
    m_cpuStatic.model.remove(QRegularExpression("\\s+(\\d+-Core|Six-Core|Eight-Core) Processor$"));
    const QString base = "/sys/devices/system/cpu/";
    for (int i = 0;; i++) {
        const QString t = base + QString("cpu%1/topology/").arg(i);
        if (!QFile::exists(base + QString("cpu%1").arg(i))) break;
        const QString id = rs(t + "core_id");
        m_coreIds.append(id.toInt());
        phys.insert(rs(t + "physical_package_id") + ":" + id);
    }
    m_cpuStatic.threads = m_coreIds.size();
    m_cpuStatic.cores = phys.size();
    for (const QString &c : ls(base + "cpu0/cache", {"index*"})) {
        const QString p = base + "cpu0/cache/" + c + "/", level = rs(p + "level");
        if (level == "2") m_cpuStatic.cacheL2 = rs(p + "size");
        if (level == "3") m_cpuStatic.cacheL3 = rs(p + "size");
    }
    m_cpuStatic.mhzLimit = rn(base + "cpu0/cpufreq/cpuinfo_max_freq", 1e-3);
    m_cpuStatic.driver = rs(base + "cpu0/cpufreq/scaling_driver");
    m_cpuStatic.governors = rs(base + "cpu0/cpufreq/scaling_available_governors").split(' ', Qt::SkipEmptyParts);
    m_cpuStatic.epps = rs(base + "cpu0/cpufreq/energy_performance_available_preferences").split(' ', Qt::SkipEmptyParts);
    m_cpuStatic.epps.removeAll("custom");

    // systemd's udev helper decodes the SMBIOS memory table at boot, readable without root
    m_modules = parseDmi(rd(QString("/run/udev/data/+dmi:id")));
    QSet<QString> ch;
    static const QRegularExpression chan("(?:CHANNEL\\s*|DIMM[_ ]?)([A-H])", QRegularExpression::CaseInsensitiveOption);
    for (const Module &m : m_modules) {
        const auto x = chan.match(m.slot);
        if (x.hasMatch()) ch.insert(x.captured(1).toUpper());
    }
    m_channels = ch.size();

    // GPUs
    static const QRegularExpression card("^card\\d+$");
    for (const QString &c : ls("/sys/class/drm", {"card*"})) {
        if (!card.match(c).hasMatch()) continue;
        Gpu g;
        g.card = c;
        g.sysPath = "/sys/class/drm/" + c + "/device/";
        const QString vendor = rs(g.sysPath + "vendor").mid(2), device = rs(g.sysPath + "device").mid(2).toUpper();
        if (vendor.isEmpty()) continue;
        const QString rev = rs(g.sysPath + "revision").mid(2).toUpper();
        g.driver = QFileInfo(QFile::symLinkTarget(g.sysPath + "driver")).fileName();
        g.pci = QFileInfo(QFileInfo(g.sysPath).canonicalFilePath()).fileName();
        if (vendor == "1002")
            for (const QByteArray &l : rd(QString("/usr/share/libdrm/amdgpu.ids")).split('\n')) {
                const auto f = l.split(',');
                if (f.size() >= 3 && f[0].trimmed().toUpper() == device.toLatin1() && f[1].trimmed().toUpper() == rev.toLatin1()) {
                    g.name = QString::fromUtf8(f[2]).trimmed();
                    break;
                }
            }
        if (g.name.isEmpty()) {
            bool in = false;
            for (const QByteArray &l : rd(QString("/usr/share/hwdata/pci.ids")).split('\n')) {
                if (l.startsWith('#') || l.isEmpty()) continue;
                if (l[0] != '\t') { if (in) break; in = l.startsWith(vendor.toLatin1()); continue; }
                if (in && l.mid(1).toUpper().startsWith(device.toLatin1())) { g.name = QString::fromUtf8(l.mid(5)).trimmed(); break; }
            }
        }
        if (g.name.isEmpty())
            g.name = (vendor == "1002" ? "AMD " : vendor == "8086" ? "Intel " : vendor == "10de" ? "NVIDIA " : "GPU ") + device;
        g.vbios = rs(g.sysPath + "vbios_version");
        g.vramVendor = rs(g.sysPath + "mem_info_vram_vendor");
        const auto hw = ls(g.sysPath + "hwmon", {"hwmon*"});
        if (!hw.isEmpty()) g.hwmonPath = g.sysPath + "hwmon/" + hw.first() + "/";
        g.capMin = rn(g.hwmonPath + "power1_cap_min", 1e-6);
        g.capMax = rn(g.hwmonPath + "power1_cap_max", 1e-6);
        g.capDefault = rn(g.hwmonPath + "power1_cap_default", 1e-6);
        m_gpuStatic.append(g);
    }
}

void Reader::scanHwmon()
{
    m_hw.clear();
    m_diskTemp.clear();
    QHash<QString, QString> diskOf;                      // canonical device -> disk model/name
    for (const QString &b : ls("/sys/block")) {
        const QString c = QFileInfo("/sys/block/" + b + "/device").canonicalFilePath();
        if (!c.isEmpty()) diskOf[c] = b;
    }
    static const QRegularExpression re("^(temp|fan|in|power|freq|curr|pwm)(\\d+)(_input|_average)?$");
    for (const QString &h : ls("/sys/class/hwmon")) {
        const QString p = "/sys/class/hwmon/" + h + "/";
        QString chip = rs(p + "name");
        const QString dev = QFileInfo(p + "device").canonicalFilePath();
        if (diskOf.contains(dev)) {
            const QString model = rs("/sys/block/" + diskOf[dev] + "/device/model");
            if (!model.isEmpty()) chip = model;
            m_diskTemp[diskOf[dev]] = QFile::encodeName(p + "temp1_input");
        }
        QSet<QString> have;
        for (const QString &f : ls(p)) {
            const auto m = re.match(f);
            if (!m.hasMatch()) continue;
            const QString type = m.captured(1), id = type + m.captured(2);
            if ((type == "pwm") != m.captured(3).isEmpty() || have.contains(id)) continue;
            have.insert(id);
            HwFile x;
            x.path = QFile::encodeName(p + f);
            x.scale = 1e-3;
            Kind k = Kind::Temp;
            if (type == "fan") { k = Kind::Fan; x.scale = 1; }
            else if (type == "in") k = Kind::Volt;
            else if (type == "power") { k = Kind::Power; x.scale = 1e-6; }
            else if (type == "freq") { k = Kind::Freq; x.scale = 1e-6; }
            else if (type == "curr") k = Kind::Current;
            else if (type == "pwm") { k = Kind::Duty; x.scale = 100.0 / 255; }
            const QString label = rs(p + id + "_label");
            x.s = {h + "/" + id, chip, label.isEmpty() ? id : label, k, NaN};
            m_hw.append(x);
        }
    }
}

// ---------------------------------------------------------------- live data

Reader::Ticks Reader::parseTicks(const QList<QByteArray> &f)
{
    Ticks t;
    quint64 v[8] = {};
    for (int i = 0; i < 8 && i + 1 < f.size(); i++) { v[i] = f[i + 1].toULongLong(); t.total += v[i]; }
    t.idle = v[3] + v[4];
    t.user = v[0] + v[1];
    t.sys = v[2] + v[5] + v[6];
    t.io = v[4];
    return t;
}

static QList<QByteArray> fields(const QByteArray &l) { return l.simplified().split(' '); }

void Reader::cpu(Snapshot &s, double dt)
{
    Cpu &c = s.cpu;
    c = m_cpuStatic;
    QVector<Ticks> cores;
    for (const QByteArray &l : rd(QString("/proc/stat")).split('\n')) {
        const auto f = fields(l);
        if (l.startsWith("cpu ")) {
            const Ticks t = parseTicks(f);
            const double all = delta(t.total, m_prevCpu.total);
            if (!m_first && all > 0) {
                c.usage = 100.0 * (1 - double(delta(t.idle, m_prevCpu.idle)) / all);
                c.user = 100.0 * delta(t.user, m_prevCpu.user) / all;
                c.system = 100.0 * delta(t.sys, m_prevCpu.sys) / all;
                c.iowait = 100.0 * delta(t.io, m_prevCpu.io) / all;
            }
            m_prevCpu = t;
        } else if (l.startsWith("cpu")) {
            cores.append(parseTicks(f));
        } else if (l.startsWith("ctxt")) {
            const quint64 v = f.value(1).toULongLong();
            if (!m_first) c.ctxPerSec = delta(v, m_prevCtx) / dt;
            m_prevCtx = v;
        } else if (l.startsWith("intr")) {
            const quint64 v = f.value(1).toULongLong();
            if (!m_first) c.irqPerSec = delta(v, m_prevIrq) / dt;
            m_prevIrq = v;
        }
    }
    double sum = 0; int n = 0;
    for (int i = 0; i < cores.size(); i++) {
        Core k;
        k.coreId = m_coreIds.value(i, i);
        if (!m_first && i < m_prevCore.size()) {
            const double all = delta(cores[i].total, m_prevCore[i].total);
            k.usage = all > 0 ? std::clamp(100.0 * (1 - double(delta(cores[i].idle, m_prevCore[i].idle)) / all), 0.0, 100.0) : 0;
        }
        k.mhz = rn(QByteArray("/sys/devices/system/cpu/cpu") + QByteArray::number(i) + "/cpufreq/scaling_cur_freq", 1e-3);
        if (ok(k.mhz)) { sum += k.mhz; n++; c.mhzMax = ok(c.mhzMax) ? std::max(c.mhzMax, k.mhz) : k.mhz; }
        c.core.append(k);
    }
    if (n) c.mhzAvg = sum / n;
    m_prevCore = cores;

    const auto la = fields(rd(QString("/proc/loadavg")));
    if (la.size() >= 4) {
        c.load1 = la[0].toDouble(); c.load5 = la[1].toDouble(); c.load15 = la[2].toDouble();
        const auto rt = la[3].split('/');
        c.running = rt.value(0).toInt(); c.tasks = rt.value(1).toInt();
    }
    auto psi = [](const char *w) {
        const QByteArray d = rd(QByteArray("/proc/pressure/") + w);
        const int a = d.indexOf("avg10=");
        return a < 0 ? NaN : d.mid(a + 6, d.indexOf(' ', a) - a - 6).toDouble();
    };
    c.psiCpu = psi("cpu"); c.psiMem = psi("memory"); c.psiIo = psi("io");

    const QString b = "/sys/devices/system/cpu/";
    c.governor = rs(b + "cpu0/cpufreq/scaling_governor");
    c.epp = rs(b + "cpu0/cpufreq/energy_performance_preference");
    c.boost = rs(b + "cpufreq/boost");
}

static QString activeLine(const QString &path, double *active, double *max)
{
    QString hit;
    static const QRegularExpression re("(\\d+)\\s*M[Hh]z");
    for (const QString &l : rs(path).split('\n')) {
        const auto m = re.match(l);
        const double v = m.hasMatch() ? m.captured(1).toDouble() : NaN;
        if (max && ok(v)) *max = ok(*max) ? std::max(*max, v) : v;
        if (l.contains('*')) { hit = l; if (active) *active = v; }
    }
    return hit;
}

void Reader::gpus(Snapshot &s)
{
    for (const Gpu &st : m_gpuStatic) {
        Gpu g = st;
        const QString &p = g.sysPath, &h = g.hwmonPath;
        g.busy = rn(p + "gpu_busy_percent");
        g.memBusy = rn(p + "mem_busy_percent");
        g.videoBusy = rn(p + "vcn_busy_percent");
        g.vramTotal = rn(p + "mem_info_vram_total");
        g.vramUsed = rn(p + "mem_info_vram_used");
        g.gttTotal = rn(p + "mem_info_gtt_total");
        g.gttUsed = rn(p + "mem_info_gtt_used");
        g.perfLevel = rs(p + "power_dpm_force_performance_level");
        if (g.driver == "amdgpu") {
            activeLine(p + "pp_dpm_sclk", &g.sclk, &g.sclkMax);
            activeLine(p + "pp_dpm_mclk", &g.mclk, &g.mclkMax);
            activeLine(p + "pp_dpm_fclk", &g.fclk, nullptr);
            activeLine(p + "pp_dpm_socclk", &g.socclk, nullptr);
            static const QRegularExpression link("([\\d.]+)\\s*GT/s,?\\s*x(\\d+)");
            const auto m = link.match(activeLine(p + "pp_dpm_pcie", nullptr, nullptr));
            if (m.hasMatch()) {
                const double gt = m.captured(1).toDouble();
                const int gen = gt >= 64 ? 6 : gt >= 32 ? 5 : gt >= 16 ? 4 : gt >= 8 ? 3 : gt >= 5 ? 2 : 1;
                g.pcie = QString("PCIe %1.0 x%2").arg(gen).arg(m.captured(2));
            }
        } else {
            for (const char *f : {"gt_cur_freq_mhz", "gt_act_freq_mhz"})
                if (!ok(g.sclk)) g.sclk = rn(QString("/sys/class/drm/%1/%2").arg(g.card, f));
            g.sclkMax = rn(QString("/sys/class/drm/%1/gt_max_freq_mhz").arg(g.card));
        }
        if (!h.isEmpty()) {
            const double f = rn(h + "freq1_input", 1e-6), mf = rn(h + "freq2_input", 1e-6);
            if (ok(f)) g.sclk = f;
            if (ok(mf)) g.mclk = mf;
            for (int i = 1; i <= 3; i++) {
                const QString lab = rs(h + QString("temp%1_label").arg(i));
                const double t = rn(h + QString("temp%1_input").arg(i), 1e-3);
                if (lab == "junction") g.tJunction = t;
                else if (lab == "mem") g.tMem = t;
                else if (i == 1) g.tEdge = t;
            }
            g.watts = rn(h + "power1_average", 1e-6);
            if (!ok(g.watts)) g.watts = rn(h + "power1_input", 1e-6);
            g.cap = rn(h + "power1_cap", 1e-6);
            g.fanRpm = rn(h + "fan1_input");
            g.fanPct = rn(h + "pwm1", 100.0 / 255);
            g.millivolt = rn(h + "in0_input");
        }
        s.gpus.append(g);
    }
}

void Reader::memory(Snapshot &s, double dt)
{
    QHash<QByteArray, double> k;
    for (const QByteArray &l : rd(QString("/proc/meminfo")).split('\n')) {
        const int c = l.indexOf(':');
        if (c > 0) k[l.left(c)] = fields(l.mid(c + 1)).value(0).toDouble() * 1024;
    }
    Memory &m = s.mem;
    m.total = k["MemTotal"]; m.available = k["MemAvailable"]; m.free = k["MemFree"]; m.shared = k["Shmem"];
    m.cache = std::max(0.0, k["Buffers"] + k["Cached"] + k["SReclaimable"] - k["Shmem"]);
    m.apps = std::max(0.0, m.total - m.free - m.cache);
    m.dirty = k["Dirty"];
    m.swapTotal = k["SwapTotal"]; m.swapUsed = k["SwapTotal"] - k["SwapFree"];
    m.modules = m_modules; m.channels = m_channels;
    for (const QString &z : ls("/sys/block", {"zram*"})) {
        const auto f = fields(rd("/sys/block/" + z + "/mm_stat"));
        if (f.size() < 3) continue;
        m.zramData = (ok(m.zramData) ? m.zramData : 0) + f[0].toDouble();
        m.zramReal = (ok(m.zramReal) ? m.zramReal : 0) + f[2].toDouble();
    }
    quint64 in = 0, out = 0;
    for (const QByteArray &l : rd(QString("/proc/vmstat")).split('\n')) {
        if (l.startsWith("pswpin ")) in = l.mid(7).toULongLong();
        else if (l.startsWith("pswpout ")) out = l.mid(8).toULongLong();
    }
    if (!m_first) {
        const double page = sysconf(_SC_PAGESIZE);
        m.swapInRate = delta(in, m_prevSwIn) * page / dt;
        m.swapOutRate = delta(out, m_prevSwOut) * page / dt;
    }
    m_prevSwIn = in; m_prevSwOut = out;
}

void Reader::disks(Snapshot &s, double dt)
{
    if (m_n % 5 == 0) {
        m_volumes.clear();
        QSet<QString> seen;
        for (const QStorageInfo &v : QStorageInfo::mountedVolumes()) {
            const QString dev = QString::fromUtf8(v.device());
            if (!dev.startsWith("/dev/") || dev.startsWith("/dev/loop") || v.bytesTotal() <= 0 || seen.contains(dev)) continue;
            seen.insert(dev);
            m_volumes.append({v.rootPath(), QString::fromUtf8(v.fileSystemType()), dev, double(v.bytesTotal()), double(v.bytesTotal() - v.bytesFree())});
        }
    }
    QHash<QString, QList<QByteArray>> st;
    for (const QByteArray &l : rd(QString("/proc/diskstats")).split('\n')) {
        const auto f = fields(l);
        if (f.size() >= 13) st[QString::fromLatin1(f[2])] = f;
    }
    for (const QString &b : ls("/sys/block")) {
        const QString p = "/sys/block/" + b + "/";
        if (!QFile::exists(p + "device") || !st.contains(b)) continue;
        Disk d;
        d.dev = b;
        d.size = rn(p + "size", 512);
        if (!(d.size > 0)) continue;
        d.model = rs(p + "device/model");
        if (d.model.isEmpty()) d.model = b.startsWith("mmcblk") ? "SD / eMMC " + rs(p + "device/name") : b;
        d.kind = b.startsWith("nvme") ? "NVMe" : rs(p + "queue/rotational") == "1" ? "HDD" : "SSD";
        if (QFileInfo(p).canonicalFilePath().contains("/usb")) d.kind += " (USB)";
        const auto f = st[b];
        const DiskPrev now{f[5].toULongLong() * 512, f[9].toULongLong() * 512, f[12].toULongLong()};
        if (m_prevDisk.contains(b)) {
            const DiskPrev o = m_prevDisk[b];
            d.read = delta(now.rd, o.rd) / dt;
            d.write = delta(now.wr, o.wr) / dt;
            d.util = std::min(100.0, delta(now.ms, o.ms) / dt / 10.0);
        }
        m_prevDisk[b] = now;
        if (m_diskTemp.contains(b)) d.temp = rn(m_diskTemp[b], 1e-3);
        for (const Volume &v : m_volumes) {
            const QString part = QFileInfo(v.device).canonicalFilePath().mid(5);
            if (part == b || QFile::exists(p + part)) d.volumes.append(v);
        }
        s.disks.append(d);
    }
}

void Reader::nets(Snapshot &s, double dt)
{
    if (m_n % 10 == 0) {
        m_ips.clear();
        for (const QNetworkInterface &i : QNetworkInterface::allInterfaces())
            for (const QNetworkAddressEntry &a : i.addressEntries())
                if (a.ip().protocol() == QAbstractSocket::IPv4Protocol && !m_ips.contains(i.name())) m_ips[i.name()] = a.ip().toString();
    }
    QHash<QString, double> wifi;
    for (const QByteArray &l : rd(QString("/proc/net/wireless")).split('\n')) {
        const auto f = fields(l);
        if (f.size() > 4 && f[0].endsWith(':')) wifi[QString::fromLatin1(f[0].chopped(1))] = f[3].toDouble();
    }
    for (const QString &i : ls("/sys/class/net")) {
        if (i == "lo") continue;
        const QString p = "/sys/class/net/" + i + "/";
        if (!QFile::exists(p + "statistics")) continue;
        Net n;
        n.dev = i;
        n.physical = QFile::exists(p + "device");
        n.state = rs(p + "operstate");
        n.kind = QFile::exists(p + "wireless") ? L("Wi-Fi", "WLAN") : n.physical ? L("Cable", "Kabel") : QFile::exists(p + "tun_flags") ? "VPN" : L("Virtual", "Virtuell");
        n.ip = m_ips.value(i);
        n.linkMbit = rn(p + "speed");
        if (!(n.linkMbit > 0) || !n.physical) n.linkMbit = NaN;
        n.signalDbm = wifi.value(i, NaN);
        const NetPrev now{rd(p + "statistics/rx_bytes").trimmed().toULongLong(), rd(p + "statistics/tx_bytes").trimmed().toULongLong()};
        n.rxTotal = now.rx; n.txTotal = now.tx;
        if (m_prevNet.contains(i)) {
            n.rx = delta(now.rx, m_prevNet[i].rx) / dt;
            n.tx = delta(now.tx, m_prevNet[i].tx) / dt;
        }
        m_prevNet[i] = now;
        s.nets.append(n);
    }
}

void Reader::sensors(Snapshot &s)
{
    if (m_n % 60 == 59) scanHwmon();                     // hot-plugged drives
    for (const HwFile &h : m_hw) {
        Sensor x = h.s;
        x.value = rn(h.path, h.scale);
        if (!ok(x.value)) continue;
        s.sensors.append(x);
        if (x.kind != Kind::Temp) continue;
        const bool best = x.label == "Tdie" || x.label == "Tctl" || x.label.startsWith("Package id 0");
        if ((x.chip == "k10temp" || x.chip == "zenpower" || x.chip == "coretemp") && (best || !ok(s.cpu.temp))) s.cpu.temp = x.value;
    }
}

void Reader::battery(Snapshot &s)
{
    for (const QString &b : ls("/sys/class/power_supply")) {
        const QString p = "/sys/class/power_supply/" + b + "/";
        if (rs(p + "type") != "Battery" || rs(p + "scope") == "Device") continue;
        s.battery.present = true;
        s.battery.percent = rn(p + "capacity");
        s.battery.status = rs(p + "status");
        s.battery.watts = rn(p + "power_now", 1e-6);
        if (!ok(s.battery.watts)) s.battery.watts = rn(p + "current_now", 1e-6) * rn(p + "voltage_now", 1e-6);
        double full = rn(p + "energy_full"), design = rn(p + "energy_full_design");
        if (!ok(full)) { full = rn(p + "charge_full"); design = rn(p + "charge_full_design"); }
        s.battery.health = full / design * 100;
        s.battery.cycles = int(rs(p + "cycle_count").toInt());
        return;
    }
}

static QString niceName(const QByteArray &comm, const QByteArray &cmdline)
{
    const QString c = QString::fromUtf8(comm);
    QString a0 = QString::fromUtf8(cmdline.left(cmdline.indexOf('\0') < 0 ? cmdline.size() : cmdline.indexOf('\0')));
    a0 = a0.mid(std::max(a0.lastIndexOf('/'), a0.lastIndexOf('\\')) + 1);
    const int sp = a0.indexOf(" -");
    if (sp > 0) a0.truncate(sp);
    return c.size() >= 15 && a0.startsWith(c) ? a0 : c;  // the kernel cuts names at 15 characters
}

void Reader::procs(Snapshot &s)
{
    const double dt = std::max(0.05, m_procClock.restart() / 1000.0);
    const double hz = sysconf(_SC_CLK_TCK), page = sysconf(_SC_PAGESIZE);
    const int cpus = std::max(1, m_cpuStatic.threads);
    const uid_t me = getuid();
    for (auto &p : m_prevProc) p.seen = false;
    DIR *dir = opendir("/proc");
    if (!dir) return;
    while (dirent *e = readdir(dir)) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        const QByteArray base = QByteArray("/proc/") + e->d_name + "/";
        const QByteArray st = rd(base + "stat");
        const int a = st.indexOf('('), z = st.lastIndexOf(')');
        if (a < 0 || z < 0) continue;
        const auto f = st.mid(z + 2).split(' ');         // f[0] is field 3 (state)
        if (f.size() < 22) continue;
        const int pid = atoi(e->d_name);
        const QByteArray comm = st.mid(a + 1, z - a - 1);
        const quint64 ticks = f[11].toULongLong() + f[12].toULongLong(), start = f[19].toULongLong();

        ProcPrev &pp = m_prevProc[pid];
        const bool fresh = pp.start != start;
        if (fresh) { pp = {}; pp.start = start; }
        if (fresh || pp.comm != comm) {
            pp.comm = comm;
            QByteArray cl = rd(base + "cmdline");
            pp.kernel = cl.isEmpty() && f[21].toLongLong() == 0;
            pp.name = niceName(comm, cl);
            cl.replace('\0', ' ');
            pp.cmd = QString::fromUtf8(cl.left(2000)).trimmed();
            struct stat sb;
            const uint uid = ::stat(base.constData(), &sb) == 0 ? sb.st_uid : uint(-1);
            pp.mine = uid == me;
            if (!m_users.contains(uid)) {
                const passwd *pw = getpwuid(uid);
                m_users[uid] = pw ? QString::fromUtf8(pw->pw_name) : QString::number(uid);
            }
            pp.user = m_users[uid];
        }
        pp.seen = true;

        Proc p;
        p.key = p.pid = pid;
        p.start = start; p.name = pp.name; p.cmd = pp.cmd; p.user = pp.user; p.kernel = pp.kernel; p.mine = pp.mine;
        p.state = f[0].isEmpty() ? '?' : f[0][0];
        p.nice = f[16].toInt(); p.threads = f[17].toInt();
        p.ram = f[21].toDouble() * page;
        if (!fresh) p.cpu = std::min(100.0, 100.0 * delta(ticks, pp.ticks) / hz / dt / cpus);
        pp.ticks = ticks;

        if (pp.mine) {
            quint64 r = 0, w = 0;
            for (const QByteArray &l : rd(base + "io").split('\n')) {
                if (l.startsWith("read_bytes:")) r = l.mid(12).toULongLong();
                else if (l.startsWith("write_bytes:")) w = l.mid(13).toULongLong();
            }
            if (!fresh) { p.read = delta(r, pp.rd) / dt; p.write = delta(w, pp.wr) / dt; }
            pp.rd = r; pp.wr = w;

            // Which file handles belong to a GPU? Looked up now and then, not on every pass.
            if (pp.age < 3 || pp.age % 8 == pid % 8) {
                pp.drmFds.clear();
                if (DIR *fd = opendir((base + "fd").constData())) {
                    char t[64];
                    while (dirent *x = readdir(fd)) {
                        const ssize_t n = readlinkat(dirfd(fd), x->d_name, t, sizeof t);
                        if (n > 9 && !memcmp(t, "/dev/dri/", 9)) pp.drmFds.append(atoi(x->d_name));
                    }
                    closedir(fd);
                }
            }
            pp.age++;
            if (!pp.drmFds.isEmpty()) {
                QSet<QByteArray> clients;
                quint64 ns = 0; double vram = 0; bool any = false;
                for (int fd : pp.drmFds) {
                    const QByteArray info = rd(base + "fdinfo/" + QByteArray::number(fd));
                    if (!info.contains("drm-client-id")) continue;
                    QByteArray id; quint64 n = 0; double v = -1, res = 0;
                    for (const QByteArray &l : info.split('\n')) {
                        const int c = l.indexOf(':');
                        if (c < 0 || !l.startsWith("drm-")) continue;
                        const QByteArray key = l.left(c); const auto val = fields(l.mid(c + 1));
                        const double unit = val.value(1) == "KiB" ? 1024 : val.value(1) == "MiB" ? 1048576 : 1;
                        if (key == "drm-client-id" || key == "drm-pdev") id += val.value(0) + "/";
                        else if (key == "drm-engine-gfx" || key == "drm-engine-compute" || key == "drm-engine-render") n += val.value(0).toULongLong();
                        else if (key == "drm-memory-vram") v = val.value(0).toDouble() * unit;
                        else if (key.startsWith("drm-resident-vram")) res += val.value(0).toDouble() * unit;
                    }
                    if (clients.contains(id)) continue;
                    clients.insert(id);
                    any = true; ns += n; vram += v >= 0 ? v : res;
                }
                if (any) {
                    p.vram = vram;
                    p.gpu = pp.hasGpu ? std::min(100.0, delta(ns, pp.gpuNs) / (dt * 1e7)) : 0;
                    pp.gpuNs = ns; pp.hasGpu = true;
                }
            }
        }
        s.procs.append(p);
    }
    closedir(dir);
    for (auto it = m_prevProc.begin(); it != m_prevProc.end();) it = it->seen ? std::next(it) : m_prevProc.erase(it);
    if (m_firstProc) { m_firstProc = false; s.procs.clear(); return; }   // no rates yet
    s.hasProcs = true;
}

Snapshot Reader::sample(bool withProcs)
{
    Snapshot s;
    s.ms = QDateTime::currentMSecsSinceEpoch();
    const double dt = std::max(0.05, m_clock.restart() / 1000.0);
    cpu(s, dt); gpus(s); memory(s, dt); disks(s, dt); nets(s, dt); sensors(s); battery(s);
    if (withProcs) procs(s);
    s.frames = m_frames.poll(s.ms);
    s.cpu.procs = m_prevProc.size();
    s.uptime = qint64(fields(rd(QString("/proc/uptime"))).value(0).toDouble());
    m_first = false;
    m_n++;
    return s;
}

// ---------------------------------------------------------------- worker

void Sampler::start(int ms)
{
    m_reader = std::make_unique<Reader>();
    m_timer = new QTimer(this);
    m_timer->setTimerType(Qt::CoarseTimer);
    connect(m_timer, &QTimer::timeout, this, &Sampler::tick);
    m_timer->start(ms);
    tick();
    QTimer::singleShot(300, this, &Sampler::tick);       // first real rates quickly
}
void Sampler::setInterval(int ms) { if (m_timer) m_timer->start(ms); }

void Sampler::tick()
{
    const bool p = m_procs && (!m_lastProcs.isValid() || m_lastProcs.elapsed() > 1800 || m_lastProcs.elapsed() < 400);
    if (p) m_lastProcs.start();
    emit sampled(std::make_shared<Snapshot>(m_reader->sample(p)));
}
