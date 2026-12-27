#include "mainwindow.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QMenu>
#include <QProcess>
#include <QScrollArea>
#include <QTimer>

MainWindow::MainWindow(bool demo) : m_cfg("Lakuen", "SystemMonitor"), m_demo(demo)
{
    qRegisterMetaType<Snap>();
    st.cfg = &m_cfg;
    st.upd = new Updater(this);
    st.demo = demo;
    st.crash = new CrashWatch(CrashWatch::folder(), this);
    if (demo) st.crash->demo();
    connect(st.crash, &CrashWatch::severe, this, [this](const Event &e) { if (m_tray && m_cfg.value("alert/on", true).toBool()) m_tray->showMessage(e.title(), e.advice(), QSystemTrayIcon::Warning); });
    setWindowTitle(QApplication::applicationDisplayName());
    resize(1240, 800); setMinimumSize(900, 620);
    if (!demo && m_cfg.contains("geometry")) restoreGeometry(m_cfg.value("geometry").toByteArray());

    auto *root = new QWidget; root->setObjectName("root");
    auto *h = new QHBoxLayout(root); h->setContentsMargins(0, 0, 0, 0); h->setSpacing(0);
    auto *side = new QWidget; side->setObjectName("side"); side->setAttribute(Qt::WA_StyledBackground); side->setFixedWidth(196);
    m_navBox = new QVBoxLayout(side); m_navBox->setContentsMargins(10, 14, 10, 12); m_navBox->setSpacing(2);
    auto *brand = new QLabel("<b style='font-size:15px'>Lakuen</b><br><span style='color:#a0a6b1'>System Monitor</span>"); brand->setContentsMargins(10, 0, 0, 10); m_navBox->addWidget(brand);
    m_nav = new QButtonGroup(this);
    h->addWidget(side);

    auto *main = new QVBoxLayout; main->setContentsMargins(20, 14, 14, 14); main->setSpacing(12);
    auto *bar = new QHBoxLayout; bar->setContentsMargins(0, 0, 6, 0);
    m_title = new QLabel; m_title->setObjectName("h1"); bar->addWidget(m_title); bar->addStretch();
    auto *span = new QComboBox; span->setAccessibleName(L("Time shown in charts", "Zeitraum der Diagramme"));
    for (int s : {60, 300, 900, 3600}) span->addItem(s < 120 ? L("last %1 seconds", "letzte %1 Sekunden").arg(s) : L("last %1 minutes", "letzte %1 Minuten").arg(s / 60), s);
    Graph::windowSeconds = demo ? 60 : m_cfg.value("span", 60).toInt(); span->setCurrentIndex(std::max(0, span->findData(Graph::windowSeconds)));
    connect(span, &QComboBox::currentIndexChanged, this, [this, span] { Graph::windowSeconds = span->currentData().toInt(); m_cfg.setValue("span", Graph::windowSeconds); m_stack->currentWidget()->update(); for (auto *g : m_stack->currentWidget()->findChildren<Graph *>()) g->update(); });
    bar->addWidget(span); main->addLayout(bar);

    m_banner = new QFrame; m_banner->setObjectName("banner"); auto *bh = new QHBoxLayout(m_banner); bh->setContentsMargins(14, 8, 8, 8);
    m_bannerText = new QLabel; m_bannerBtn = new QPushButton; m_bannerBtn->setObjectName("primary"); bh->addWidget(m_bannerText, 1); bh->addWidget(m_bannerBtn); m_banner->hide(); main->addWidget(m_banner);
    connect(m_bannerBtn, &QPushButton::clicked, this, [this] { if (st.upd->state() == Updater::Ready) restart(); else { show("settings"); st.upd->download(); } });
    connect(st.upd, &Updater::changed, this, &MainWindow::updateBanner);
    m_stack = new QStackedWidget; main->addWidget(m_stack, 1); h->addLayout(main, 1);
    setCentralWidget(root);

    add("home", L("Overview", "Übersicht"), "home", makeOverview(st));
    add("fps", L("Stutter", "Ruckler"), "fps", makeFps(st));
    add("cpu", L("Processor", "Prozessor"), "cpu", makeCpu(st));
    add("gpu", L("Graphics card", "Grafikkarte"), "gpu", makeGpu(st));
    add("ram", L("Memory", "Arbeitsspeicher"), "ram", makeRam(st));
    add("disk", L("Drives", "Laufwerke"), "disk", makeDisks(st));
    add("net", L("Network", "Netzwerk"), "net", makeNet(st));
    add("procs", L("Programs", "Programme"), "procs", makeProcs(st), false);
    add("sensors", L("Sensors", "Sensoren"), "temp", makeSensors(st), false);
    add("control", L("Control", "Steuerung"), "control", makeControl(st));
    add("rec", L("Recording", "Aufzeichnung"), "rec", makeRec(st), false);
    add("crash", L("Crashes", "Abstürze"), "crash", makeCrash(st));
    add("system", "System", "info", makeSystem(st));
    m_navBox->addStretch();
    add("settings", L("Settings", "Einstellungen"), "settings", makeSettings(st));
    show("home"); m_nav->buttons().first()->setFocus();

    if (!demo && QSystemTrayIcon::isSystemTrayAvailable()) {
        m_tray = new QSystemTrayIcon(QIcon(":/icon.svg"), this);
        auto *m = new QMenu(this);
        m->addAction(L("Open", "Öffnen"), this, [this] { bringUp(); });
        m->addAction(L("Quit", "Beenden"), this, [this] { m_quit = true; close(); QApplication::quit(); });
        m_tray->setContextMenu(m); m_tray->setToolTip(windowTitle()); m_tray->show();
        connect(m_tray, &QSystemTrayIcon::activated, this, [this](auto r) { if (r == QSystemTrayIcon::Trigger) { if (isVisible() && !isMinimized()) close(); else bringUp(); } });
    }

    m_sampler = new Sampler;
    m_sampler->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_sampler, &QObject::deleteLater);
    connect(m_sampler, &Sampler::sampled, this, &MainWindow::onSample);
    m_thread.start();
    if (!demo) {
        QMetaObject::invokeMethod(m_sampler, [this, ms = m_cfg.value("interval", 1000).toInt()] { m_sampler->start(std::clamp(ms, 250, 10000)); });
        QTimer::singleShot(2500, st.crash, &CrashWatch::start);
        auto look = [this] { if (m_cfg.value("update/check", true).toBool()) st.upd->check(m_cfg.value("update/install", true).toBool()); };
        QTimer::singleShot(4000, this, look);
        auto *t = new QTimer(this); connect(t, &QTimer::timeout, this, look); t->start(6 * 3600 * 1000);
        QTimer::singleShot(120000, this, [this] { if (st.upd->state() != Updater::Ready) Updater::cleanUp(); });
    }
}

