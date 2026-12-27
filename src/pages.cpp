#include "mainwindow.h"
#include "analysis.h"
#include <QAbstractTableModel>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QFile>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QScreen>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTableView>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/resource.h>
#include <unistd.h>

static QString readText(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString(); }
static QVBoxLayout *column(QWidget *w) { auto *v = new QVBoxLayout(w); v->setContentsMargins(0, 0, 0, 0); v->setSpacing(12); return v; }
static QString ratio(double a, double b) { return ok(a) && ok(b) ? bytes(a) + " / " + bytes(b) : QString::fromUtf8("–"); }
static double share(double a, double b) { return b > 0 && ok(a) ? a / b : 0; }

template <class V> static QVector<TopList::Row> top(QVector<Proc> v, V value, Fmt fmt, double total, double floor, int n = 5)
{
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Proc &p) { const double x = value(p); return p.kernel || !ok(x) || x < floor; }), v.end());
    std::sort(v.begin(), v.end(), [&](const Proc &a, const Proc &b) { return value(a) > value(b); });
    QVector<TopList::Row> r;
    for (int i = 0; i < v.size() && i < n; i++)
        r.append({v[i].name + (v[i].count > 1 ? QString::fromUtf8("  ×%1").arg(v[i].count) : QString()), fmt(value(v[i])), share(value(v[i]), total)});
    return r;
}
static QString pct1(double v) { return pct(v, 1); }
static QString pct0(double v) { return pct(v); }
static QString rpm(double v) { return num(v) + " rpm"; }

// ------------------------------------------------------------------ overview
class Overview : public Page {
public:
    explicit Overview(State &s) : Page(s)
    {
        auto *v = column(this);
        v->addWidget(ins = new InsightList);
        auto *g = new QGridLayout; g->setSpacing(12);
        cpu = new Tile(L("Processor", "Prozessor"), theme::blue, &st.hist, "cpu.usage", 100);
        gpu = new Tile(L("Graphics card", "Grafikkarte"), theme::orange, &st.hist, "", 100);
        ram = new Tile(L("Memory", "Arbeitsspeicher"), theme::aqua, &st.hist, "ram.pct", 100);
        vram = new Tile(L("Video memory", "Grafikspeicher"), theme::yellow, &st.hist, "", 1);
        disk = new Tile(L("Drives", "Laufwerke"), theme::magenta, &st.hist, "disk.read", 0);
        net = new Tile(L("Network", "Netzwerk"), theme::green, &st.hist, "net.rx", 0);
        int i = 0;
        for (auto [t, id] : std::initializer_list<std::pair<Tile *, const char *>>{{cpu, "cpu"}, {gpu, "gpu"}, {ram, "ram"}, {vram, "gpu"}, {disk, "disk"}, {net, "net"}}) {
            g->addWidget(t, i / 3, i % 3); i++;
            connect(t, &Tile::clicked, this, [this, id = QString(id)] { emit go(id); });
        }
        for (int c = 0; c < 3; c++) g->setColumnStretch(c, 1);
        v->addLayout(g);
        auto *h = new QHBoxLayout; h->setSpacing(12);
        h->addWidget(tc = new TopList(L("Who is using the CPU?", "Wer beschäftigt die CPU?"), theme::blue), 1);
        h->addWidget(tg = new TopList(L("Who is using the GPU?", "Wer beschäftigt die GPU?"), theme::orange), 1);
        h->addWidget(tr = new TopList(L("Who is using the memory?", "Wer belegt den RAM?"), theme::aqua), 1);
        v->addLayout(h);
        auto *c = new Card(L("CPU cores", "CPU-Kerne")); c->box->addWidget(cores = new CoreGrid(&st.hist)); v->addWidget(c);
        v->addStretch();
    }
    void refresh() override
    {
        const Snapshot &s = *st.snap;
        auto hints = analyse(s, st.hist, st.procs); const auto bad = st.crash->verdict(1);
        if (!bad.isEmpty()) hints = bad + (hints.first().level == Insight::Good ? QVector<Insight>{} : hints);
        ins->set(hints);
        cpu->set(pct(s.cpu.usage), QStringList{degC(s.cpu.temp), mhz(s.cpu.mhzAvg)}.join("  "), 0);
        if (const Gpu *g = s.gpu()) {
            gpu->setKey(g->card + ".usage"); vram->setKey(g->card + ".vram"); vram->setMax(g->vramTotal);
            gpu->set(pct(g->busy), QStringList{degC(g->tEdge), mhz(g->sclk), watt(g->watts)}.join("  "), 0);
            vram->set(bytes(g->vramUsed), L("of %1", "von %1").arg(bytes(g->vramTotal)), 0);
        } else { gpu->set(QString::fromUtf8("–"), L("none found", "keine gefunden"), 0); vram->set(QString::fromUtf8("–"), {}, 0); }
        int mts = 0; for (const Module &m : s.mem.modules) mts = mts ? std::min(mts, m.configured) : m.configured;
        ram->set(bytes(s.mem.total - s.mem.available), L("of %1", "von %1").arg(bytes(s.mem.total)) + (mts ? QString("  %1 MT/s").arg(mts) : QString()), 0);
        disk->set(rate(s.diskRead()), L("written %1", "geschrieben %1").arg(rate(s.diskWrite())), 0);
        net->set(rate(s.netRx()), L("sent %1", "gesendet %1").arg(rate(s.netTx())), 0);
        cores->set(s.cpu.core);
        const QString wait = L("Measuring …", "Messe …");
        tc->set(top(st.grouped, [](const Proc &p) { return p.cpu; }, pct1, 100, 0.05), wait);
        tg->set(top(st.grouped, [](const Proc &p) { return p.gpu; }, pct1, 100, 0.05), L("No program is using the GPU noticeably, or the driver does not tell.", "Kein Programm nutzt die GPU spürbar, oder der Treiber verrät es nicht."));
        tr->set(top(st.grouped, [](const Proc &p) { return p.ram; }, bytes, s.mem.total, 1), wait);
    }
private:
    InsightList *ins; Tile *cpu, *gpu, *ram, *vram, *disk, *net; TopList *tc, *tg, *tr; CoreGrid *cores;
};

// ------------------------------------------------------------------ processor
class CpuPage : public Page {
public:
    explicit CpuPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *g = new QGridLayout; g->setSpacing(12);
        g->addWidget(new Graph(L("Usage", "Auslastung"), &st.hist, {{"cpu.usage", L("Total", "Gesamt"), theme::blue}, {"cpu.topcore", L("Busiest core", "Stärkster Kern"), theme::orange}}, pct0, 100), 0, 0);
        clock = new Graph(L("Clock", "Takt"), &st.hist, {{"cpu.mhz", L("Average", "Durchschnitt"), theme::blue}, {"cpu.mhz.max", L("Fastest core", "Schnellster Kern"), theme::orange}}, mhz);
        g->addWidget(clock, 0, 1);
        g->addWidget(new Graph(L("Temperature", "Temperatur"), &st.hist, {{"cpu.temp", "CPU", theme::blue}}, degC, 100), 1, 0);
        g->addWidget(new Graph(L("What the time is spent on", "Womit die Zeit verbracht wird"), &st.hist, {{"cpu.user", L("Programs", "Programme"), theme::blue}, {"cpu.system", "System", theme::orange}, {"cpu.iowait", L("Waiting for drives", "Warten auf Laufwerke"), theme::aqua}}, pct0, 100), 1, 1);
        v->addLayout(g);
        auto *c = new Card(L("Cores", "Kerne")); c->box->addWidget(cores = new CoreGrid(&st.hist)); v->addWidget(c);
        auto *f = new Card(L("Details", "Details")); f->box->addWidget(facts = new Facts(2)); v->addWidget(f);
        v->addStretch();
    }
    void refresh() override
    {
        const Cpu &c = st.snap->cpu;
        clock->setMax(ok(c.mhzLimit) ? std::ceil(c.mhzLimit / 1000) * 1000 : 0);
        cores->set(c.core);
        auto cache = [](QString k) { k.remove('K'); const int n = k.toInt(); return n >= 1024 ? QString("%1 MiB").arg(n / 1024) : n ? QString("%1 KiB").arg(n) : QString(); };
        facts->set(L("Model", "Modell"), c.model);
        facts->set(L("Cores / threads", "Kerne / Threads"), QString("%1 / %2").arg(c.cores).arg(c.threads));
        facts->set(L("Highest clock", "Höchster Takt"), mhz(c.mhzLimit));
        facts->set(L("Cache", "Cache"), QString("L2 %1, L3 %2").arg(cache(c.cacheL2), cache(c.cacheL3)));
        facts->set(L("Clock driver", "Takt-Treiber"), c.driver);
        facts->set("Governor / EPP", c.governor + (c.epp.isEmpty() ? "" : " / " + c.epp));
        facts->set("Boost", c.boost == "1" ? L("on", "an") : c.boost == "0" ? L("off", "aus") : QString());
        facts->set(L("Load (1 / 5 / 15 min)", "Last (1 / 5 / 15 min)"), QStringList{num(c.load1, 2), num(c.load5, 2), num(c.load15, 2)}.join(" / "));
        facts->set(L("Programs / threads", "Prozesse / Threads"), QString("%1 / %2").arg(c.procs).arg(c.tasks));
        facts->set(L("Running right now", "Gerade am Rechnen"), QString::number(c.running));
        facts->set(L("Context switches", "Kontextwechsel"), num(c.ctxPerSec) + " /s");
        facts->set(L("Interrupts", "Interrupts"), num(c.irqPerSec) + " /s");
        facts->set(L("Waiting for CPU / RAM / drives", "Warten auf CPU / RAM / Laufwerk"), QStringList{pct(c.psiCpu, 1), pct(c.psiMem, 1), pct(c.psiIo, 1)}.join(" / "));
        facts->set(L("Power draw", "Verbrauch"), L("only readable as administrator on Linux", "unter Linux nur als Administrator lesbar"));
    }
