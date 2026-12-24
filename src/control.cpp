#include "control.h"
#include <QApplication>
#include <QFile>
#include <QHBoxLayout>
#include <QStandardPaths>

ControlPage::ControlPage()
{
    auto *v = new QVBoxLayout(this); v->setContentsMargins(0, 0, 0, 0); v->setSpacing(12);
    auto *hint = new QLabel(L("These settings change your system. Most of them last until the next restart. Settings SteamOS cannot change itself ask for your password.",
                              "Diese Einstellungen ändern dein System. Die meisten gelten bis zum nächsten Neustart. Was SteamOS nicht selbst umstellen kann, fragt nach deinem Passwort."));
    hint->setObjectName("dim"); hint->setWordWrap(true); v->addWidget(hint);

    auto *cpu = new Card(L("Processor", "Prozessor"));
    m_gov = addRow(cpu, L("Governor", "Takt-Regler (Governor)"), L("performance keeps the clock high, powersave lets it follow the load.", "performance hält den Takt hoch, powersave passt ihn an die Last an."), [this](const QString &x) { setGovernor(x); });
    m_epp = addRow(cpu, L("Energy preference", "Energie-Vorliebe (EPP)"), L("How eagerly the CPU clocks up.", "Wie schnell die CPU hochtaktet."), [this](const QString &x) { setEpp(x); });
    m_boost = addRow(cpu, "Boost", L("Off: cooler and quieter, but slower.", "Aus: kühler und leiser, aber langsamer."), [this](const QString &x) { setBoost(x); });
    m_sched = addRow(cpu, L("CPU scheduler", "CPU-Scheduler"), L("lavd is SteamOS' scheduler for games, none is the Linux default.", "lavd ist der SteamOS-Scheduler für Spiele, none der normale von Linux."),
                     [this](const QString &x) { run(m_ctl, {"set-cpu-scheduler", x}, "CPU-Scheduler: " + x); });
    v->addWidget(cpu);

    auto *gpu = new Card(L("Graphics card", "Grafikkarte"));
    m_gpu = addRow(gpu, L("Clock mode", "Takt-Modus"), L("auto is right for almost everyone. high keeps the clock up all the time.", "auto passt fast immer. high hält den Takt dauerhaft oben."), [this](const QString &x) { setGpu(x); });
    m_capRow = new QWidget;
    auto *h = new QHBoxLayout(m_capRow); h->setContentsMargins(0, 0, 0, 0); h->setSpacing(12);
    auto *lab = new QLabel(L("Power limit", "Powerlimit")); lab->setFixedWidth(190);
    m_cap = new QSlider(Qt::Horizontal); m_capText = new QLabel; m_capText->setFixedWidth(60); m_capNow = new QLabel; m_capNow->setObjectName("dim"); m_capNow->setMinimumWidth(210); m_cap->setMinimumHeight(26);
    m_capApply = new QPushButton(L("Apply", "Übernehmen"));
    h->addWidget(lab); h->addWidget(m_cap, 1); h->addWidget(m_capText); h->addWidget(m_capNow); h->addWidget(m_capApply);
    gpu->box->addWidget(m_capRow);
    connect(m_cap, &QSlider::valueChanged, this, [this](int w) { m_capText->setText(watt(w)); });
    connect(m_capApply, &QPushButton::clicked, this, [this] { setCap(m_cap->value()); });
    v->addWidget(gpu);

    auto *row = new QHBoxLayout;
    auto *b = new QPushButton(L("Back to the values from program start", "Zurück auf die Werte vom Programmstart"));
    connect(b, &QPushButton::clicked, this, &ControlPage::reset);
    m_status = new QLabel; m_status->setWordWrap(true);
    row->addWidget(b); row->addWidget(m_status, 1); v->addLayout(row); v->addStretch();

    connect(&m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        const QString what = m_what.isEmpty() ? QString() : m_what.takeFirst();
        if (code == 0 && st == QProcess::NormalExit) m_status->setText(L("Done: %1", "Erledigt: %1").arg(what));
        else {
            const QString err = QString::fromUtf8(m_proc.readAllStandardError()).trimmed().right(300);
            m_status->setText(L("Not changed: %1", "Nicht geändert: %1").arg(what) + "\n" + (code == 126 ? L("Cancelled.", "Abgebrochen.") : code == 127 ? L("No permission. Have you set a password for your user (passwd)?", "Keine Berechtigung. Hast du für deinen Benutzer ein Passwort gesetzt (passwd)?") : err));
        }
        next();
    });
    m_ctl = QStandardPaths::findExecutable("steamosctl");
    if (!m_ctl.isEmpty()) {
        auto *q = new QProcess(this);                    // which settings does this device offer?
        connect(q, &QProcess::finished, this, [this, q] {
            m_props = QString::fromUtf8(q->readAllStandardOutput()); q->deleteLater();
            auto val = [this](const QString &k) { for (const QString &l : m_props.split('\n')) if (l.contains("." + k + ":")) return l.mid(l.indexOf(": ") + 2).remove('"').trimmed(); return QString(); };
            QString av = val("AvailableCpuSchedulers"); av.remove('[').remove(']').remove(' ');
            fill(m_sched, av.split(',', Qt::SkipEmptyParts), val("CpuScheduler"));
        });
        q->start(m_ctl, {"get-all-properties"});
    }
    fill(m_sched, {}, {});
}

