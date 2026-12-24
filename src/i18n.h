#pragma once
#include <QString>
#include <QLocale>
#include <cmath>
#include <limits>

// Two languages, side by side at the place of use: L("English", "Deutsch").
extern bool g_german;
inline QString L(const char *en, const char *de) { return QString::fromUtf8(g_german ? de : en); }

constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
inline bool ok(double v) { return std::isfinite(v); }

QLocale uiLocale();
QString num(double v, int decimals = 0);              // "–" when unknown
QString pct(double v, int decimals = 0);
QString degC(double v);
QString mhz(double v);
QString watt(double v);
QString bytes(double v);                              // GiB / MiB
QString rate(double bytesPerSec);                     // MB/s
QString bits(double bytesPerSec);                     // Mbit/s
QString duration(qint64 seconds);