private:
    Graph *clock; CoreGrid *cores; Facts *facts;
};

// ------------------------------------------------------------------ graphics
class GpuPage : public Page {
public:
    explicit GpuPage(State &s) : Page(s) { box = column(this); }
    void refresh() override
    {
        const auto &gs = st.snap->gpus;
        if (!built) build(gs);
        for (int i = 0; i < gs.size() && i < facts.size(); i++) {
            const Gpu &g = gs[i]; Facts *f = facts[i];
            f->set(L("Model", "Modell"), g.name);
            f->set(L("Driver", "Treiber"), g.driver);
            f->set(L("Core clock", "Chip-Takt"), mhz(g.sclk) + (ok(g.sclkMax) ? L("  (up to %1)", "  (bis %1)").arg(mhz(g.sclkMax)) : QString()));
            f->set(L("Memory clock", "Speicher-Takt"), mhz(g.mclk) + (ok(g.mclkMax) ? L("  (up to %1)", "  (bis %1)").arg(mhz(g.mclkMax)) : QString()));
            f->set("Fabric / SoC", mhz(g.fclk) + " / " + mhz(g.socclk));
            f->set(L("Voltage", "Spannung"), num(g.millivolt) + " mV");
            f->set(L("Power / limit", "Verbrauch / Limit"), watt(g.watts) + " / " + watt(g.cap));
            f->set(L("Fan", "Lüfter"), rpm(g.fanRpm) + ", " + pct(g.fanPct));
            f->set(L("Video memory", "Grafikspeicher"), ratio(g.vramUsed, g.vramTotal) + (g.vramVendor.isEmpty() ? QString() : ", " + g.vramVendor));
            f->set(L("Borrowed RAM (GTT)", "Geliehener RAM (GTT)"), ratio(g.gttUsed, g.gttTotal));
            f->set(L("Memory controller", "Speicher-Controller"), pct(g.memBusy));
            f->set(L("Video engine", "Video-Einheit"), pct(g.videoBusy));
            f->set(L("Connection", "Anbindung"), g.pcie);
            f->set(L("Clock mode", "Takt-Modus"), g.perfLevel);
            f->set("VBIOS", g.vbios);
            f->set(L("Address", "Adresse"), g.pci);
        }
        const Gpu *g = st.snap->gpu();
        if (tg && g) {
            tg->set(top(st.grouped, [](const Proc &p) { return p.gpu; }, pct1, 100, 0.05), L("Nothing noticeable.", "Nichts Nennenswertes."));
            tv->set(top(st.grouped, [](const Proc &p) { return p.vram; }, bytes, g->vramTotal, 1e6), L("Nothing noticeable.", "Nichts Nennenswertes."));
        }
    }
private:
    void build(const QVector<Gpu> &gs)
    {
        built = true;
        if (gs.isEmpty()) { box->addWidget(new QLabel(L("No graphics card found.", "Keine Grafikkarte gefunden."))); box->addStretch(); return; }
        for (const Gpu &g : gs) {
            const QString k = g.card + ".";
            if (gs.size() > 1) { auto *l = new QLabel(g.name); l->setObjectName("h1"); box->addWidget(l); }
            auto *gr = new QGridLayout; gr->setSpacing(12);
            gr->addWidget(new Graph(L("Usage", "Auslastung"), &st.hist, {{k + "usage", L("Chip", "Chip"), theme::orange}, {k + "membusy", L("Memory controller", "Speicher-Controller"), theme::blue}}, pct0, 100), 0, 0);
            gr->addWidget(new Graph(L("Video memory", "Grafikspeicher"), &st.hist, {{k + "vram", "VRAM", theme::yellow}}, bytes, ok(g.vramTotal) ? g.vramTotal : 0), 0, 1);
            gr->addWidget(new Graph(L("Temperature", "Temperatur"), &st.hist, {{k + "temp", L("Edge", "Rand"), theme::blue}, {k + "junction", "Hotspot", theme::orange}, {k + "memtemp", L("Memory", "Speicher"), theme::aqua}}, degC, 110), 1, 0);
            gr->addWidget(new Graph(L("Power draw", "Verbrauch"), &st.hist, {{k + "watts", "GPU", theme::orange}}, watt, ok(g.cap) ? g.cap * 1.1 : 0), 1, 1);
            gr->addWidget(new Graph(L("Clock", "Takt"), &st.hist, {{k + "sclk", L("Chip", "Chip"), theme::orange}, {k + "mclk", L("Memory", "Speicher"), theme::aqua}}, mhz), 2, 0);
            gr->addWidget(new Graph(L("Fan", "Lüfter"), &st.hist, {{k + "fan", "", theme::blue}}, rpm), 2, 1);
            box->addLayout(gr);
            auto *c = new Card(L("Details", "Details")); auto *f = new Facts(2); c->box->addWidget(f); facts.append(f); box->addWidget(c);
        }
        auto *h = new QHBoxLayout; h->setSpacing(12);
        h->addWidget(tg = new TopList(L("Who is using the GPU?", "Wer beschäftigt die GPU?"), theme::orange), 1);
        h->addWidget(tv = new TopList(L("Who is using the video memory?", "Wer belegt den Grafikspeicher?"), theme::yellow), 1);
        box->insertLayout(box->count() - 1, h);
        box->addStretch();
    }
    QVBoxLayout *box; QVector<Facts *> facts; TopList *tg = nullptr, *tv = nullptr; bool built = false;
};

// ------------------------------------------------------------------ memory
class RamPage : public Page {
public:
    explicit RamPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *c = new Card(L("What the memory is used for", "Wofür der Speicher gebraucht wird")); c->box->addWidget(stack = new Stack); v->addWidget(c);
        auto *h = new QHBoxLayout; h->setSpacing(12);
        h->addWidget(used = new Graph(L("Used memory", "Belegter Speicher"), &st.hist, {{"ram.used", "RAM", theme::aqua}}, bytes), 1);
        h->addWidget(swap = new Graph(L("Swap", "Auslagerung (Swap)"), &st.hist, {{"swap.used", "Swap", theme::violet}}, bytes), 1);
        v->addLayout(h);
        auto *m = new Card(L("Modules and clock", "Riegel und Takt")); m->box->addWidget(mods = new QLabel); mods->setTextFormat(Qt::RichText); mods->setWordWrap(true); mods->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m->box->addWidget(clock = new Facts(2)); v->addWidget(m);
        auto *h2 = new QHBoxLayout; h2->setSpacing(12);
        h2->addWidget(tr = new TopList(L("Who is using the memory?", "Wer belegt den RAM?"), theme::aqua), 1);
        auto *f = new Card(L("Details", "Details")); f->box->addWidget(facts = new Facts(1)); f->box->addStretch(); h2->addWidget(f, 1);
        v->addLayout(h2); v->addStretch();
    }
    void refresh() override
    {
        const Memory &m = st.snap->mem;
        stack->set({{L("Programs", "Programme"), m.apps, theme::blue}, {L("File cache (freed when needed)", "Dateicache (wird bei Bedarf frei)"), m.cache, theme::aqua}, {L("Free", "Frei"), m.free, QColor("#3a404c")}}, bytes);
        used->setMax(m.total); swap->setMax(m.swapTotal > 0 ? m.swapTotal : 1);
        int mts = 0, rated = 0;
        QString html = "<table cellspacing='0' cellpadding='5'><tr style='color:#a0a6b1'><td>" + QStringList{L("Slot", "Steckplatz"), L("Size", "Größe"), L("Type", "Typ"), L("Runs at", "Läuft mit"), L("Rated", "Laut Teilenummer"), L("Maker", "Hersteller"), L("Part number", "Teilenummer")}.join("</td><td>") + "</td></tr>";
        for (const Module &x : m.modules) {
            mts = mts ? std::min(mts, x.configured) : x.configured; rated = rated ? std::min(rated, x.rated) : x.rated;
            html += "<tr><td>" + QStringList{x.slot.toHtmlEscaped(), bytes(x.size), x.type.toHtmlEscaped(), QString("%1 MT/s").arg(x.configured), x.rated > x.speed ? QString("%1 MT/s").arg(x.rated) : QString::fromUtf8("–"), x.vendor.toHtmlEscaped(), x.part.toHtmlEscaped()}.join("</td><td>") + "</td></tr>";
        }
        html += "</table>";
        if (m.modules.isEmpty()) html = L("This device does not report its memory modules.", "Dieses Gerät meldet seine Speicherriegel nicht.");
        if (html != last) mods->setText(last = html);
        clock->set(L("Data rate", "Datenrate"), mts ? QString("%1 MT/s").arg(mts) : QString());
        clock->set(L("Real clock", "Echter Takt"), mts ? QString("%1 MHz").arg(mts / 2) : QString());
        clock->set(L("Channels", "Kanäle"), m.channels ? QString::number(m.channels) : QString());
        clock->set(L("Highest possible throughput", "Höchster möglicher Durchsatz"), mts && m.channels ? num(mts * 8.0 * m.channels / 1000, 1) + " GB/s" : QString());
        tr->set(top(st.grouped, [](const Proc &p) { return p.ram; }, bytes, m.total, 1));
        facts->set(L("In use", "In Gebrauch"), ratio(m.total - m.available, m.total));
        facts->set(L("Available", "Verfügbar"), bytes(m.available));
        facts->set(L("Shared", "Gemeinsam genutzt"), bytes(m.shared));
        facts->set(L("Waiting to be written", "Wartet aufs Schreiben"), bytes(m.dirty));
        facts->set("Swap", ratio(m.swapUsed, m.swapTotal));
        facts->set(L("Swap in / out", "Swap lesen / schreiben"), rate(m.swapInRate) + " / " + rate(m.swapOutRate));
        if (ok(m.zramData)) facts->set(L("Compressed (zram)", "Komprimiert (zram)"), L("%1 squeezed into %2", "%1 auf %2 gepresst").arg(bytes(m.zramData), bytes(m.zramReal)));
    }
