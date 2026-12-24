#pragma once
#include "types.h"
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

// Reads /proc and /sys. No root, no external programs, no GPU API.
class Reader {
public:
    Reader();
    Snapshot sample(bool withProcs);
    static QVector<Module> parseDmi(const QByteArray &udev);
    static int ratedSpeed(const QString &part);

private:
    struct Ticks { quint64 total = 0, idle = 0, user = 0, sys = 0, io = 0; };
    struct DiskPrev { quint64 rd = 0, wr = 0, ms = 0; };
    struct NetPrev { quint64 rx = 0, tx = 0; };
    struct ProcPrev {
        quint64 start = 0, ticks = 0, rd = 0, wr = 0, gpuNs = 0;
        QByteArray comm;
        QString name, cmd, user;
        bool kernel = false, mine = false, seen = false, hasGpu = false;
        int age = 0;
        QVector<int> drmFds;
    };
    struct HwFile { QByteArray path; Sensor s; double scale; };

    void cpu(Snapshot &, double dt);
    void gpus(Snapshot &);
    void memory(Snapshot &, double dt);
    void disks(Snapshot &, double dt);
    void nets(Snapshot &, double dt);
    void sensors(Snapshot &);
    void battery(Snapshot &);
    void procs(Snapshot &);
    void scanHwmon();
    void readStatic();
    static Ticks parseTicks(const QList<QByteArray> &f);

    Cpu m_cpuStatic;
    QVector<int> m_coreIds;
    QVector<Module> m_modules;
    int m_channels = 0;
    QVector<Gpu> m_gpuStatic;
    QVector<HwFile> m_hw;
    QHash<QString, QByteArray> m_diskTemp;
    Ticks m_prevCpu;
    QVector<Ticks> m_prevCore;
    quint64 m_prevCtx = 0, m_prevIrq = 0, m_prevSwIn = 0, m_prevSwOut = 0;
    QHash<QString, DiskPrev> m_prevDisk;
    QHash<QString, NetPrev> m_prevNet;
    QHash<int, ProcPrev> m_prevProc;
    QHash<uint, QString> m_users;
    QVector<Volume> m_volumes;
    QHash<QString, QString> m_ips;
    QElapsedTimer m_clock, m_procClock;
    int m_n = 0;
    bool m_first = true, m_firstProc = true;
};

Snapshot demoSnapshot(qint64 ms);      // invented data for screenshots

class Sampler : public QObject {
    Q_OBJECT
public:
public slots:
    void start(int intervalMs);
    void setInterval(int ms);
    void setProcs(bool on) { m_procs = on; }
signals:
    void sampled(Snap s);
private:
    void tick();
    std::unique_ptr<Reader> m_reader;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_lastProcs;
    bool m_procs = true;
};
