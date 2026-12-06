#pragma once
#include <QVector>
#include <QtGlobal>
#include "../ml/ModelStore.h"

// Единая (каноническая) реализация рекурсивного многошагового прогноза.
// Используется и UI, и бэктестом — так расхождения исключены by design.
class Forecaster {
public:
    struct Trajectory {
        bool valid = false;
        int hSteps = 0;              // шагов в горизонте прогноза (horizonMin / stepMin)
        qint64 stepMs = 60000;       // шаг ряда
        QVector<double> y;           // y[k] — прогноз значения в момент t_end + (k+1)*step
        QVector<double> upper, lower;// 95%-зона доверия (накопленная σ для k-го шага)
        qint64 lastActualMs = 0;     // время последней фактической точки
    };

    // Рекурсивный прогноз на nSteps шагов от конца ряда.
    static Trajectory trajectory(const Series &s, const LagModel &m, int nSteps);

    // Смещение (мс) от t_end до момента, когда траектория впервые пересекает
    // [lo..hi]; -1 если пересечения нет. Если useBand=true — срабатывание по
    // границе зоны доверия (более раннее предупреждение).
    static qint64 breachOffsetMs(const Trajectory &tr, double lo, double hi,
                                 bool useBand = true);

    // Накопленная неопределённость k-го шага рекурсии:
    //   σ_k² = Σ_{j=0}^{k-1} (Σ_{i=j+1..k} w_i)² · σ_resid²
    static QVector<double> cumulativeSigma(const LagModel &m, int nSteps);
};
