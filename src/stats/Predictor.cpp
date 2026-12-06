#include "Predictor.h"
#include <omp.h>
#include <algorithm>

QVector<TagForecast> Predictor::run(const QVector<TagInfo> &tags,
                                    const QVector<Series> &series,
                                    const ModelStore &ms,
                                    const QString &algo,
                                    int nSteps)
{
    const int n = qMin(tags.size(), series.size());
    QVector<TagForecast> out(n);
    omp_set_num_threads(std::min(n, omp_get_max_threads()));
    #pragma omp parallel for schedule(dynamic)
    for (int i = 0; i < n; ++i) {
        const TagInfo &t = tags[i];
        const Series &s = series[i];
        TagForecast f;
        f.tagId = t.id; f.tagName = t.name;
        if (s.isEmpty()) { out[i] = f; continue; }
        f.lastValue = s.last().v;

        const auto models = ms.forTag(t.id);
        const LagModel *m = nullptr;
        for (const LagModel *c : models)
            if (c->algo == algo) { m = c; break; }
        if (!m || s.size() < m->lags) { out[i] = f; continue; }

        f.algo = m->algo; f.mae = m->mae; f.rmse = m->rmse;
        const qint64 stepMs = (s.size() > 1) ? (s[1].ms - s[0].ms) : 60000;
        const int h = qMax(1, int(std::lround(m->horizonMin * 60000.0 / stepMs)));
        const int steps = (nSteps > 0) ? nSteps : h;

        f.traj = Forecaster::trajectory(s, *m, steps);
        f.valid = f.traj.valid;
        if (!f.valid) { out[i] = f; continue; }
        f.predHorizon = f.traj.y[qMin(h - 1, f.traj.y.size() - 1)];

        // пересечение порога прогнозом (только сама линия, без зоны) — для ETA-предупреждения
        const qint64 off = Forecaster::breachOffsetMs(f.traj, t.lo, t.hi, false);
        if (off >= 0) {
            f.etaMs = off;
            const int k = int(off / f.traj.stepMs) - 1;
            f.breachLevel = (f.traj.y[qBound(0, k, f.traj.y.size() - 1)] > t.hi) ? t.hi : t.lo;
        }
        out[i] = f;
    }
    return out;
}
