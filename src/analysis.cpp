#include "analysis.h"
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

static QList<QByteArray> cells(const QByteArray &l)
{
    if (!l.contains('"')) return l.split(',');
    QList<QByteArray> out; QByteArray cur; bool q = false;
    for (int i = 0; i < l.size(); i++) {
        const char c = l[i];
        if (c == '"') { if (q && i + 1 < l.size() && l[i + 1] == '"') { cur += c; i++; } else q = !q; }
        else if (c == ',' && !q) { out << cur; cur.clear(); }
        else cur += c;
    }
    return out << cur;
}

bool loadRun(const QString &path, Run &out)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const auto head = cells(f.readLine().trimmed());
    if (head.value(0) != "time") return false;
    QVector<QPair<int, QString>> use;                     // single cores and devices are not needed here
    for (int i = 2; i < head.size(); i++) {
        const QString k = QString::fromUtf8(head[i]);
        if (!k.startsWith("cpu.core") && k.count('.') < 3) use.append({i, k});
    }
    QVector<qint64> t; QHash<QString, QVector<float>> v;
    QVector<QVector<float>> cols(use.size());
    while (!f.atEnd()) {
        const auto c = cells(f.readLine().trimmed());
        if (c.size() != head.size()) continue;            // cut off when the PC went down
        const QDateTime d = QDateTime::fromString(QString::fromLatin1(c[0]), Qt::ISODateWithMs);
        if (!d.isValid()) continue;
        t.append(d.toMSecsSinceEpoch());
        for (int i = 0; i < use.size(); i++) { bool good = false; const float x = c[use[i].first].toFloat(&good); cols[i].append(good ? x : float(NaN)); }
    }
    for (int i = 0; i < use.size(); i++) v.insert(use[i].second, cols[i]);
    out.name = QFileInfo(path).completeBaseName();
    out.h.assign(t, v);
    return t.size() > 1;
}

Range rangeOf(const History &h, const QString &key)
{
    Range r; const auto *v = h.series(key); double sum = 0; int n = 0;
    if (v) for (float x : *v) if (ok(x)) { r.min = n ? std::min(r.min, double(x)) : x; r.max = n ? std::max(r.max, double(x)) : x; sum += x; n++; }
    if (n) r.avg = sum / n;
    return r;
}
QString mainGpu(const History &h)
{
    QString best; double most = -1;
    for (int i = 0; i < 8; i++) {
        const QString p = QString("card%1.").arg(i);
        if (!h.series(p + "usage")) continue;
        const Range r = rangeOf(h, p + "vram"); const double m = ok(r.max) ? r.max : 0;
        if (m > most) { most = m; best = p; }
    }
    return best;
}

