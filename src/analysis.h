#pragma once
#include "history.h"

// One moment in which the frame rate broke in, and what else was going on then.
struct Dip { qint64 ms = 0; double seconds = 0, fps = NaN, usual = NaN, worst = NaN; QStringList causes; };
struct RunReport { double minutes = 0, avg = NaN, low = NaN, min = NaN, worst = NaN; QVector<Dip> dips; double dipsPerHour() const { return minutes > 1 ? dips.size() * 60 / minutes : NaN; } };

struct Run { QString name; History h; };
bool loadRun(const QString &csv, Run &out);
RunReport examine(const History &h);
struct Range { double min = NaN, avg = NaN, max = NaN; };
Range rangeOf(const History &h, const QString &key);
QString mainGpu(const History &h);                       // "card0." or empty
void overlay(const History &a, const History &b, const QString &key, History &out);   // series "a" and "b" over the same elapsed time
