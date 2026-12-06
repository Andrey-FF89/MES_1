#include "DeviationAnalyzer.h"
#include "../ml/ModelStore.h"
#include <algorithm>
#include <cmath>
#include <omp.h>

QVector<DeviationStats> DeviationAnalyzer::analyzeShift(
    const QVector<TagInfo> &tags, const QVector<Series> &series)
{
    const int n = tags.size();
    QVector<DeviationStats> out(n);
    omp_set_num_threads(std::min(n, omp_get_max_threads()));
    #pragma omp parallel for schedule(dynamic)
    for (int i = 0; i < n; ++i) {
        const TagInfo &t = tags[i];
        const Series &s = series[i];
        DeviationStats st;
        st.tagId = t.id; st.tagName = t.name; st.unit = t.unit;
        if (s.isEmpty()) { out[i] = st; continue; }

        bool inEvent = false;
        double sum = 0.0;
        QVector<double> vals;
        vals.reserve(s.size());
        for (const Point &p : s) {
            sum += p.v;
            vals.push_back(p.v);
            const bool bad = (p.v > t.hi || p.v < t.lo);
            if (bad) {
                st.nOutPoints++;
                st.maxDevHi = std::max(st.maxDevHi, p.v - t.hi);
                st.maxDevLo = std::max(st.maxDevLo, t.lo - p.v);
                if (!inEvent) { st.events++; inEvent = true; }
                if (&p != s.data() + s.size() - 1)
                    ; // время считаем ниже по интервалам
            } else {
                inEvent = false;
            }
        }
        // суммарное время вне нормы: интервал между соседними точками
        const qint64 dt = (s.size() > 1) ? (s[1].ms - s[0].ms) : 0;
        for (int k = 0; k < s.size(); ++k) {
            if (s[k].v > t.hi || s[k].v < t.lo) st.outMs += dt;
        }
        std::sort(vals.begin(), vals.end());
        st.median = vals[vals.size() / 2];
        st.p5  = vals[qBound(0, int(vals.size() * 0.05), vals.size() - 1)];
        st.p95 = vals[qBound(0, int(vals.size() * 0.95), vals.size() - 1)];
        st.mean = sum / s.size();
        out[i] = st;
    }
    return out;
}

DeviationAnalyzer::Forecast DeviationAnalyzer::forecastNext(
    const Series &s, const LagModel &m)
{
    Forecast f;
    if (s.size() < m.lags) return f;
    QVector<double> win(m.lags);
    const int n = s.size();
    for (int j = 0; j < m.lags; ++j) win[j] = s[n - m.lags + j].v;
    f.y = m.predict(win.data());
    f.lo = f.y - 1.96 * m.sigmaResid;
    f.hi = f.y + 1.96 * m.sigmaResid;
    f.valid = true;
    return f;
}

qint64 DeviationAnalyzer::breachEta(const Series &s, const LagModel &m,
                                    double lo, double hi, int maxSteps)
{
    if (s.size() < m.lags) return -1;
    QVector<double> buf(s.size());
    for (int i = 0; i < s.size(); ++i) buf[i] = s[i].v;
    const qint64 stepMs = (s.size() > 1) ? (s[1].ms - s[0].ms) : 60000;
    const int h = qMax(1, int(round(m.horizonMin * 60000.0 / stepMs)));
    // скользящий прогноз: для каждого «будущего» момента tau прогнозируем
    // значение через h шагов от текущего окна
    for (int k = 0; k < maxSteps; ++k) {
        const int endIdx = buf.size() - 1 + k;   // конец текущего окна
        if (endIdx - m.lags + 1 < 0) break;      // не хватает истории
        double pred = m.b;
        for (int j = 0; j < m.lags; ++j)
            pred += m.w[j] * buf[endIdx - m.lags + 1 + j];
        // момент, к которому относится прогноз
        const qint64 targetOff = (k + h) * stepMs;
        if (pred > hi || pred < lo) return targetOff;
        buf.push_back(pred);                     // рекурсивная подстановка
    }
    return -1;
}