private:
    Stack *stack; Graph *used, *swap; QLabel *mods; Facts *clock, *facts; TopList *tr; QString last;
};

// ------------------------------------------------------------------ drives and network
class DiskPage : public Page {
public:
    explicit DiskPage(State &s) : Page(s) { box = column(this); box->addStretch(); }
    void refresh() override
    {
        QStringList ids; for (const Disk &d : st.snap->disks) ids << d.dev;
        for (const Disk &d : st.snap->disks) {
            if (!cards.contains(d.dev)) {
                Item i; i.card = new Card(d.model + "  (" + d.dev + ")");
                auto *h = new QHBoxLayout; h->setSpacing(18);
                h->addWidget(new Graph(L("Throughput", "Durchsatz"), &st.hist, {{"disk." + d.dev + ".read", L("Read", "Lesen"), theme::blue}, {"disk." + d.dev + ".write", L("Write", "Schreiben"), theme::orange}}, rate), 3);
                i.facts = new Facts(1); h->addWidget(i.facts, 2, Qt::AlignTop); i.card->box->addLayout(h);
                i.vols = new QVBoxLayout; i.card->box->addLayout(i.vols);
                box->insertWidget(box->count() - 1, i.card); cards[d.dev] = i;
            }
            Item &i = cards[d.dev];
            i.facts->set(L("Kind", "Art"), d.kind); i.facts->set(L("Size", "Größe"), bytes(d.size));
            i.facts->set(L("Busy", "Beschäftigt"), pct(d.util)); i.facts->set(L("Temperature", "Temperatur"), degC(d.temp));
            for (const Volume &v : d.volumes) {
                auto &b = i.bars[v.mount];
                if (!b.first) {
                    b.first = new QLabel; b.second = new QProgressBar; b.second->setTextVisible(false); b.second->setRange(0, 1000); b.second->setFixedHeight(8);
                    i.vols->addWidget(b.first); i.vols->addWidget(b.second);
                }
                b.first->setText(L("%1   %2 used, %3 free (%4)", "%1   %2 belegt, %3 frei (%4)").arg(v.mount, ratio(v.used, v.total), bytes(v.total - v.used), v.fs)); b.second->setValue(int(share(v.used, v.total) * 1000));
            }
        }
        for (auto it = cards.begin(); it != cards.end(); ++it) it->card->setVisible(ids.contains(it.key()));
    }
private:
    struct Item { Card *card = nullptr; Facts *facts = nullptr; QVBoxLayout *vols = nullptr; QHash<QString, QPair<QLabel *, QProgressBar *>> bars; };
    QVBoxLayout *box; QHash<QString, Item> cards;
};

class NetPage : public Page {
public:
    explicit NetPage(State &s) : Page(s) { box = column(this); box->addStretch(); }
    void refresh() override
    {
        QStringList ids;
        for (const Net &n : st.snap->nets) {
            ids << n.dev;
            if (!cards.contains(n.dev)) {
                Item i; i.card = new Card(n.kind + "  (" + n.dev + ")");
                auto *h = new QHBoxLayout; h->setSpacing(18);
                h->addWidget(new Graph(L("Throughput", "Durchsatz"), &st.hist, {{"net." + n.dev + ".rx", L("Received", "Empfangen"), theme::blue}, {"net." + n.dev + ".tx", L("Sent", "Gesendet"), theme::orange}}, rate), 3);
                i.facts = new Facts(1); h->addWidget(i.facts, 2, Qt::AlignTop); i.card->box->addLayout(h);
                box->insertWidget(box->count() - 1, i.card); cards[n.dev] = i;
            }
            Facts *f = cards[n.dev].facts;
            f->set(L("State", "Zustand"), n.state == "up" ? L("connected", "verbunden") : n.state == "down" ? L("not connected", "nicht verbunden") : L("active", "aktiv"));
            f->set(L("Local address", "Lokale Adresse"), n.ip);
            f->set(L("Right now", "Gerade"), bits(n.rx) + " / " + bits(n.tx));
            f->set(L("Since start", "Seit dem Start"), bytes(n.rxTotal) + " / " + bytes(n.txTotal));
            f->set(L("Link", "Verbindung"), ok(n.linkMbit) ? num(n.linkMbit) + " Mbit/s" : QString());
            if (ok(n.signalDbm)) f->set(L("Signal", "Signal"), num(n.signalDbm) + " dBm");
        }
        for (auto it = cards.begin(); it != cards.end(); ++it) it->card->setVisible(ids.contains(it.key()));
    }
private:
    struct Item { Card *card = nullptr; Facts *facts = nullptr; };
    QVBoxLayout *box; QHash<QString, Item> cards;
};

