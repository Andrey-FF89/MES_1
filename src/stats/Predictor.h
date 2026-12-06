#pragma once
#include <QVector>
#include "../common.h"
#include "../ml/ModelStore.h"
#include "../core/Forecaster.h"

struct TagForecast {
    int tagId = 0;
    QString tagName, algo;
    bool valid = false;
    double lastValue = 0.0;
    double predHorizon = 0.0;          // прогноз на конец горизонта (t_end + H)
    Forecaster::Trajectory traj;       // траектория + зона доверия
    qint64 etaMs = -1;                 // смещение от t_end до пересечения порога (-1 нет)
    double breachLevel = 0.0;          // какой порог будет пересечён
    double mae = 0.0, rmse = 0.0;      // метрики модели (для отчёта в UI)
};

class Predictor {
public:
    // Параллельный инференс по всем тегам (OpenMP): каждый поток считает свой тег.
    // nSteps — сколько шагов прогнозировать (0 => horizon модели).
    static QVector<TagForecast> run(const QVector<TagInfo> &tags,
                                    const QVector<Series> &series,
                                    const ModelStore &ms,
                                    const QString &algo,
                                    int nSteps = 0);
};
