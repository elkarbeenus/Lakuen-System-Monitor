#include "i18n.h"
bool g_german = false;

static QString dash() { return QString::fromUtf8("–"); }
QLocale uiLocale() { return g_german ? QLocale(QLocale::German, QLocale::Germany) : QLocale(QLocale::English, QLocale::UnitedStates); }
QString num(double v, int d) { return ok(v) ? uiLocale().toString(v, 'f', d) : dash(); }
QString pct(double v, int d) { return ok(v) ? num(v, d) + " %" : dash(); }
QString degC(double v) { return ok(v) ? num(v) + QString::fromUtf8(" °C") : dash(); }
QString mhz(double v) { return !ok(v) ? dash() : v >= 1000 ? num(v / 1000, 2) + " GHz" : num(v) + " MHz"; }
QString watt(double v) { return ok(v) ? num(v) + " W" : dash(); }
QString bytes(double v)
{
    if (!ok(v)) return dash();
    const double k = 1024;
    if (v >= k * k * k * k) return num(v / (k * k * k * k), 2) + " TiB";
    if (v >= k * k * k) return num(v / (k * k * k), 1) + " GiB";
    if (v >= k * k) return num(v / (k * k)) + " MiB";
    return num(v / k) + " KiB";
}
QString rate(double v)
{
    if (!ok(v)) return dash();
    if (v >= 1e9) return num(v / 1e9, 2) + " GB/s";
    if (v >= 1e6) return num(v / 1e6, 1) + " MB/s";
    return num(v / 1e3) + " kB/s";
}
QString bits(double v)
{
    if (!ok(v)) return dash();
    v *= 8;
    if (v >= 1e9) return num(v / 1e9, 2) + " Gbit/s";
    if (v >= 1e6) return num(v / 1e6, 1) + " Mbit/s";
    return num(v / 1e3) + " kbit/s";
}
QString duration(qint64 s)
{
    const qint64 d = s / 86400, h = s / 3600 % 24, m = s / 60 % 60;
    if (d) return QString("%1 d %2 h %3 min").arg(d).arg(h).arg(m);
    if (h) return QString("%1 h %2 min").arg(h).arg(m);
    return QString("%1 min %2 s").arg(m).arg(s % 60);
}