// ------------------------------------------------------------------ processes
class ProcModel : public QAbstractTableModel {
public:
    enum Col { Name, Pid, CpuC, Cores, GpuC, Ram, Vram, Read, Write, Threads, Nice, User, Cols };
    int cpus = 1;
    QVector<Proc> rows;
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(rows.size()); }
    int columnCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(Cols); }
    QVariant headerData(int s, Qt::Orientation o, int role) const override
    {
        if (o != Qt::Horizontal) return {};
        if (role == Qt::TextAlignmentRole) return int((s == Name || s == User ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
        if (role != Qt::DisplayRole) return {};
        return QStringList{L("Program", "Programm"), "PID", "CPU", L("Cores", "Kerne"), "GPU", "RAM", "VRAM", L("Read", "Lesen"), L("Write", "Schreiben"), "Threads", "Nice", L("User", "Benutzer")}.value(s);
    }
    QVariant raw(const Proc &p, int c) const
    {
        auto z = [](double v) { return ok(v) ? v : -1.0; };
        switch (c) {
        case Name: return p.name; case Pid: return p.pid; case CpuC: case Cores: return p.cpu; case GpuC: return z(p.gpu); case Ram: return p.ram; case Vram: return z(p.vram);
        case Read: return p.read; case Write: return p.write; case Threads: return p.threads; case Nice: return p.nice; default: return p.user;
        }
    }
    QVariant data(const QModelIndex &i, int role) const override
    {
        const Proc &p = rows[i.row()];
        if (role == Qt::UserRole) return raw(p, i.column());
        if (role == Qt::ToolTipRole) return p.cmd.left(400);
        if (role == Qt::TextAlignmentRole) return int((i.column() == Name || i.column() == User ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
        if (role != Qt::DisplayRole) return {};
        switch (i.column()) {
        case Name: return p.count > 1 ? p.name + QString::fromUtf8("  ×%1").arg(p.count) : p.name;
        case Pid: return p.key < 0 && p.count > 1 ? QString() : QString::number(p.pid);
        case CpuC: return pct(p.cpu, 1); case Cores: return num(p.cpu / 100 * cpus, 1);
        case GpuC: return ok(p.gpu) ? pct(p.gpu, 1) : QString(); case Ram: return p.ram > 0 ? bytes(p.ram) : QString(); case Vram: return ok(p.vram) && p.vram > 0 ? bytes(p.vram) : QString();
        case Read: return p.read >= 500 ? rate(p.read) : QString(); case Write: return p.write >= 500 ? rate(p.write) : QString();
        case Threads: return p.threads; case Nice: return p.nice; default: return p.user;
        }
    }
    void set(const QVector<Proc> &in)                    // keeps selection and scroll position
    {
        QHash<qint64, int> at;
        for (int i = 0; i < in.size(); i++) at[in[i].key] = i;
        for (int r = int(rows.size()) - 1; r >= 0; r--)
            if (!at.contains(rows[r].key)) { beginRemoveRows({}, r, r); rows.remove(r); endRemoveRows(); }
        for (Proc &p : rows) p = in[at.take(p.key)];
        if (!at.isEmpty()) {
            beginInsertRows({}, int(rows.size()), int(rows.size() + at.size()) - 1);
            for (int i : std::as_const(at)) rows.append(in[i]);
            endInsertRows();
        }
        if (!rows.isEmpty()) emit dataChanged(index(0, 0), index(int(rows.size()) - 1, Cols - 1));
    }
};
class ProcFilter : public QSortFilterProxyModel {
public:
    QString text; bool kernel = false, mine = false;
    void again() { invalidateFilter(); }
protected:
    bool filterAcceptsRow(int r, const QModelIndex &) const override
    {
        const Proc &p = static_cast<ProcModel *>(sourceModel())->rows[r];
        if (p.kernel && !kernel) return false;
        if (mine && !p.mine) return false;
        return text.isEmpty() || p.name.contains(text, Qt::CaseInsensitive) || p.cmd.contains(text, Qt::CaseInsensitive) || QString::number(p.pid) == text;
    }
};

class ProcPage : public Page {
public:
    explicit ProcPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *h = new QHBoxLayout; h->setSpacing(12);
        auto *find = new QLineEdit; find->setPlaceholderText(L("Search name, command or PID", "Name, Befehl oder PID suchen")); find->setClearButtonEnabled(true); find->setMaximumWidth(320);
        group = new QCheckBox(L("Group by program", "Nach Programm bündeln")); group->setChecked(st.cfg->value("procs/group", false).toBool());
        auto *mine = new QCheckBox(L("Only mine", "Nur meine")); auto *kern = new QCheckBox(L("Kernel", "Kernel"));
        h->addWidget(find, 1); h->addWidget(group); h->addWidget(mine); h->addWidget(kern); h->addStretch();
        v->addLayout(h);
        proxy.setSourceModel(&model); proxy.setSortRole(Qt::UserRole); proxy.setDynamicSortFilter(true);
        t = new QTableView; t->setModel(&proxy); t->setSortingEnabled(true); t->sortByColumn(ProcModel::CpuC, Qt::DescendingOrder);
        t->setSelectionBehavior(QAbstractItemView::SelectRows); t->setSelectionMode(QAbstractItemView::SingleSelection); t->setAlternatingRowColors(true); t->setShowGrid(false); t->setWordWrap(false);
        t->verticalHeader()->hide(); t->verticalHeader()->setDefaultSectionSize(28); t->setMinimumHeight(300);
        auto *hd = t->horizontalHeader(); hd->setSectionResizeMode(QHeaderView::Fixed); hd->setSectionResizeMode(0, QHeaderView::Stretch); hd->setHighlightSections(false);
        const int w[] = {0, 74, 72, 66, 72, 84, 84, 92, 96, 74, 58, 90};
        for (int i = 1; i < ProcModel::Cols; i++) t->setColumnWidth(i, w[i]);
        v->addWidget(t, 1);
        auto *b = new QHBoxLayout; b->setSpacing(10);
        info = new QLabel; info->setObjectName("dim"); info->setWordWrap(true);
        low = new QPushButton(L("Lower priority", "Priorität senken")); end = new QPushButton(L("End", "Beenden")); kill9 = new QPushButton(L("Force quit", "Sofort abschießen")); kill9->setObjectName("danger");
        b->addWidget(info, 1); b->addWidget(low); b->addWidget(end); b->addWidget(kill9); v->addLayout(b);
        connect(find, &QLineEdit::textChanged, this, [this](const QString &x) { proxy.text = x.trimmed(); proxy.again(); });
        connect(mine, &QCheckBox::toggled, this, [this](bool x) { proxy.mine = x; proxy.again(); });
        connect(kern, &QCheckBox::toggled, this, [this](bool x) { proxy.kernel = x; proxy.again(); });
        connect(group, &QCheckBox::toggled, this, [this](bool x) { st.cfg->setValue("procs/group", x); model.set(x ? st.grouped : st.procs); sel(); });
        connect(t->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { sel(); });
        connect(low, &QPushButton::clicked, this, [this] { act(0); });
        connect(end, &QPushButton::clicked, this, [this] { act(SIGTERM); });
        connect(kill9, &QPushButton::clicked, this, [this] { act(SIGKILL); });
        sel();
    }
    void refresh() override { model.cpus = std::max(1, st.snap->cpu.threads); model.set(group->isChecked() ? st.grouped : st.procs); sel(); }
private:
    const Proc *current() const { const auto i = t->selectionModel()->selectedRows(); return i.isEmpty() ? nullptr : &model.rows[proxy.mapToSource(i.first()).row()]; }
    void sel()
    {
        const Proc *p = current();
        const bool can = p && p->mine && (p->key > 0 || p->count == 1) && p->pid != getpid();
        low->setEnabled(can && p->nice < 10); end->setEnabled(can); kill9->setEnabled(can);
        if (!p) info->setText(L("Select a program to end it or lower its priority.", "Wähl ein Programm aus, um es zu beenden oder seine Priorität zu senken."));
        else if (p->count > 1) info->setText(L("Turn off grouping to end a single process.", "Schalt das Bündeln aus, um einen einzelnen Prozess zu beenden."));
        else info->setText(p->mine ? p->cmd.left(160) : L("This process belongs to the system.", "Dieser Prozess gehört dem System."));
    }
    void act(int sig)
    {
        const Proc *c = current();
        if (!c) return;
        const Proc p = *c;                               // the table keeps changing while the question is open
        if (sig) {
            QMessageBox q(QMessageBox::Warning, qApp->applicationDisplayName(),
                          (sig == SIGKILL ? L("Force %1 (PID %2) to quit?", "%1 (PID %2) sofort abschießen?") : L("End %1 (PID %2)?", "%1 (PID %2) beenden?")).arg(p.name).arg(p.pid) + "\n" + L("Unsaved work in it will be lost.", "Nicht Gespeichertes darin geht verloren."), QMessageBox::NoButton, this);
            auto *yes = q.addButton(sig == SIGKILL ? L("Force quit", "Abschießen") : L("End", "Beenden"), QMessageBox::AcceptRole);
            q.setDefaultButton(q.addButton(L("Cancel", "Abbrechen"), QMessageBox::RejectRole));
            q.exec();
            if (q.clickedButton() != yes) return;
        }
        // Same process as before? PIDs are reused.
        const QString s = readText(QString("/proc/%1/stat").arg(p.pid));
        const auto f = s.mid(s.lastIndexOf(')') + 2).split(' ');
        if (f.value(19).toULongLong() != p.start) { info->setText(L("The program has already ended.", "Das Programm ist schon beendet.")); return; }
        const int r = sig ? ::kill(p.pid, sig) : ::setpriority(PRIO_PROCESS, id_t(p.pid), 10);
        if (r) info->setText(L("That did not work: %1", "Das hat nicht geklappt: %1").arg(QString::fromLocal8Bit(std::strerror(errno))));
    }
    ProcModel model; ProcFilter proxy; QTableView *t; QLabel *info; QPushButton *low, *end, *kill9; QCheckBox *group;
};

// ------------------------------------------------------------------ sensors, recording
static QTableWidget *table(const QStringList &head)
{
    auto *t = new QTableWidget(0, int(head.size())); t->setHorizontalHeaderLabels(head); t->verticalHeader()->hide(); t->setShowGrid(false); t->setAlternatingRowColors(true);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers); t->setSelectionMode(QAbstractItemView::NoSelection); t->setFocusPolicy(Qt::NoFocus); t->verticalHeader()->setDefaultSectionSize(28); t->setMinimumHeight(260);
    t->setWordWrap(false); t->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed); t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i < head.size(); i++) t->setColumnWidth(i, 135);
    for (int i = 0; i < head.size(); i++) t->horizontalHeaderItem(i)->setTextAlignment((i ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    return t;
}
static void row(QTableWidget *t, int r, const QStringList &v)
{
    if (r >= t->rowCount()) t->setRowCount(r + 1);
    for (int c = 0; c < v.size(); c++) {
        if (!t->item(r, c)) { t->setItem(r, c, new QTableWidgetItem); t->item(r, c)->setTextAlignment((c ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter); }
        if (t->item(r, c)->text() != v[c]) t->item(r, c)->setText(v[c]);
    }
}
static QString sensorValue(Kind k, double v)
{
    switch (k) {
    case Kind::Temp: return ok(v) ? num(v, 1) + QString::fromUtf8(" °C") : num(v);
    case Kind::Fan: return rpm(v); case Kind::Volt: return num(v, 3) + " V"; case Kind::Power: return num(v, 1) + " W";
    case Kind::Freq: return mhz(v); case Kind::Current: return num(v, 2) + " A"; default: return pct(v);
    }
}
class SensorPage : public Page {
public:
    explicit SensorPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *h = new QHBoxLayout; auto *l = new QLabel(L("All sensors your system offers. Lowest, average and highest since program start.", "Alle Sensoren, die dein System anbietet. Tiefster, mittlerer und höchster Wert seit Programmstart.")); l->setObjectName("dim"); l->setWordWrap(true);
        auto *b = new QPushButton(L("Reset values", "Werte zurücksetzen")); connect(b, &QPushButton::clicked, this, [this] { st.sensorStats.clear(); });
        h->addWidget(l, 1); h->addWidget(b); v->addLayout(h);
        v->addWidget(t = table({"Sensor", L("Now", "Jetzt"), L("Lowest", "Tiefster"), L("Average", "Mittel"), L("Highest", "Höchster")}), 1);
    }
    void refresh() override
    {
        int r = 0;
        for (const Sensor &x : st.snap->sensors) { const auto s = st.sensorStats.value(x.id); row(t, r++, {x.chip + "  " + x.label, sensorValue(x.kind, x.value), sensorValue(x.kind, s.min), sensorValue(x.kind, s.avg()), sensorValue(x.kind, s.max)}); }
        t->setRowCount(r);
    }
private:
    QTableWidget *t;
};

// Finished recordings, newest first; the data is the file, or "demo:N"
static void fillRuns(QComboBox *b, const State &st, const QString &first)
{
    const QString had = b->currentData().toString(); const QSignalBlocker block(b);
    b->clear(); b->addItem(first, "");
    if (st.demo) for (int i : {1, 0}) b->addItem(i ? L("Demo, after the change", "Demo, nach der Änderung") : L("Demo, before the change", "Demo, vor der Änderung"), QString("demo:%1").arg(i));
    else for (const QFileInfo &f : QDir(Recorder::folder()).entryInfoList({"*.csv"}, QDir::Files, QDir::Name | QDir::Reversed).mid(0, 100)) {
        const QDateTime d = QDateTime::fromString(f.completeBaseName(), "yyyy-MM-dd_HH-mm-ss");
        b->addItem(d.isValid() ? uiLocale().toString(d, "ddd dd.MM.yyyy  HH:mm") : f.completeBaseName(), f.filePath());
    }
    b->setCurrentIndex(std::max(0, b->findData(had)));
}
static bool openRun(const QString &id, Run &out)
{
    out = {};
    if (id.startsWith("demo:")) { demoRun(id.mid(5).toInt(), out.h); return true; }
    QApplication::setOverrideCursor(Qt::WaitCursor); const bool good = loadRun(id, out); QApplication::restoreOverrideCursor();
    return good;
}
static QString fpsText(double v) { return ok(v) ? num(v, v < 100 ? 1 : 0) + " fps" : num(v); }
static QString msText(double v) { return ok(v) ? num(v) + " ms" : num(v); }

// ------------------------------------------------------------------ stutter
class FpsPage : public Page {
public:
    explicit FpsPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *h = new QHBoxLayout; h->setSpacing(10); src = new QComboBox; src->setMinimumWidth(250); src->setAccessibleName(L("Which session", "Welche Runde")); h->addWidget(src); note = new QLabel; note->setObjectName("dim"); note->setWordWrap(true); h->addWidget(note, 1); v->addLayout(h);
        connect(src, &QComboBox::currentIndexChanged, this, [this] { choose(); });
        auto *c = new Card; c->box->addWidget(sum = new Facts(3)); v->addWidget(c);
        v->addWidget(gf = new Graph(L("Frame rate", "Bildrate"), &st.hist, {{"frames.fps", "", theme::blue, true}}, fpsText));
        v->addWidget(gw = new Graph(L("Longest frame per measurement", "Längstes Bild je Messung"), &st.hist, {{"frames.worst", "", theme::orange}}, msText));
        auto *l = what = new QLabel(L("When it stuttered, and what else happened at that moment", "Wann es ruckelte und was in dem Moment sonst los war")); l->setObjectName("h2"); v->addWidget(l);
        t = table({L("At the same time", "Gleichzeitig"), L("Time", "Uhrzeit"), L("Lasted", "Dauer"), L("Frame rate", "Bildrate"), L("Usual", "Sonst"), L("Longest frame", "Längstes Bild")});
        for (int i = 1; i < 6; i++) t->setColumnWidth(i, i == 5 ? 125 : 100);
        v->addWidget(t);
        hint = new QLabel(L("Happening at the same time is a clue, not proof.", "Gleichzeitig heißt: ein Hinweis, kein Beweis.")); hint->setObjectName("dim"); v->addWidget(hint);

        auto *how = new Card(L("How the frame rate gets in here", "So kommt die Bildrate hier rein"));
        auto *x = new QLabel(L("PengVIn is recognised by itself; it reports an average about every five seconds. For Steam games, copy the launch option and paste it in Steam under Properties → Launch Options. MangoHud then writes every frame to a file, without showing anything on screen. With frame generation MangoHud may count the generated frames as well.",
                              "PengVIn wird von selbst erkannt und meldet etwa alle fünf Sekunden einen Mittelwert. Bei Steam-Spielen kopierst du die Startoption und fügst sie in Steam unter Eigenschaften → Startoptionen ein. MangoHud schreibt dann jedes Bild in eine Datei, ohne etwas im Spiel einzublenden. Mit Frame Generation zählt MangoHud die erzeugten Bilder unter Umständen mit."));
        x->setWordWrap(true); how->box->addWidget(x);
        auto *b = new QPushButton(L("Copy launch option", "Startoption kopieren")); auto *o = new QPushButton(L("Open folder", "Ordner öffnen"));
        connect(b, &QPushButton::clicked, this, [b] { QDir().mkpath(FrameReader::folder()); QApplication::clipboard()->setText(FrameReader::launchOption()); b->setText(L("Copied", "Kopiert")); QTimer::singleShot(2000, b, [b] { b->setText(L("Copy launch option", "Startoption kopieren")); }); });
        connect(o, &QPushButton::clicked, this, [] { QDir().mkpath(FrameReader::folder()); QDesktopServices::openUrl(QUrl::fromLocalFile(FrameReader::folder())); });
        used = new QLabel; used->setObjectName("dim");
        auto *hb = new QHBoxLayout; hb->setSpacing(10); hb->addWidget(b); hb->addWidget(o); hb->addWidget(used, 1); how->box->addLayout(hb);
        auto *au = new QCheckBox(L("Record by itself while a game reports its frame rate", "Von selbst aufzeichnen, solange ein Spiel seine Bildrate meldet")); au->setChecked(st.cfg->value("rec/auto", false).toBool());
        connect(au, &QCheckBox::toggled, this, [this](bool on) { st.cfg->setValue("rec/auto", on); }); how->box->addWidget(au);
        v->addWidget(how); v->addStretch();
    }
    void refresh() override
    {
        if (st.demo && src->count() == 0) fillRuns(src, st, liveName());
        if (!isLive()) return;
        const auto &tm = st.hist.times();
        if (!clock.isValid() || clock.elapsed() > 5000 || tm.size() < 20) { clock.start(); fill(st.hist); }
        const Frames &f = st.snap->frames;
        note->setText(f.source.isEmpty() ? L("No running game reports its frame rate.", "Gerade meldet kein Spiel seine Bildrate.") : L("%1, frame rate from %2", "%1, Bildrate von %2").arg(f.game, f.source));
    }
protected:
    void showEvent(QShowEvent *e) override
    {
        Page::showEvent(e); fillRuns(src, st, liveName());
        double size = 0; for (const QFileInfo &f : QDir(FrameReader::folder()).entryInfoList(QDir::Files)) size += f.size();
        used->setText(size > 0 ? L("MangoHud files: %1", "MangoHud-Dateien: %1").arg(bytes(size)) : QString());
        clock.invalidate();
    }
private:
    static QString liveName() { return L("Now (up to one hour back)", "Jetzt (bis eine Stunde zurück)"); }
    bool isLive() const { return src->currentData().toString().isEmpty(); }
    void choose()
    {
        const bool now = isLive();
        if (!now && !openRun(src->currentData().toString(), run)) { note->setText(L("This recording cannot be read.", "Diese Aufzeichnung ist nicht lesbar.")); run = {}; }
        else if (!now) note->setText(ok(rangeOf(run.h, "frames.fps").avg) ? QString() : L("This recording has no frame rate.", "In dieser Aufzeichnung steckt keine Bildrate."));
        for (Graph *g : {gf, gw}) { g->setHistory(now ? &st.hist : &run.h); g->setWhole(!now); }
        clock.invalidate();
        if (now) { if (st.snap) refresh(); } else fill(run.h);
    }
    void fill(const History &h)
    {
        const RunReport r = examine(h);
        sum->set(L("Average", "Mittel"), fpsText(r.avg)); sum->set(L("Weakest 1 % of the time", "Schwächstes 1 % der Zeit"), fpsText(r.low)); sum->set(L("Lowest", "Tiefster Wert"), fpsText(r.min));
        sum->set(L("Longest frame", "Längstes Bild"), msText(r.worst)); sum->set(L("Stutters", "Ruckler"), ok(r.avg) ? num(r.dips.size()) + (ok(r.dipsPerHour()) ? L("  (%1 per hour)", "  (%1 pro Stunde)").arg(num(r.dipsPerHour())) : QString()) : num(NaN)); sum->set(L("Evaluated", "Ausgewertet"), ok(r.avg) ? duration(qint64(r.minutes * 60)) : num(NaN));
        gw->setVisible(ok(r.worst));
        for (QWidget *w : std::initializer_list<QWidget *>{gf, what, t, hint}) w->setVisible(ok(r.avg));   // nothing measured yet: show how to get there instead
        int n = 0;
        for (int i = r.dips.size() - 1; i >= 0 && n < 200; i--) {
            const Dip &d = r.dips[i];
            row(t, n++, {d.causes.isEmpty() ? L("nothing noticeable measured", "nichts Auffälliges gemessen") : d.causes.join(", "), uiLocale().toString(QDateTime::fromMSecsSinceEpoch(d.ms), "HH:mm:ss"), num(d.seconds) + " s", fpsText(d.fps), fpsText(d.usual), msText(d.worst)});
            t->item(n - 1, 0)->setToolTip(d.causes.join("\n"));
        }
        if (!n) row(t, n++, {ok(r.avg) ? L("No stutter found", "Keine Ruckler gefunden") : L("No frame rate yet", "Noch keine Bildrate"), "", "", "", "", ""});
        t->setRowCount(n);
    }
    QComboBox *src; QLabel *note, *used, *what, *hint; Facts *sum; Graph *gf, *gw; QTableWidget *t; Run run; QElapsedTimer clock;
};

