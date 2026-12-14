#pragma once
#include <QtGlobal>
#include "../common.h"

struct DeviationStats {          // сводка по одному тегу за смену/интервал
    int tagId = 0;
    QString tagName, unit;
    int events = 0;               // количество выходов за границу (эпизодов)
    double maxDevHi = 0.0;        // макс. отклонение выше hi
    double maxDevLo = 0.0;        // макс. отклонение ниже lo (по модулю)
    qint64 outMs = 0;             // суммарное время вне нормы
    int nOutPoints = 0;
    double mean = 0.0, median = 0.0, p5 = 0.0, p95 = 0.0; // доп. статистики
};

class DeviationAnalyzer {
public:
    // Сводка по нескольким тегам — OpenMP: каждый поток считает свой тег.
    static QVector<DeviationStats> analyzeShift(
        const QVector<TagInfo> &tags,
        const QVector<Series> &series);

    // Прогноз на horizon вперёд от конца ряда (скользящее окно лагов).
    // Возвращает прогнозную точку + границы 95%-зоны доверия.
    struct Forecast { bool valid = false; double y = 0, lo = 0, hi = 0; };
    static Forecast forecastNext(const Series &s, const struct LagModel &m);

    // Ищем первый момент (сдвиг от конца), когда прогноз пересекает порог.
    // stepMs — шаг ряда; возвращает eta offset ms или -1.
    static qint64 breachEta(const Series &s, const struct LagModel &m,
                            double lo, double hi, int maxSteps);
};
