#pragma once
#include "history.h"
#include <QFile>
#include <QJsonObject>
#include <QObject>
#include <optional>

struct Event {
    enum Kind { Gpu, Hardware, Drive, Kernel, OutOfMemory, PowerLoss, Program };
    qint64 ms = 0; Kind kind = Program; QString program, signal; QStringList text; int count = 1;
    QJsonObject before;                                   // last readings before it happened
    QString title() const, advice() const;
    bool severe() const { return kind == Gpu || kind == Hardware || kind == Drive || kind == Kernel || kind == PowerLoss; }
    QJsonObject json() const; static Event from(const QJsonObject &o);
};

// The last readings, written to disk every few seconds so that they survive a hard crash.
class BlackBox {
public:
    explicit BlackBox(const QString &dir) : m_dir(dir) {}
    void add(const Snapshot &s, const QString &program);
    QJsonObject before(qint64 ms) const;                  // at most one minute old, else empty
    static constexpr qint64 Limit = 1 << 20;
private:
    QString m_dir; QFile m_f; qint64 m_last = 0; int m_n = 0;
};

// Collects crashes from the system journal. The journal on SteamOS is small and forgets within hours, so the finds are kept in an own file.
class CrashWatch : public QObject {
    Q_OBJECT
public:
    explicit CrashWatch(const QString &dir = folder(), QObject *parent = nullptr);
    static QString folder();
    static std::optional<Event> parse(const QJsonObject &journalEntry);
    static bool cleanEnd(const QByteArray &lastLines);    // did the last boot end with a shutdown?
    void load();                                          // what was collected earlier
    void start();                                         // look now and every two minutes
    void take(const QByteArray &journalJson);
    void takeLastBoot(const QByteArray &journalJson);
    void add(const Event &e);
    void forget();
    void demo();
    const QVector<Event> &events() const { return m_events; }   // oldest first
    QVector<Insight> verdict(int days) const;
    QString error() const { return m_error; }
    BlackBox box;
signals:
    void changed();
    void severe(const Event &e);
private:
    void look();
    void lastBoot();
    void save() const;
    QString m_dir, m_error; QVector<Event> m_events; qint64 m_us = 0; QString m_boot; bool m_busy = false, m_live = false;
};