// ------------------------------------------------------------------ recording and comparison
class RecPage : public Page {
public:
    explicit RecPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *l = new QLabel(L("Record a gaming session and see afterwards what was at its limit. Pick two recordings to see whether a change really helped.", "Nimm eine Spielrunde auf und sieh danach, was am Limit war. Wähl zwei Aufzeichnungen, um zu sehen, ob eine Änderung wirklich etwas gebracht hat."));
        l->setObjectName("dim"); l->setWordWrap(true); v->addWidget(l);
        auto *h = new QHBoxLayout; h->setSpacing(10);
        btn = new QPushButton; btn->setObjectName("primary"); auto *dir = new QPushButton(L("Open folder", "Ordner öffnen")); text = new QLabel; text->setTextInteractionFlags(Qt::TextSelectableByMouse); text->setWordWrap(true);
        h->addWidget(btn); h->addWidget(dir); h->addWidget(text, 1); v->addLayout(h);
        auto *p = new QHBoxLayout; p->setSpacing(10); a = new QComboBox; b = new QComboBox; for (QComboBox *x : {a, b}) x->setMinimumWidth(250);
        a->setAccessibleName(L("Recording A", "Aufzeichnung A")); b->setAccessibleName(L("Recording B", "Aufzeichnung B"));
        p->addWidget(new QLabel("A")); p->addWidget(a); p->addSpacing(12); p->addWidget(new QLabel("B")); p->addWidget(b); p->addStretch(); v->addLayout(p);
        v->addWidget(g = new Graph(L("Frame rate over the session", "Bildrate im Lauf der Runde"), &both, {{"a", "A", theme::blue, true}, {"b", "B", theme::orange, true}}, fpsText)); g->setWhole(true); g->hide();
        v->addWidget(t = table({"", "", "", ""}), 1);
        connect(btn, &QPushButton::clicked, this, [this] {
            if (st.rec.active()) st.rec.stop();
            else if (!st.snap || !st.rec.start(*st.snap)) { text->setText(L("The file could not be created.", "Die Datei konnte nicht angelegt werden.")); return; }
            lists(); a->setCurrentIndex(0); b->setCurrentIndex(0); choose(); refresh();
        });
        connect(dir, &QPushButton::clicked, this, [] { QDir().mkpath(Recorder::folder()); QDesktopServices::openUrl(QUrl::fromLocalFile(Recorder::folder())); });
        for (QComboBox *x : {a, b}) connect(x, &QComboBox::currentIndexChanged, this, [this] { choose(); });
    }
    void refresh() override
    {
        btn->setText(st.rec.active() ? L("Stop recording", "Aufzeichnung beenden") : L("Start recording", "Aufzeichnung starten"));
        text->setText(st.rec.active() ? L("Recording for %1", "Läuft seit %1").arg(duration(st.rec.seconds())) : st.rec.path().isEmpty() ? L("Not recording.", "Keine Aufzeichnung.") : L("Saved: %1", "Gespeichert: %1").arg(st.rec.path()));
        if (st.demo && a->count() == 0) { lists(); a->setCurrentIndex(2); b->setCurrentIndex(1); }
        if (idA().isEmpty()) fill();
    }