MainWindow::~MainWindow()
{
    st.rec.stop();
    m_thread.quit(); m_thread.wait(3000);
}

void MainWindow::add(const QString &id, const QString &title, const QString &ic, Page *p, bool scroll)
{
    auto *b = new QPushButton(title); b->setObjectName("nav"); b->setCheckable(true); b->setIcon(icon(ic, QColor("#c3c8d1"), 18, 2)); b->setIconSize({18, 18});
    m_navBox->addWidget(b); m_nav->addButton(b);
    connect(b, &QPushButton::clicked, this, [this, id] { show(id); });
    connect(p, &Page::go, this, [this](const QString &x) { show(x); });
    connect(p, &Page::intervalChanged, this, [this](int ms) { QMetaObject::invokeMethod(m_sampler, [this, ms] { m_sampler->setInterval(ms); }); });
    connect(p, &Page::restart, this, &MainWindow::restart);
    QWidget *w = p;
    if (scroll) {
        auto *a = new QScrollArea; a->setWidgetResizable(true); a->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *in = new QWidget; auto *l = new QVBoxLayout(in); l->setContentsMargins(0, 0, 8, 0); l->addWidget(p); a->setWidget(in); w = a;
    }
    m_stack->addWidget(w); m_ids << id; m_titles << title; m_pages << p;
}

void MainWindow::show(const QString &id)
{
    const int i = m_ids.indexOf(id);
    if (i < 0) return;
    m_stack->setCurrentIndex(i); m_nav->buttons().at(i)->setChecked(true); m_title->setText(m_titles[i]);
    if (st.snap) m_pages[i]->refresh();
}

void MainWindow::onSample(Snap s)
{
    st.snap = s;
    st.hist.push(*s);
    if (s->hasProcs) { st.procs = s->procs; st.grouped = groupByName(st.procs); }
    for (const Sensor &x : s->sensors) st.sensorStats[x.id].add(x.value);
    const Proc *t = nullptr;
    for (const Proc &p : st.procs) if (ok(p.gpu) && (!t || p.gpu > t->gpu)) t = &p;
    const QString game = t && t->gpu > 5 ? t->name : s->frames.game;
    if (!m_demo) autoRecord();
    if (st.rec.active()) st.rec.add(*s, game);
    if (!m_demo && m_cfg.value("crash/box", true).toBool()) st.crash->box.add(*s, game);
    alerts();
    if (isVisible() && !isMinimized()) {
        Page *p = m_pages[m_stack->currentIndex()];
        p->refresh();
        for (auto *g : p->findChildren<Graph *>()) g->update();
    }
    if (m_tray) {
        const Gpu *g = s->gpu();
        m_tray->setToolTip(QString("CPU %1  %2\nGPU %3  %4\nRAM %5").arg(pct(s->cpu.usage), degC(s->cpu.temp), g ? pct(g->busy) : "-", g ? degC(g->tEdge) : "-", bytes(s->mem.total - s->mem.available)));
    }
}

