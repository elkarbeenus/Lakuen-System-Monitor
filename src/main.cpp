#include "analysis.h"
#include "mainwindow.h"
#include <QDateTime>
#include <QTemporaryDir>
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTextStream>
#include <QTimer>
#include <sys/prctl.h>
#include <unistd.h>

static QTextStream &out() { static QTextStream s(stdout); return s; }

// One measurement as JSON, for scripts and for checking the numbers.
static int dump()
{
    Reader r;
    r.sample(true); QThread::msleep(1000);
    QElapsedTimer t; t.start();
    const Snapshot s = r.sample(true);
    const double cost = t.nsecsElapsed() / 1e6;
    QJsonObject o, v;
    const auto f = History::flatten(s);
    for (auto it = f.begin(); it != f.end(); ++it) if (ok(it.value())) v[it.key()] = it.value();
    o["values"] = v; o["cpu"] = s.cpu.model; o["sample_ms"] = cost;
    QJsonArray g, m, d, p, n;
    for (const Gpu &x : s.gpus) g.append(QJsonObject{{"name", x.name}, {"driver", x.driver}, {"pcie", x.pcie}, {"vram_total", x.vramTotal}});
    for (const Module &x : s.mem.modules) m.append(QJsonObject{{"slot", x.slot}, {"type", x.type}, {"mts", x.configured}, {"rated", x.rated}, {"part", x.part}});
    for (const Disk &x : s.disks) { QJsonArray vs; for (auto &w : x.volumes) vs.append(w.mount); d.append(QJsonObject{{"dev", x.dev}, {"model", x.model}, {"kind", x.kind}, {"temp", ok(x.temp) ? QJsonValue(x.temp) : QJsonValue()}, {"volumes", vs}}); }
    for (const Net &x : s.nets) n.append(QJsonObject{{"dev", x.dev}, {"kind", x.kind}, {"physical", x.physical}});
    auto ps = groupByName(s.procs);
    std::sort(ps.begin(), ps.end(), [](const Proc &a, const Proc &b) { return a.cpu > b.cpu; });
    for (int i = 0; i < ps.size() && i < 8; i++) p.append(QJsonObject{{"name", ps[i].name}, {"count", ps[i].count}, {"cpu", ps[i].cpu}, {"gpu", ok(ps[i].gpu) ? QJsonValue(ps[i].gpu) : QJsonValue()}, {"ram", ps[i].ram}, {"vram", ok(ps[i].vram) ? QJsonValue(ps[i].vram) : QJsonValue()}});
    o["gpus"] = g; o["ram"] = m; o["disks"] = d; o["nets"] = n; o["top"] = p; o["channels"] = s.mem.channels; o["sensors"] = int(s.sensors.size()); o["procs"] = int(s.procs.size());
    out() << QJsonDocument(o).toJson() << Qt::flush;
    return 0;
}

static int analyseFile(const QString &path)
{
    Run r;
    if (!loadRun(path, r)) { out() << "cannot read " << path << "\n"; return 1; }
    const RunReport x = examine(r.h);
    out() << QString("avg %1 fps, weakest 1 % %2, lowest %3, longest frame %4 ms, %5 stutters in %6 min\n").arg(num(x.avg, 1), num(x.low, 1), num(x.min, 1), num(x.worst), num(x.dips.size()), num(x.minutes));
    for (const Dip &d : x.dips) out() << QDateTime::fromMSecsSinceEpoch(d.ms).toString("HH:mm:ss") << "  " << num(d.fps, 1) << " / " << num(d.usual, 1) << " fps  " << num(d.seconds) << " s  " << d.causes.join(", ") << "\n";
    return 0;
}
static int crashes()
{
    QTemporaryDir dir; CrashWatch w(dir.path()); QEventLoop l;   // own folder: does not touch the collected finds
    QTimer::singleShot(8000, &l, &QEventLoop::quit);
    w.start(); l.exec();
    if (!w.error().isEmpty()) out() << "error: " << w.error() << "\n";
    for (const Event &e : w.events()) out() << QDateTime::fromMSecsSinceEpoch(e.ms).toString(Qt::ISODate) << "  " << e.title() << "  x" << e.count << "  " << e.signal << "\n    " << e.text.join("\n    ") << "\n";
    out() << w.events().size() << " found\n";
    return !w.error().isEmpty();
}

static int update(bool install)
{
    Updater u; QEventLoop l; bool failed = false;
    QObject::connect(&u, &Updater::changed, &l, [&] {
        out() << u.message() << "\n" << Qt::flush;
        const auto s = u.state();
        failed = s == Updater::Failed;
        if (s == Updater::Failed || s == Updater::UpToDate || s == Updater::Ready || (s == Updater::Available && !(install && Updater::canInstall()))) l.quit();
    });
    QTimer::singleShot(0, &u, [&] { u.check(install); });
    l.exec();
    return failed;
}