protected:
    void showEvent(QShowEvent *e) override { Page::showEvent(e); if (!st.demo) { lists(); choose(); } }
private:
    struct M { QString key, name; Fmt f; int better; };   // better: 1 higher, -1 lower, 0 neither
    QString idA() const { return a->currentData().toString(); }
    QString idB() const { return b->currentData().toString(); }
    void lists() { fillRuns(a, st, L("Current recording", "Aktuelle Aufzeichnung")); fillRuns(b, st, L("Do not compare", "Nicht vergleichen")); }
    void choose()
    {
        b->setEnabled(!idA().isEmpty());
        for (auto [box, run, was, rep] : {std::tuple{a, &ra, &wasA, &repA}, std::tuple{b, &rb, &wasB, &repB}}) {
            const QString id = box->currentData().toString();
            if (id == *was) continue;
            *was = id; *run = {}; *rep = {};
            if (!id.isEmpty()) { if (openRun(id, *run)) *rep = examine(run->h); else text->setText(L("This recording cannot be read.", "Diese Aufzeichnung ist nicht lesbar.")); }
        }
        overlay(ra.h, comparing() ? rb.h : History(), "frames.fps", both);
        g->setVisible(!idA().isEmpty() && (ok(repA.avg) || (comparing() && ok(repB.avg)))); g->update();
        fill();
    }
    bool comparing() const { return !idA().isEmpty() && !idB().isEmpty(); }
    void fill()
    {
        const bool cmp = comparing(), file = !idA().isEmpty();
        t->setHorizontalHeaderLabels(cmp ? QStringList{L("Average of", "Mittelwerte"), "A", "B", L("B against A", "B gegen A")} : QStringList{L("Measurement", "Messwert"), L("Lowest", "Tiefster"), L("Average", "Mittel"), L("Highest", "Höchster")});
        t->setColumnWidth(3, cmp ? 190 : 135);
        int r = 0;
        auto diff = [&](const QString &name, double x, double y, Fmt f, int better, double same = 3) {
            QString d = num(NaN); QColor c = theme::dim;
            if (ok(x) && ok(y) && std::abs(x) > 1e-9) {
                double q = (y - x) / std::abs(x) * 100; if (std::abs(q) < 0.05) q = 0;
                d = (q > 0 ? "+" : "") + num(q, 1) + " %";
                if (better && std::abs(q) < same) d += L("  about equal", "  etwa gleich");
                else if (better) { const bool good = q * better > 0; d += good ? L("  better", "  besser") : L("  worse", "  schlechter"); c = good ? QColor("#4cc764") : QColor("#f08a8b"); }
            }
            row(t, r++, {name, f(x), f(y), d}); t->item(r - 1, 3)->setForeground(c);
        };
        if (cmp) {
            diff(L("Frame rate", "Bildrate"), repA.avg, repB.avg, fpsText, 1);
            diff(L("Frame rate, weakest 1 % of the time", "Bildrate, schwächstes 1 % der Zeit"), repA.low, repB.low, fpsText, 1);
            diff(L("Stutters per hour", "Ruckler pro Stunde"), repA.dipsPerHour(), repB.dipsPerHour(), one, -1, 20);
            diff(L("Length in minutes", "Länge in Minuten"), minutes(ra.h), minutes(rb.h), one, 0);
        }
        const Gpu *gp = st.snap ? st.snap->gpu() : nullptr;
        const QString ka = file ? mainGpu(ra.h) : gp ? gp->card + "." : "-", kb = cmp ? mainGpu(rb.h) : ka;
        for (const M &m : {M{"frames.fps", L("Frame rate", "Bildrate"), fpsText, 1}, M{"cpu.usage", L("CPU usage", "CPU-Auslastung"), pct0, 0}, M{"cpu.topcore", L("Busiest core", "Stärkster Kern"), pct0, 0}, M{"cpu.temp", L("CPU temperature", "CPU-Temperatur"), degC, -1}, M{"cpu.mhz", L("CPU clock", "CPU-Takt"), mhz, 0},
                           M{"G.usage", L("GPU usage", "GPU-Auslastung"), pct0, 0}, M{"G.junction", L("GPU hotspot", "GPU-Hotspot"), degC, -1}, M{"G.memtemp", L("Video memory temperature", "Grafikspeicher-Temperatur"), degC, -1}, M{"G.sclk", L("GPU clock", "GPU-Takt"), mhz, 0}, M{"G.watts", L("GPU power", "GPU-Verbrauch"), watt, -1},
                           M{"G.vram", L("Video memory", "Grafikspeicher"), bytes, 0}, M{"ram.used", "RAM", bytes, 0}, M{"swap.used", "Swap", bytes, 0}, M{"disk.read", L("Drives read", "Laufwerke lesen"), rate, 0}, M{"disk.write", L("Drives write", "Laufwerke schreiben"), rate, 0}, M{"net.rx", L("Network received", "Netzwerk empfangen"), rate, 0}, M{"net.tx", L("Network sent", "Netzwerk gesendet"), rate, 0}}) {
            auto key = [&](const QString &k) { return m.key.startsWith("G.") ? k + m.key.mid(2) : m.key; };
            if (cmp) { if (m.key != "frames.fps") diff(m.name, rangeOf(ra.h, key(ka)).avg, rangeOf(rb.h, key(kb)).avg, m.f, m.better); continue; }
            Range x;
            if (file) x = rangeOf(ra.h, key(ka)); else { const auto s = st.rec.stats().value(key(ka)); x = {s.min, s.avg(), s.max}; }
            row(t, r++, {m.name, m.f(x.min), m.f(x.avg), m.f(x.max)}); t->item(r - 1, 3)->setForeground(theme::text);
        }
        t->setRowCount(r);
    }
    static QString one(double v) { return num(v, 1); }
    static double minutes(const History &h) { return h.times().size() > 1 ? (h.times().last() - h.times().first()) / 60000.0 : NaN; }
    QPushButton *btn; QLabel *text; QComboBox *a, *b; Graph *g; QTableWidget *t; Run ra, rb; RunReport repA, repB; QString wasA, wasB; History both;
};

// ------------------------------------------------------------------ crashes
class CrashPage : public Page {
public:
    explicit CrashPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *l = new QLabel(L("Looks through the system journal every two minutes for hangs, hardware errors and crashed programs, and keeps what it finds. SteamOS itself often forgets this within hours.", "Sucht alle zwei Minuten im Systemprotokoll nach Hängern, Hardware-Fehlern und abgestürzten Programmen und merkt sich die Funde. SteamOS selbst vergisst sie oft nach Stunden."));
        l->setObjectName("dim"); l->setWordWrap(true); v->addWidget(l);
        v->addWidget(ins = new InsightList);
        t = table({L("What", "Was"), L("When", "Wann"), L("Messages", "Meldungen")}); t->setColumnWidth(1, 190); t->setSelectionMode(QAbstractItemView::SingleSelection); t->setSelectionBehavior(QAbstractItemView::SelectRows); t->setFocusPolicy(Qt::StrongFocus); v->addWidget(t);
        connect(t, &QTableWidget::currentCellChanged, this, [this] { detail(); });
        card = new Card; card->box->addWidget(head = new QLabel); head->setWordWrap(true); head->setTextFormat(Qt::RichText);
        card->box->addWidget(facts = new Facts(3)); card->box->addWidget(lines = new QLabel); lines->setObjectName("dim"); lines->setWordWrap(true); lines->setTextFormat(Qt::PlainText); lines->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *copy = new QPushButton(L("Copy", "Kopieren")); connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(plain); }); card->box->addWidget(copy, 0, Qt::AlignLeft); v->addWidget(card);
        auto *box = new QCheckBox(L("Write the latest readings to disk every five seconds, so that they survive a hard crash (at most 2 MB)", "Letzte Messwerte alle fünf Sekunden auf die Platte schreiben, damit sie einen harten Absturz überstehen (höchstens 2 MB)")); box->setChecked(st.cfg->value("crash/box", true).toBool());
        connect(box, &QCheckBox::toggled, this, [this](bool on) { st.cfg->setValue("crash/box", on); }); v->addWidget(box);
        auto *n = new QLabel(L("This only works while the monitor is running, for example in the tray.", "Das klappt nur, solange der Monitor läuft, zum Beispiel in der Taskleiste.")); n->setObjectName("dim"); n->setWordWrap(true); v->addWidget(n);
        auto *del = new QPushButton(L("Clear list", "Liste leeren")); connect(del, &QPushButton::clicked, this, [this] { if (QMessageBox::question(this, L("Clear list", "Liste leeren"), L("Remove all finds from this list? The system journal stays as it is.", "Alle Funde aus dieser Liste entfernen? Das Systemprotokoll bleibt, wie es ist.")) == QMessageBox::Yes) st.crash->forget(); }); v->addWidget(del, 0, Qt::AlignLeft);
        v->addStretch();
        connect(st.crash, &CrashWatch::changed, this, [this] { list(); });
        list();
    }
    void refresh() override {}
