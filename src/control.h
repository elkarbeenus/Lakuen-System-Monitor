#pragma once
#include "types.h"
#include "widgets.h"
#include <QComboBox>
#include <QProcess>
#include <QPushButton>
#include <QSlider>

// Changes system settings. Uses SteamOS' own steamosctl where it offers the setting, otherwise pkexec (asks for the password).
class ControlPage : public QWidget {
    Q_OBJECT
public:
    ControlPage();
    void update(const Snapshot &s);
private:
    struct Row { QComboBox *box; QPushButton *apply; QLabel *now; QString initial, current; };
    Row addRow(Card *card, const QString &label, const QString &help, std::function<void(const QString &)> apply);
    void fill(Row &r, const QStringList &values, const QString &current);
    void run(const QString &program, const QStringList &args, const QString &what);
    void writeRoot(const QString &value, const QStringList &files, const QString &what);
    void setGovernor(const QString &v);
    void setEpp(const QString &v);
    void setBoost(const QString &v);
    void setGpu(const QString &v);
    void setCap(int watts);
    void reset();
    bool m_filled = false;
    QString m_ctl, m_props;
    Row m_gov, m_epp, m_boost, m_sched, m_gpu;
    QSlider *m_cap; QLabel *m_capText, *m_capNow, *m_status; QPushButton *m_capApply; QWidget *m_capRow;
    double m_capInitial = NaN;
    Gpu m_g; int m_threads = 0;
    QProcess m_proc;
    QList<QPair<QString, QStringList>> m_queue; QStringList m_what;
    void next();
};
