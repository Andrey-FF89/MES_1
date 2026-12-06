#pragma once
#include <QDialog>
#include "../ml/ModelStore.h"

// Опция из ТЗ: сравнение двух ML-моделей (ridge vs linear_lag) по метрикам.
class ModelCompareDialog : public QDialog {
    Q_OBJECT
public:
    ModelCompareDialog(const QVector<TagInfo> &tags, const ModelStore &ms,
                       QWidget *p = nullptr);
};
