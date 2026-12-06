#include "ModelStore.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

bool ModelStore::loadDir(const QString &dirPath, QString *err) {
    QDir dir(dirPath);
    if (!dir.exists()) { if (err) *err = "Каталог моделей не найден: " + dirPath; return false; }
    const auto files = dir.entryList({"model_*.json"}, QDir::Files, QDir::Name);
    if (files.isEmpty()) { if (err) *err = "Нет JSON-моделей в " + dirPath; return false; }
    for (const QString &f : files) {
        QFile fh(dir.filePath(f));
        if (!fh.open(QIODevice::ReadOnly)) continue;
        QJsonParseError pe{};
        auto doc = QJsonDocument::fromJson(fh.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError) { if (err) *err = f + ": " + pe.errorString(); continue; }
        QJsonObject o = doc.object();
        LagModel m;
        m.tagId = o["tag_id"].toInt();
        m.tagName = o["tag_name"].toString();
        m.algo = o["algo"].toString();
        m.lags = o["lags"].toInt();
        m.lagStepS = o["lag_step_s"].toInt();
        m.horizonMin = o["horizon_min"].toInt();
        for (const auto &v : o["w"].toArray()) m.w.push_back(v.toDouble());
        m.b = o["b"].toDouble();
        m.sigmaResid = o["sigma_resid"].toDouble();
        m.mae = o["mae"].toDouble();
        m.rmse = o["rmse"].toDouble();
        m.r2 = o["r2"].toDouble();
        m.trainedAt = o["trained_at"].toString();
        if (m.w.size() != m.lags) { if (err) *err = f + ": размерность весов не совпадает"; continue; }
        models_.push_back(m);
    }
    return !models_.isEmpty();
}

QVector<const LagModel*> ModelStore::forTag(int tagId) const {
    QVector<const LagModel*> out;
    for (const auto &m : models_)
        if (m.tagId == tagId) out.push_back(&m);
    return out;
}