void MainWindow::autoRecord()
{
    const Frames &f = st.snap->frames;
    if (ok(f.fps)) m_lastFrame = st.snap->ms;
    if (!st.rec.active()) {
        m_auto = false;
        if (!ok(f.fps) || !m_cfg.value("rec/auto", false).toBool() || !st.rec.start(*st.snap)) return;
        m_auto = true; visibility();
    } else if (m_auto && f.source.isEmpty() && st.snap->ms - m_lastFrame > 60000) { st.rec.stop(); m_auto = false; visibility(); }
}

void MainWindow::alerts()
{
    if (!m_tray || !m_cfg.value("alert/on", true).toBool()) return;
    const Gpu *g = st.snap->gpu();
    auto look = [this](const QString &key, const QString &what, double v, int def) {
        const int limit = m_cfg.value("alert/" + key, def).toInt();
        int &n = m_hotFor[key];
        n = ok(v) && v >= limit ? n + 1 : 0;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (n < 10 || now - m_alerted.value(key) < 600000) return;     // only lasting heat, at most every ten minutes
        m_alerted[key] = now;
        m_tray->showMessage(L("%1: %2", "%1: %2").arg(what, degC(v)), L("Your warning limit is %1 °C.", "Deine Warngrenze liegt bei %1 °C.").arg(limit), QSystemTrayIcon::Warning);
    };
    look("cpu", L("Processor is hot", "Prozessor ist heiß"), st.snap->cpu.temp, 90);
    if (g) { look("gpu", L("GPU hotspot is hot", "GPU-Hotspot ist heiß"), g->tJunction, 100); look("vram", L("Video memory is hot", "Grafikspeicher ist heiß"), g->tMem, 100); }
}

void MainWindow::updateBanner()
{
    const auto s = st.upd->state();
    m_banner->setVisible(s == Updater::Ready || s == Updater::Available);
    m_bannerText->setText(st.upd->message());
    m_bannerBtn->setText(s == Updater::Ready ? L("Restart now", "Jetzt neu starten") : L("Install update", "Update installieren"));
}

void MainWindow::bringUp() { QWidget::show(); if (isMinimized()) showNormal(); raise(); activateWindow(); }
void MainWindow::restart()
{
    if (beforeRestart) beforeRestart();
    const QString app = Updater::appImage();
    st.rec.stop(); m_cfg.sync();
    if (!QProcess::startDetached(app.isEmpty() ? QApplication::applicationFilePath() : app, {})) return;
    m_quit = true; QApplication::quit();
}
void MainWindow::closeEvent(QCloseEvent *e)
{
    if (!m_demo) m_cfg.setValue("geometry", saveGeometry());
    const bool keep = !m_quit && m_tray && (m_cfg.value("tray", false).toBool() || st.rec.active());
    if (keep) { hide(); e->ignore(); return; }
    e->accept(); QApplication::quit();
}
void MainWindow::visibility()
{
    // Nobody is looking: skip the program list, it is the most expensive part.
    const bool on = isVisible() && !isMinimized();
    QMetaObject::invokeMethod(m_sampler, [this, on] { m_sampler->setProcs(on || st.rec.active()); });
}
void MainWindow::changeEvent(QEvent *e) { QMainWindow::changeEvent(e); if (e->type() == QEvent::WindowStateChange && m_sampler) visibility(); }
void MainWindow::showEvent(QShowEvent *e) { QMainWindow::showEvent(e); if (m_sampler) visibility(); }
void MainWindow::hideEvent(QHideEvent *e) { QMainWindow::hideEvent(e); if (m_sampler) visibility(); }

void MainWindow::demoTick() { onSample(std::make_shared<Snapshot>(demoSnapshot(QDateTime::currentMSecsSinceEpoch()))); }

void MainWindow::screenshots(const QString &dir)
{
    QDir().mkpath(dir);
    if (m_demo) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (int i = 600; i >= 0; i--) onSample(std::make_shared<Snapshot>(demoSnapshot(now - i * 1000)));
    }
    resize(1280, 800); QWidget::show();
    for (const QString &id : std::as_const(m_ids)) {
        show(id);
        for (int k = 0; k < 5; k++) QApplication::processEvents(QEventLoop::AllEvents, 40);
        m_pages[m_ids.indexOf(id)]->refresh();
        QApplication::processEvents(QEventLoop::AllEvents, 40);
        grab().save(dir + "/" + id + ".png");
    }
}