int main(int argc, char **argv)
{
    QStringList a; for (int i = 1; i < argc; i++) a << QString::fromLocal8Bit(argv[i]);
    auto value = [&](const QString &k) { const int i = a.indexOf(k); return i >= 0 ? a.value(i + 1) : QString(); };
    auto lang = [&] {
        QString l = value("--lang");
        if (l.isEmpty()) l = QSettings("Lakuen", "SystemMonitor").value("lang").toString();
        if (l.isEmpty()) l = QLocale::system().name();
        g_german = l.startsWith("de");
    };
    prctl(PR_SET_NAME, "lakuen-monitor");                // otherwise it is listed as "AppRun"
    QCoreApplication::setApplicationName("lakuen-system-monitor");
    QCoreApplication::setApplicationVersion(LSM_VERSION);

    if (a.contains("--help") || a.contains("-h")) {
        out() << "Lakuen System Monitor " LSM_VERSION "\n  --tray            start hidden in the tray\n  --dump            print one measurement as JSON\n  --check-update    look for a new version\n  --update          install a new version\n"
                 "  --analyse FILE    find the stutters in a recording\n  --launch-option   print the Steam launch option for the frame rate\n  --crashes         list crashes from the system journal\n"
                 "  --demo            show invented data\n  --screenshots DIR save a picture of every page\n  --lang de|en      language\n  --version\n";
        return 0;
    }
    if (a.contains("--launch-option")) { QCoreApplication app(argc, argv); out() << FrameReader::launchOption() << "\n"; return 0; }
    if (a.contains("--version")) { out() << LSM_VERSION "\n"; return 0; }
    if (a.contains("--analyse") || a.contains("--crashes")) { QCoreApplication app(argc, argv); lang(); return a.contains("--crashes") ? crashes() : analyseFile(value("--analyse")); }
    if (a.contains("--dump") || a.contains("--check-update") || a.contains("--update")) {
        QCoreApplication app(argc, argv);
        lang();
        return a.contains("--dump") ? dump() : update(a.contains("--update"));
    }

    const bool shots = a.contains("--screenshots"), demo = a.contains("--demo");
    if (shots) qputenv("QT_QPA_PLATFORM", "offscreen");
    // Drawn by the CPU into shared memory: the monitor must not disturb the GPU it is watching.
    QApplication app(argc, argv);
    QApplication::setApplicationDisplayName("Lakuen System Monitor");
    QApplication::setDesktopFileName("lakuen-system-monitor");
    QApplication::setWindowIcon(QIcon(":/icon.svg"));
    QApplication::setStyle("Fusion");
    QApplication::setQuitOnLastWindowClosed(false);
    lang();
    QPalette p(theme::bg);
    p.setColor(QPalette::Window, theme::bg); p.setColor(QPalette::Base, theme::card); p.setColor(QPalette::Button, theme::raised);
    for (auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(r, theme::text);
    p.setColor(QPalette::PlaceholderText, theme::faint); p.setColor(QPalette::Highlight, QColor("#2370cd")); p.setColor(QPalette::HighlightedText, Qt::white);
    app.setPalette(p); app.setStyleSheet(theme::sheet());

    const QString name = QString("lakuen-system-monitor-%1").arg(getuid());
    QLocalServer server;
    if (!shots && !demo) {                               // only one instance: a second start brings the first to the front
        QLocalSocket s; s.connectToServer(name);
        if (s.waitForConnected(300)) { s.write("show"); s.waitForBytesWritten(300); return 0; }
        QLocalServer::removeServer(name);
        server.setSocketOptions(QLocalServer::UserAccessOption); server.listen(name);
    }

    MainWindow w(demo);
    if (shots) { if (!demo) { QEventLoop l; QTimer::singleShot(8000, &l, &QEventLoop::quit); l.exec(); } w.screenshots(value("--screenshots")); return 0; }
    w.beforeRestart = [&] { server.close(); };
    QObject::connect(&server, &QLocalServer::newConnection, &w, [&] { while (auto *c = server.nextPendingConnection()) c->deleteLater(); w.bringUp(); });
    if (demo) { auto *t = new QTimer(&w); QObject::connect(t, &QTimer::timeout, &w, [&w] { w.demoTick(); }); t->start(1000); w.demoTick(); }
    if (!a.contains("--tray") || !QSystemTrayIcon::isSystemTrayAvailable()) static_cast<QWidget &>(w).show();
    return app.exec();
}
