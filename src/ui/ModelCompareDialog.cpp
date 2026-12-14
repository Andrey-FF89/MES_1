#include "ModelCompareDialog.h"
#include <QTableWidget>
#include <QVBoxLayout>
#include <QLabel>
#include <QHeaderView>
#include <algorithm>

ModelCompareDialog::ModelCompareDialog(const QVector<TagInfo> &tags,
                                       const ModelStore &ms, QWidget *p)
    : QDialog(p) {
    setWindowTitle("Сравнение моделей: Ridge vs Linear-Lag");
    resize(760, 320);
    auto *lay = new QVBoxLayout(this);
    auto *t = new QTableWidget(this);
    t->setColumnCount(9);
    t->setHorizontalHeaderLabels({"Тег", "Алгоритм", "MAE", "RMSE", "R²",
                                  "σ остатков", "Lags", "Горизонт, мин", "Обучена"});
    t->verticalHeader()->setVisible(false);
    int row = 0;
    for (const auto &tag : tags) {
        auto models = ms.forTag(tag.id);
        std::sort(models.begin(), models.end(),
                  [](const LagModel *a, const LagModel *b){ return a->algo < b->algo; });
        for (const LagModel *m : models) {
            t->insertRow(row);
            QStringList vals{tag.name, m->algo,
                QString::number(m->mae, 'f', 4), QString::number(m->rmse, 'f', 4),
                QString::number(m->r2, 'f', 4), QString::number(m->sigmaResid, 'f', 4),
                QString::number(m->lags), QString::number(m->horizonMin), m->trainedAt};
            for (int c = 0; c < vals.size(); ++c)
                t->setItem(row, c, new QTableWidgetItem(vals[c]));
            if (m->algo == "ridge")
                for (int c = 0; c < vals.size(); ++c)
                    if (t->item(row, c)) t->item(row, c)->setBackground(QColor(225, 245, 225));
            ++row;
        }
    }
    t->resizeColumnsToContents();
    lay->addWidget(t);
    lay->addWidget(new QLabel(
        "Зелёным выделена основная модель (Ridge). Метрики — на отложенной выборке "
        "(последние 20% истории, временной сплит без перемешивания).", this));
}