ControlPage::Row ControlPage::addRow(Card *card, const QString &label, const QString &help, std::function<void(const QString &)> apply)
{
    auto *h = new QHBoxLayout; h->setSpacing(12);
    auto *l = new QLabel(label); l->setFixedWidth(190);
    Row r; r.box = new QComboBox; r.box->setMinimumWidth(190); r.box->setAccessibleName(label);
    r.help = help; r.now = new QLabel(help); r.now->setObjectName("dim"); r.now->setWordWrap(true);
    r.apply = new QPushButton(L("Apply", "Übernehmen"));
    h->addWidget(l); h->addWidget(r.box); h->addWidget(r.now, 1); h->addWidget(r.apply);
    card->box->addLayout(h);
    connect(r.apply, &QPushButton::clicked, this, [box = r.box, apply] { if (!box->currentText().isEmpty()) apply(box->currentText()); });
    return r;
}
void ControlPage::fill(Row &r, const QStringList &values, const QString &current)
{
    r.box->clear(); r.box->addItems(values); r.box->setCurrentText(current); r.initial = current;
    r.box->setEnabled(!values.isEmpty()); r.apply->setEnabled(!values.isEmpty());
    r.now->setText(values.isEmpty() ? L("Not available on this device.", "Auf diesem Gerät nicht verfügbar.") : r.help);
}

void ControlPage::update(const Snapshot &s)
{
    const Gpu *g = s.gpu();
    if (g) m_g = *g;
    m_threads = s.cpu.threads;
    m_capNow->setText(L("now %1, standard %2", "jetzt %1, Standard %2").arg(watt(m_g.cap), watt(m_g.capDefault)));
    if (m_filled) return;
    m_filled = true;
    fill(m_gov, s.cpu.governors, s.cpu.governor);
    fill(m_epp, s.cpu.epps, s.cpu.epp);
    const QString on = L("on", "an"), off = L("off", "aus");
    fill(m_boost, s.cpu.boost.isEmpty() ? QStringList() : QStringList{on, off}, s.cpu.boost == "0" ? off : on);
    fill(m_gpu, m_g.driver == "amdgpu" && !m_g.perfLevel.isEmpty() ? QStringList{"auto", "low", "high"} : QStringList(), m_g.perfLevel);
    m_capInitial = m_g.cap;
    const bool cap = ok(m_g.cap) && ok(m_g.capMin) && m_g.capMax > m_g.capMin;
    m_capRow->setVisible(cap);
    if (cap) { m_cap->setRange(int(m_g.capMin), int(m_g.capMax)); m_cap->setValue(int(m_g.cap)); m_capText->setText(watt(m_cap->value())); }
}

