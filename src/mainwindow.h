#pragma once
#include "control.h"
#include "events.h"
#include "recorder.h"
#include "sampler.h"
#include "updater.h"
#include <QButtonGroup>
#include <QMainWindow>
#include <QSettings>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QThread>

struct State {                                           // what every page may read
    Snap snap;
    History hist;
    QVector<Proc> procs, grouped;
    QMap<QString, Recorder::Stat> sensorStats;
    Recorder rec;
    QSettings *cfg = nullptr;
    Updater *upd = nullptr;
    CrashWatch *crash = nullptr;
    bool demo = false;
};

class Page : public QWidget {
    Q_OBJECT
public:
    explicit Page(State &s) : st(s) {}
    virtual void refresh() = 0;
signals:
    void go(const QString &page);
    void intervalChanged(int ms);
    void restart();
protected:
    State &st;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(bool demo);
    ~MainWindow() override;
    using QWidget::show;
    void show(const QString &page);
    void screenshots(const QString &dir);
    void bringUp();
    void restart();
    void demoTick();
    std::function<void()> beforeRestart;
protected:
    void closeEvent(QCloseEvent *) override;
    void changeEvent(QEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
private:
    void add(const QString &id, const QString &title, const QString &ic, Page *p, bool scroll = true);
    void onSample(Snap s);
    void alerts();
    void autoRecord();
    void updateBanner();
    void visibility();
    State st;
    QSettings m_cfg;
    QThread m_thread;
    Sampler *m_sampler = nullptr;
    QStackedWidget *m_stack;
    QButtonGroup *m_nav;
    QVBoxLayout *m_navBox;
    QLabel *m_title;
    QStringList m_ids, m_titles;
    QVector<Page *> m_pages;
    QFrame *m_banner; QLabel *m_bannerText; QPushButton *m_bannerBtn;
    QSystemTrayIcon *m_tray = nullptr;
    QHash<QString, qint64> m_alerted; QHash<QString, int> m_hotFor;
    qint64 m_lastFrame = 0;
    bool m_demo, m_quit = false, m_auto = false;
};

Page *makeOverview(State &); Page *makeCpu(State &); Page *makeGpu(State &); Page *makeRam(State &);
Page *makeDisks(State &); Page *makeNet(State &); Page *makeProcs(State &); Page *makeSensors(State &);
Page *makeControl(State &); Page *makeRec(State &); Page *makeSystem(State &); Page *makeSettings(State &);
Page *makeFps(State &); Page *makeCrash(State &);
