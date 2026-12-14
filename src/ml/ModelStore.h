#pragma once
#include <QString>
#include <QVector>
#include "../common.h"

// Модель, загруженная из JSON (ridge / linear_lag): y_hat = b + sum w_j * x_j
struct LagModel {
    int tagId = 0;
    QString tagName, algo;
    int lags = 0;
    int lagStepS = 60;
    int horizonMin = 15;
    QVector<double> w;
    double b = 0.0;
    double sigmaResid = 0.0;
    double mae = 0.0, rmse = 0.0, r2 = 0.0;
    QString trainedAt;

    // прогноз по окну последних `lags` значений (chronological order)
    double predict(const double *window) const {
        double s = b;
        for (int j = 0; j < lags; ++j) s += w[j] * window[j];
        return s;
    }
};

class ModelStore {
public:
    bool loadDir(const QString &dir, QString *err = nullptr);
    // все модели для тега (ridge + linear_lag)
    QVector<const LagModel*> forTag(int tagId) const;
    const QVector<LagModel>& all() const { return models_; }
private:
    QVector<LagModel> models_;
};