void ControlPage::run(const QString &program, const QStringList &args, const QString &what)
{
    if (QApplication::arguments().contains("--demo")) { m_status->setText("Demo"); return; }
    m_queue.append({program, args}); m_what.append(what);
    if (m_proc.state() == QProcess::NotRunning) next();
}
void ControlPage::next()
{
    if (m_queue.isEmpty()) return;
    const auto c = m_queue.takeFirst();
    m_status->setText(L("Changing: %1 …", "Ändere: %1 …").arg(m_what.value(0)));
    m_proc.start(c.first, c.second);
}
void ControlPage::writeRoot(const QString &value, const QStringList &files, const QString &what)
{
    // Value and paths are passed as arguments, never pasted into the script.
    run("pkexec", QStringList{"/bin/sh", "-c", "v=\"$1\"; shift; for f in \"$@\"; do printf %s \"$v\" > \"$f\" || exit 1; done", "sh", value} + files, what);
}
static QStringList cpuFiles(int n, const char *f)
{
    QStringList l;
    for (int i = 0; i < n; i++) l << QString("/sys/devices/system/cpu/cpu%1/cpufreq/%2").arg(i).arg(f);
    return l;
}
void ControlPage::setGovernor(const QString &v)
{
    if (m_props.contains("CpuScalingGovernor:")) run(m_ctl, {"set-cpu-scaling-governor", v}, "Governor: " + v);
    else writeRoot(v, cpuFiles(m_threads, "scaling_governor"), "Governor: " + v);
}
void ControlPage::setEpp(const QString &v) { writeRoot(v, cpuFiles(m_threads, "energy_performance_preference"), "EPP: " + v); }
void ControlPage::setBoost(const QString &v)
{
    const bool on = v == L("on", "an");
    if (m_props.contains("CpuBoostState:")) run(m_ctl, {"set-cpu-boost-state", on ? "enabled" : "disabled"}, "Boost: " + v);
    else writeRoot(on ? "1" : "0", {"/sys/devices/system/cpu/cpufreq/boost"}, "Boost: " + v);
}
void ControlPage::setGpu(const QString &v)
{
    if (m_props.contains("GpuPerformanceLevel:")) run(m_ctl, {"set-gpu-performance-level", v}, "GPU: " + v);
    else writeRoot(v, {m_g.sysPath + "power_dpm_force_performance_level"}, "GPU: " + v);
}
void ControlPage::setCap(int w)
{
    w = std::clamp(w, int(m_g.capMin), int(m_g.capMax));
    writeRoot(QString::number(qint64(w) * 1000000), {m_g.hwmonPath + "power1_cap"}, L("Power limit: %1", "Powerlimit: %1").arg(watt(w)));
}
void ControlPage::reset()
{
    // Only touch what was changed in this window.
    auto back = [](Row &r, const QString &now, auto fn) { if (!r.initial.isEmpty() && r.initial != now) { fn(r.initial); r.box->setCurrentText(r.initial); } };
    auto rd = [](const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString(); };
    const QString c = "/sys/devices/system/cpu/";
    m_status->setText(L("Everything is already as it was at program start.", "Alles ist schon so wie beim Programmstart."));
    back(m_gov, rd(c + "cpu0/cpufreq/scaling_governor"), [this](const QString &x) { setGovernor(x); });
    back(m_epp, rd(c + "cpu0/cpufreq/energy_performance_preference"), [this](const QString &x) { setEpp(x); });
    if (!m_boost.initial.isEmpty() && m_boost.box->isEnabled())
        back(m_boost, rd(c + "cpufreq/boost") == "0" ? L("off", "aus") : L("on", "an"), [this](const QString &x) { setBoost(x); });
    if (m_sched.box->isEnabled()) back(m_sched, m_sched.box->currentText(), [this](const QString &x) { run(m_ctl, {"set-cpu-scheduler", x}, "CPU-Scheduler: " + x); });
    if (m_gpu.box->isEnabled()) back(m_gpu, rd(m_g.sysPath + "power_dpm_force_performance_level"), [this](const QString &x) { setGpu(x); });
    if (m_capRow->isVisible() && ok(m_capInitial) && std::abs(m_capInitial - m_g.cap) > 0.5) { m_cap->setValue(int(m_capInitial)); setCap(int(m_capInitial)); }
}
