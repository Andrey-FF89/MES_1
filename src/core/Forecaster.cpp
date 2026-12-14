#include "Forecaster.h"
#include <cmath>

// Окно признаков: последние m.lags значений buf[0..end] включительно,
// в хронологическом порядке. Требует end >= lags-1.
static inline double predictAt(const QVector<double> &buf, int end, const LagModel &m)
{
    if (end - m.lags + 1 < 0) return qQNaN();
    return m.predict(buf.constData() + (end - m.lags + 1));
}

Forecaster::Trajectory Forecaster::trajectory(const Series &s, const LagModel &m,
                                              int nSteps)
{
    Trajectory tr;
    if (s.size() < m.lags || nSteps <= 0) return tr;
    tr.stepMs = (s.size() > 1) ? (s[1].ms - s[0].ms) : 60000;
    if (tr.stepMs <= 0) tr.stepMs = 60000;
    tr.lastActualMs = s.last().ms;
    tr.hSteps = qMax(1, int(std::lround(m.horizonMin * 60000.0 / tr.stepMs)));

    QVector<double> buf;
    buf.reserve(s.size() + nSteps);
    for (const Point &p : s) buf.push_back(p.v);

    const QVector<double> sig = cumulativeSigma(m, nSteps);
    tr.y.reserve(nSteps);
    for (int k = 0; k < nSteps; ++k) {
        const double pred = predictAt(buf, buf.size() - 1, m);
        if (std::isnan(pred)) break;
        tr.y.push_back(pred);
        tr.upper.push_back(pred + 1.96 * sig[k]);
        tr.lower.push_back(pred - 1.96 * sig[k]);
        buf.push_back(pred);           // рекурсивная подстановка прогноза
    }
    tr.valid = !tr.y.isEmpty();
    return tr;
}

qint64 Forecaster::breachOffsetMs(const Trajectory &tr, double lo, double hi, bool useBand)
{
    if (!tr.valid) return -1;
    for (int k = 0; k < tr.y.size(); ++k) {
        bool hit = (tr.y[k] > hi || tr.y[k] < lo);
        if (!hit && useBand)
            hit = (tr.upper[k] > hi || tr.lower[k] < lo);   // зона доверия задела порог
        if (hit) return qint64(k + 1) * tr.stepMs;
    }
    return -1;
}

QVector<double> Forecaster::cumulativeSigma(const LagModel &m, int nSteps)
{
    // Импульсный отклик рекурсии x_{t+1} = b + Σ_j w_j x_{t-j}:
    // h_1 = w_L (вес при самом свежем лаге), h_k = Σ_{j=1..min(L,k)} w_{L-j+1}·h_{k-j}.
    // Дисперсия k-шагового прогноза = σ_resid² · Σ_{i=1..k} h_i².
    QVector<double> out(qMax(0, nSteps), m.sigmaResid);
    if (nSteps <= 0 || m.w.size() != m.lags || m.lags <= 0) return out;

    QVector<double> h(nSteps + 1, 0.0);   // h[0]=0
    const int L = m.lags;
    double var = 0.0;
    for (int k = 1; k <= nSteps; ++k) {
        double v = (k <= L) ? m.w[L - k] : 0.0;
        for (int j = 1; j <= qMin(L, k - 1); ++j)
            v += m.w[L - j] * h[k - j];
        h[k] = v;
        var += h[k] * h[k];
        out[k - 1] = m.sigmaResid * std::sqrt(var);
    }
    return out;
}
