#include "DeviationAnalyzer.h"
#include "../ml/ModelStore.h"
#include "../core/Forecaster.h"
#include <algorithm>
#include <cmath>
#include <omp.h>

// ---------------------------------------------------------------- статистики
QVector<DeviationStats> DeviationAnalyzer::analyzeShift(
    const QVector<TagInfo> &tags, const QVector<Series> &series)
{
    const int n = qMin(tags.size(), series.size());
    QVector<DeviationStats> out(n);
    omp_set_num_threads(std::min(n, omp_get_max_threads()));
    #pragma omp parallel for schedule(dynamic)
    for (int i = 0; i < n; ++i) {
        const TagInfo &t = tags[i];
        const Series &s = series[i];
        DeviationStats st;
        st.tagId = t.id; st.tagName = t.name; st.unit = t.unit;
        if (s.isEmpty()) { out[i] = st; continue; }

        // --- эпизоды выхода: подряд идущие точки вне [lo..hi]
        bool inEvent = false;
        double sum = 0.0;
        QVector<double> vals;
        vals.reserve(s.size());
        for (int idx = 0; idx < s.size(); ++idx) {
            const Point &p = s[idx];
            sum += p.v;
            vals.push_back(p.v);
            const bool bad = (p.v > t.hi || p.v < t.lo);
            if (bad) {
                st.nOutPoints++;
                // время «вне нормы»: интервал до след. точки (или от пред.),
                // устойчив к разрывам данных и пропускам
                const qint64 seg = (idx + 1 < s.size())
                                   ? (s[idx + 1].ms - p.ms)
                                   : ((idx > 0) ? (p.ms - s[idx - 1].ms) : 0);
                st.outMs += qBound<qint64>(qint64(0), seg, qint64(2 * 3600000));
                st.maxDevHi = std::max(st.maxDevHi, p.v - t.hi);
                st.maxDevLo = std::max(st.maxDevLo, t.lo - p.v);
                if (!inEvent) { st.events++; inEvent = true; }
            } else {
                inEvent = false;
            }
        }
        // --- медиана / перцентили
        std::sort(vals.begin(), vals.end());
        auto pct = [&vals](double q) {
            if (vals.isEmpty()) return 0.0;
            const double pos = q * (vals.size() - 1);
            const int i0 = int(pos);
            const int i1 = std::min(i0 + 1, int(vals.size()) - 1);
            return vals[i0] + (pos - i0) * (vals[i1] - vals[i0]);
        };
        st.median = pct(0.5);
        st.p5  = pct(0.05);
        st.p95 = pct(0.95);
        st.mean = sum / vals.size();
        out[i] = st;
    }
    return out;
}

// ---------------------------------------------------------------- прогноз
DeviationAnalyzer::Forecast DeviationAnalyzer::forecastNext(
    const Series &s, const LagModel &m)
{
    Forecast f;
    if (s.size() < m.lags || m.w.size() != m.lags) return f;
    // каноническое окно — последние m.lags точек в хронологическом порядке
    // Series хранит Point{ms,v}; нужен массив значений:
    static thread_local QVector<double> tmp;
    tmp.resize(m.lags);
    for (int j = 0; j < m.lags; ++j) tmp[j] = s[s.size() - m.lags + j].v;
    f.y = m.predict(tmp.constData());
    f.lo = f.y - 1.96 * m.sigmaResid;
    f.hi = f.y + 1.96 * m.sigmaResid;
    f.valid = true;
    return f;
}

qint64 DeviationAnalyzer::breachEta(const Series &s, const LagModel &m,
                                    double lo, double hi, int maxSteps)
{
    // Делегируем каноническому Forecaster (та же логика, что и в UI/бэктесте).
    const Forecaster::Trajectory tr = Forecaster::trajectory(s, m, qMax(1, maxSteps));
    return Forecaster::breachOffsetMs(tr, lo, hi, /*useBand=*/false);
}