static double median(QVector<double> v)
{
    if (v.isEmpty()) return NaN;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

RunReport examine(const History &h)
{
    RunReport r;
    const auto *fps = h.series("frames.fps"); const auto *worst = h.series("frames.worst");
    const auto &t = h.times();
    if (!fps) return r;
    QVector<int> at;                                      // only moments with a known frame rate
    for (int i = 0; i < fps->size(); i++) if (ok((*fps)[i])) at.append(i);
    if (at.size() < 5) return r;
    QVector<double> sorted; double sum = 0, ms = 0;
    for (int k = 0; k < at.size(); k++) { const double f = (*fps)[at[k]]; sorted.append(f); sum += f; if (k) { const qint64 gap = t[at[k]] - t[at[k - 1]]; ms += gap > 12000 ? 1000 : gap; } }
    std::sort(sorted.begin(), sorted.end());
    const int n = std::max(1, int(sorted.size() / 100));
    double l = 0; for (int i = 0; i < n; i++) l += sorted[i];
    r.minutes = ms / 60000; r.avg = sum / at.size(); r.low = l / n; r.min = sorted.first(); r.worst = rangeOf(h, "frames.worst").max;

    const QString g = mainGpu(h);
    auto look = [&](const QString &key, int a, int b, double &avg, double &peak) {
        const auto *v = h.series(key); avg = peak = NaN; double s = 0; int c = 0;
        if (v) for (int i = a; i <= b; i++) if (ok((*v)[i])) { s += (*v)[i]; c++; peak = ok(peak) ? std::max(peak, double((*v)[i])) : (*v)[i]; }
        if (c) avg = s / c;
    };
    auto usual = [&](const QString &key, int from, int to) {
        const auto *v = h.series(key); QVector<double> w;
        if (v) for (int i = from; i <= to; i++) if (ok((*v)[i])) w.append((*v)[i]);
        return median(w);
    };
    int last = -100000;
    for (int k = 0; k < at.size(); k++) {
        const int i = at[k];
        QVector<double> around;
        for (int j = std::max(0, k - 30); j <= std::min(int(at.size()) - 1, k + 30); j++) around.append((*fps)[at[j]]);
        const double u = median(around), f = (*fps)[i], w = worst && ok((*worst)[i]) ? (*worst)[i] : NaN;
        if (!(f < u * 0.7 || (ok(w) && w >= 50 && w > 3000 / u))) continue;
        if (!r.dips.isEmpty() && t[i] - t[last] <= 3500) {
            Dip &d = r.dips.last(); d.seconds = (t[i] - d.ms) / 1000.0 + 1; d.fps = std::min(d.fps, f); if (ok(w)) d.worst = ok(d.worst) ? std::max(d.worst, w) : w;
        } else r.dips.append(Dip{t[i], 1, f, u, w, {}});
        last = i;
    }
    for (Dip &d : r.dips) {
        auto index = [&](qint64 x) { return std::clamp(int(std::lower_bound(t.begin(), t.end(), x) - t.begin()), 0, int(t.size()) - 1); };
        const int a = index(d.ms - 2000), b = index(d.ms + qint64(d.seconds * 1000)), a0 = index(d.ms - 60000), b0 = index(d.ms + 60000);
        double avg, peak, gpu, x;
        look(g + "usage", a, b, gpu, x);
        look(g + "vram.pct", a, b, avg, peak);
        if (peak >= 95) d.causes << L("video memory full (%1)", "Grafikspeicher voll (%1)").arg(pct(peak));
        look("swap.rate", a, b, avg, peak);
        if (peak > 20e6) d.causes << L("memory being swapped (%1)", "Speicher wird ausgelagert (%1)").arg(rate(peak));
        look("disk.read", a, b, avg, peak);
        if (peak > 50e6 && !(peak < usual("disk.read", a0, b0) * 2.5)) d.causes << L("loading from the drive (%1)", "Nachladen vom Laufwerk (%1)").arg(rate(peak));
        look(g + "sclk", a, b, avg, peak);
        if (gpu >= 80 && avg < usual(g + "sclk", a0, b0) * 0.75) d.causes << L("GPU clocked down to %1", "GPU taktet auf %1 herunter").arg(mhz(avg));
        look(g + "junction", a, b, avg, peak);
        if (peak >= 105) d.causes << L("GPU hotspot at %1", "GPU-Hotspot bei %1").arg(degC(peak));
        look("cpu.temp", a, b, avg, peak);
        if (peak >= 93) d.causes << L("processor at %1", "Prozessor bei %1").arg(degC(peak));
        look("cpu.topcore", a, b, avg, peak);
        if (gpu >= 95) d.causes << L("GPU fully used", "GPU voll ausgelastet");
        else if (peak >= 95 && gpu < 90) d.causes << L("one CPU core at its limit, GPU waits (%1)", "ein CPU-Kern am Limit, GPU wartet (%1)").arg(pct(gpu));
    }
    return r;
}

void overlay(const History &a, const History &b, const QString &key, History &out)
{
    QVector<qint64> t; QHash<QString, QVector<float>> v;
    qint64 len = 0;
    for (const History *h : {&a, &b}) if (!h->times().isEmpty()) len = std::max(len, h->times().last() - h->times().first());
    for (qint64 x = 0; x <= len; x += 1000) t.append(x);
    for (auto [h, name] : {std::pair{&a, "a"}, std::pair{&b, "b"}}) {
        auto &o = v[name]; o.fill(float(NaN), t.size());
        const auto *s = h->series(key); const auto &ht = h->times();
        if (!s) continue;
        for (int i = 0; i < ht.size(); i++) if (ok((*s)[i])) o[int((ht[i] - ht[0]) / 1000)] = (*s)[i];
        for (int i = 1, seen = 0; i < o.size(); i++) {    // holes from rounding or a slow interval; longer gaps stay
            if (!ok(o[i])) continue;
            if (ok(o[seen]) && i - seen <= 12) for (int k = seen + 1; k < i; k++) o[k] = o[seen];
            seen = i;
        }
    }
    out.assign(t, v);
}