private:
    void list()
    {
        auto x = st.crash->verdict(14);
        if (!st.crash->error().isEmpty()) x.prepend({Insight::Warn, L("The system journal cannot be read", "Das Systemprotokoll ist nicht lesbar"), st.crash->error()});
        else if (x.isEmpty()) x.append({Insight::Good, L("No hangs or hardware errors found", "Keine Hänger oder Hardware-Fehler gefunden"), L("In the last 14 days, as far as the journal reaches back.", "In den letzten 14 Tagen, soweit das Protokoll zurückreicht.")});
        ins->set(x);
        const auto &e = st.crash->events(); const int n = int(e.size());
        for (int i = 0; i < n; i++) { const Event &c = e[n - 1 - i]; row(t, i, {c.title(), uiLocale().toString(QDateTime::fromMSecsSinceEpoch(c.ms), "ddd dd.MM.yyyy  HH:mm"), num(c.count)}); }
        t->setRowCount(n);
        if (n && t->currentRow() < 0) t->setCurrentCell(0, 0);
        detail();
    }
    void detail()
    {
        const auto &e = st.crash->events(); const int i = int(e.size()) - 1 - t->currentRow();
        const bool on = t->currentRow() >= 0 && i >= 0 && i < e.size(); card->setVisible(on);
        if (!on) return;
        const Event &c = e[i]; const QJsonObject &b = c.before;
        head->setText(QString("<b>%1</b><br><span style='color:#a0a6b1'>%2</span>").arg(c.title().toHtmlEscaped(), c.advice().toHtmlEscaped()));
        auto val = [&](const char *k) { return b.contains(k) ? b[k].toDouble() : NaN; };
        const QVector<QPair<QString, QString>> f{{L("Shortly before", "Kurz davor"), b.isEmpty() ? L("no readings", "keine Messwerte") : L("%1 s earlier", "%1 s vorher").arg((c.ms - qint64(b["ms"].toDouble(double(c.ms)))) / 1000)}, {L("Program", "Programm"), b["program"].toString()}, {L("Frame rate", "Bildrate"), fpsText(val("fps"))},
            {L("CPU", "CPU"), pct(val("cpu")) + "  " + degC(val("cpu_temp"))}, {"GPU", pct(val("gpu")) + "  " + degC(val("hotspot"))}, {L("GPU power", "GPU-Verbrauch"), watt(val("watts"))}, {"RAM", pct(val("ram"))}, {L("Video memory", "Grafikspeicher"), pct(val("vram")) + "  " + degC(val("vram_temp"))}, {"Signal", c.signal}};
        plain = c.title() + "\n" + uiLocale().toString(QDateTime::fromMSecsSinceEpoch(c.ms), QLocale::ShortFormat) + "\n";
        for (const auto &x : f) { facts->set(x.first, x.second); if (!x.second.isEmpty()) plain += x.first + ": " + x.second + "\n"; }
        lines->setText(c.text.join('\n')); plain += c.text.join('\n') + "\n";
    }
    InsightList *ins; QTableWidget *t; Card *card; QLabel *head, *lines; Facts *facts; QString plain;
};

class CtlPage : public Page {
public:
    explicit CtlPage(State &s) : Page(s) { column(this)->addWidget(c = new ControlPage); }
    void refresh() override { c->update(*st.snap); }
private:
    ControlPage *c;
};

// ------------------------------------------------------------------ system
class SysPage : public Page {
public:
    explicit SysPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto *c = new Card(L("This computer", "Dieser Computer")); c->box->addWidget(f = new Facts(2)); v->addWidget(c);
        bat = new Card(L("Battery", "Akku")); bat->box->addWidget(bf = new Facts(2)); bat->hide(); v->addWidget(bat);
        auto *k = new Card(L("System services with errors", "Systemdienste mit Fehlern")); k->box->addWidget(units = new QLabel(L("Checking …", "Prüfe …"))); units->setTextInteractionFlags(Qt::TextSelectableByMouse); units->setWordWrap(true); v->addWidget(k);
        auto *b = new QPushButton(L("Copy system report", "Systembericht kopieren"));
        connect(b, &QPushButton::clicked, this, [this, b] { QApplication::clipboard()->setText(report()); b->setText(L("Copied", "Kopiert")); QTimer::singleShot(2000, b, [b] { b->setText(L("Copy system report", "Systembericht kopieren")); }); });
        auto *n = new QLabel(L("Contains hardware, versions and current values. No names, addresses or serial numbers.", "Enthält Hardware, Versionen und aktuelle Werte. Keine Namen, Adressen oder Seriennummern.")); n->setObjectName("dim"); n->setWordWrap(true);
        auto *h = new QHBoxLayout; h->setSpacing(12); h->addWidget(b); h->addWidget(n, 1); v->addLayout(h); v->addStretch();
        if (QApplication::arguments().contains("--demo")) { units->setText(L("None. All services are running.", "Keine. Alle Dienste laufen.")); mesa = "Demo"; return; }
        auto *p = new QProcess(this);
        connect(p, &QProcess::finished, this, [this, p] {
            QStringList l;
            for (QString x : QString::fromUtf8(p->readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) { x.remove(QChar(0x25cf)); l << x.simplified().section(' ', 0, 0) + "   " + x.simplified().section(' ', 4); }
            units->setText(l.isEmpty() ? L("None. All services are running.", "Keine. Alle Dienste laufen.") : l.join('\n')); p->deleteLater();
        });
        p->start("systemctl", {"--failed", "--no-legend", "--plain"});
        auto *q = new QProcess(this);                    // package database only, starts no GPU program
        connect(q, &QProcess::finished, this, [this, q] { mesa = QString::fromUtf8(q->readAllStandardOutput()).section(' ', 1, 1).trimmed(); q->deleteLater(); });
        q->start("pacman", {"-Q", "mesa"});
    }
    void refresh() override
    {
        const Snapshot &s = *st.snap;
        const auto r = rows();
        for (const auto &x : r) f->set(x.first, x.second);
        f->set(L("Running for", "Läuft seit"), duration(s.uptime));
        bat->setVisible(s.battery.present);
        if (s.battery.present) {
            bf->set(L("Charge", "Ladung"), pct(s.battery.percent)); bf->set(L("State", "Zustand"), s.battery.status); bf->set(L("Power", "Leistung"), num(s.battery.watts, 1) + " W");
            bf->set(L("Health", "Gesundheit"), pct(s.battery.health)); bf->set(L("Charge cycles", "Ladezyklen"), s.battery.cycles ? QString::number(s.battery.cycles) : QString());
        }
    }
private:
    QList<QPair<QString, QString>> rows() const
    {
        const bool demo = QApplication::arguments().contains("--demo");
        const Snapshot &s = *st.snap; const Gpu *g = s.gpu();
        const QString d = "/sys/class/dmi/id/", os = readText("/etc/os-release"), ver = os.section("VERSION_ID=", 1).section('\n', 0, 0).remove('"');
        QStringList scr; for (QScreen *x : QApplication::screens()) scr << QString("%1 × %2, %3 Hz").arg(qRound(x->size().width() * x->devicePixelRatio())).arg(qRound(x->size().height() * x->devicePixelRatio())).arg(num(x->refreshRate()));
        return {{L("System", "System"), demo ? "SteamOS (Demo)" : QSysInfo::prettyProductName() + (QSysInfo::prettyProductName().contains(ver) ? "" : " " + ver)}, {"Kernel", demo ? "Demo" : QSysInfo::kernelVersion()},
                {L("Mainboard", "Mainboard"), demo ? "Demo" : readText(d + "board_vendor") + " " + readText(d + "board_name")}, {"BIOS", demo ? "Demo" : readText(d + "bios_version") + " (" + readText(d + "bios_date") + ")"},
                {L("Processor", "Prozessor"), s.cpu.model}, {L("Graphics card", "Grafikkarte"), g ? g->name : QString()}, {L("Memory", "Arbeitsspeicher"), bytes(s.mem.total)}, {"Mesa", mesa},
                {L("Session", "Sitzung"), demo ? QString("KDE wayland") : qEnvironmentVariable("XDG_CURRENT_DESKTOP") + " " + qEnvironmentVariable("XDG_SESSION_TYPE")}, {L("Screens", "Bildschirme"), demo ? "1920 × 1080, 60 Hz" : scr.join("; ")}};
    }
    QString report() const
    {
        const Snapshot &s = *st.snap; QStringList l{"Lakuen System Monitor " + QApplication::applicationVersion()};
        for (const auto &x : rows()) l << x.first + ": " + x.second;
        for (const Module &m : s.mem.modules) l << QString("RAM %1: %2 %3 %4 MT/s %5").arg(m.slot, bytes(m.size), m.type).arg(m.configured).arg(m.part);
        l << "CPU: " + pct(s.cpu.usage) + ", " + degC(s.cpu.temp) + ", " + mhz(s.cpu.mhzAvg);
        for (const Gpu &g : s.gpus) l << "GPU: " + pct(g.busy) + ", " + degC(g.tEdge) + ", " + mhz(g.sclk) + ", " + watt(g.watts) + ", VRAM " + ratio(g.vramUsed, g.vramTotal);
        for (const Insight &i : analyse(s, st.hist, {})) l << "- " + i.title + ": " + i.text;
        return l.join('\n');
    }
    Facts *f, *bf; Card *bat; QLabel *units; QString mesa;
};

// ------------------------------------------------------------------ settings
static QString desktopFile(const QString &exec)
{
    QString e = exec; e.replace('\\', "\\\\").replace('"', "\\\"").replace('`', "\\`").replace('$', "\\$").replace('%', "%%");
    return "[Desktop Entry]\nType=Application\nName=Lakuen System Monitor\nComment=" + L("Control centre for SteamOS", "Kontrollzentrum für SteamOS") + "\nExec=\"" + e + "\"%1\nIcon=lakuen-system-monitor\nTerminal=false\nCategories=System;Monitor;\n";
}
static bool writeFile(const QString &path, const QByteArray &d) { QDir().mkpath(QFileInfo(path).path()); QFile f(path); return f.open(QIODevice::WriteOnly) && f.write(d) == d.size(); }
static QString dataHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }
static void installIcon() { QFile f(":/icon.svg"); if (f.open(QIODevice::ReadOnly)) writeFile(dataHome() + "/icons/hicolor/scalable/apps/lakuen-system-monitor.svg", f.readAll()); }

class SettingsPage : public Page {
public:
    explicit SettingsPage(State &s) : Page(s)
    {
        auto *v = column(this);
        auto check = [this](const QString &text, const QString &key, bool def) { auto *c = new QCheckBox(text); c->setChecked(st.cfg->value(key, def).toBool()); connect(c, &QCheckBox::toggled, this, [this, key](bool x) { st.cfg->setValue(key, x); }); return c; };
        auto line = [](Card *c, const QString &t, QWidget *w) { auto *h = new QHBoxLayout; auto *l = new QLabel(t); l->setFixedWidth(260); h->addWidget(l); h->addWidget(w); h->addStretch(); c->box->addLayout(h); };

        auto *u = new Card("Updates");
        status = new QLabel; status->setWordWrap(true); u->box->addWidget(status);
        bar = new QProgressBar; bar->setTextVisible(false); bar->setFixedHeight(8); bar->hide(); u->box->addWidget(bar);
        u->box->addWidget(check(L("Look for updates automatically", "Automatisch nach Updates suchen"), "update/check", true));
        u->box->addWidget(check(L("Install updates automatically (active after the next start)", "Updates automatisch installieren (aktiv ab dem nächsten Start)"), "update/install", true));
        auto *uh = new QHBoxLayout; btn = new QPushButton; notes = new QPushButton(L("What's new", "Was ist neu")); uh->addWidget(btn); uh->addWidget(notes); uh->addStretch(); u->box->addLayout(uh);
        connect(notes, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(Updater::releasesUrl())); });
        connect(btn, &QPushButton::clicked, this, [this] { const auto x = st.upd->state(); if (x == Updater::Ready) emit restart(); else if (x == Updater::Available) st.upd->download(); else st.upd->check(st.cfg->value("update/install", true).toBool()); });
        connect(st.upd, &Updater::changed, this, [this] { upd(); });
        connect(st.upd, &Updater::progress, this, [this](qint64 a, qint64 b) { if (b > 0) { bar->setRange(0, 1000); bar->setValue(int(a * 1000 / b)); } });
        v->addWidget(u); upd();

        auto *g = new Card(L("General", "Allgemein"));
        auto *lang = new QComboBox; lang->addItem(L("Like the system", "Wie das System"), ""); lang->addItem("Deutsch", "de"); lang->addItem("English", "en"); lang->setCurrentIndex(std::max(0, lang->findData(st.cfg->value("lang", "").toString())));
        connect(lang, &QComboBox::currentIndexChanged, this, [this, lang] { st.cfg->setValue("lang", lang->currentData()); again->show(); });
        line(g, L("Language", "Sprache"), lang);
        again = new QPushButton(L("Restart to change the language", "Neu starten, um die Sprache zu wechseln")); again->hide(); connect(again, &QPushButton::clicked, this, [this] { emit restart(); }); g->box->addWidget(again, 0, Qt::AlignLeft);
        auto *iv = new QComboBox; for (int ms : {500, 1000, 2000, 5000}) iv->addItem(L("every %1 s", "alle %1 s").arg(num(ms / 1000.0, ms < 1000 ? 1 : 0)), ms); iv->setCurrentIndex(std::max(0, iv->findData(st.cfg->value("interval", 1000).toInt())));
        connect(iv, &QComboBox::currentIndexChanged, this, [this, iv] { st.cfg->setValue("interval", iv->currentData()); emit intervalChanged(iv->currentData().toInt()); });
        line(g, L("Measure", "Messen"), iv);
        g->box->addWidget(check(L("Keep running in the tray when the window is closed", "Beim Schließen in der Taskleiste weiterlaufen"), "tray", false));
        auto *au = new QCheckBox(L("Start with the desktop (in the tray)", "Mit dem Desktop starten (in der Taskleiste)")); const QString af = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart/lakuen-system-monitor.desktop"; au->setChecked(QFile::exists(af));
        connect(au, &QCheckBox::toggled, this, [af](bool x) { if (x) writeFile(af, desktopFile(target()).arg(" --tray").toUtf8()); else QFile::remove(af); });
        g->box->addWidget(au);
        auto *menu = new QPushButton(L("Add to the start menu", "Ins Startmenü eintragen"));
        connect(menu, &QPushButton::clicked, this, [menu] { installIcon(); const bool good = writeFile(dataHome() + "/applications/lakuen-system-monitor.desktop", desktopFile(target()).arg("").toUtf8()); menu->setText(good ? L("Added to the start menu", "Im Startmenü eingetragen") : L("That did not work", "Das hat nicht geklappt")); });
        g->box->addWidget(menu, 0, Qt::AlignLeft); v->addWidget(g);

        auto *a = new Card(L("Warnings", "Warnungen"));
        a->box->addWidget(check(L("Notify me when something gets too hot", "Benachrichtige mich, wenn etwas zu heiß wird"), "alert/on", true));
        auto spin = [&](const QString &t, const QString &key, int def) { auto *s = new QSpinBox; s->setRange(50, 115); s->setSuffix(QString::fromUtf8(" °C")); s->setValue(st.cfg->value(key, def).toInt()); connect(s, &QSpinBox::valueChanged, this, [this, key](int x) { st.cfg->setValue(key, x); }); line(a, t, s); };
        spin(L("Processor from", "Prozessor ab"), "alert/cpu", 90); spin(L("GPU hotspot from", "GPU-Hotspot ab"), "alert/gpu", 100); spin(L("Video memory from", "Grafikspeicher ab"), "alert/vram", 100);
        v->addWidget(a);

        auto *i = new Card(L("About", "Über"));
        auto *t = new QLabel(QString("Lakuen System Monitor %1<br>by Dominic Lesina x Claude<br><a style='color:#6aabf1' href='https://github.com/elkarbeenus/Lakuen-System-Monitor'>github.com/elkarbeenus/Lakuen-System-Monitor</a><br><span style='color:#a0a6b1'>%2</span>").arg(QApplication::applicationVersion(), L("Sends no data. The only connection is the update check at GitHub.", "Sendet keine Daten. Die einzige Verbindung ist die Update-Prüfung bei GitHub.")));
        t->setOpenExternalLinks(true); i->box->addWidget(t); v->addWidget(i); v->addStretch();
    }
    void refresh() override {}
private:
    static QString target() { const QString a = Updater::appImage(); return a.isEmpty() ? QApplication::applicationFilePath() : a; }
    void upd()
    {
        const auto s = st.upd->state();
        status->setText(s == Updater::Idle ? L("Installed: version %1", "Installiert: Version %1").arg(QApplication::applicationVersion()) : st.upd->message());
        bar->setVisible(s == Updater::Downloading); if (s == Updater::Downloading) bar->setRange(0, 0);
        btn->setEnabled(s != Updater::Checking && s != Updater::Downloading);
        btn->setText(s == Updater::Ready ? L("Restart now", "Jetzt neu starten") : s == Updater::Available ? L("Install update", "Update installieren") : L("Check now", "Jetzt prüfen"));
    }
    QLabel *status; QProgressBar *bar; QPushButton *btn, *notes, *again;
};

Page *makeOverview(State &s) { return new Overview(s); } Page *makeCpu(State &s) { return new CpuPage(s); } Page *makeGpu(State &s) { return new GpuPage(s); }
Page *makeRam(State &s) { return new RamPage(s); } Page *makeDisks(State &s) { return new DiskPage(s); } Page *makeNet(State &s) { return new NetPage(s); }
Page *makeProcs(State &s) { return new ProcPage(s); } Page *makeSensors(State &s) { return new SensorPage(s); } Page *makeControl(State &s) { return new CtlPage(s); }
Page *makeRec(State &s) { return new RecPage(s); } Page *makeSystem(State &s) { return new SysPage(s); } Page *makeSettings(State &s) { return new SettingsPage(s); }
Page *makeFps(State &s) { return new FpsPage(s); } Page *makeCrash(State &s) { return new CrashPage(s); }
