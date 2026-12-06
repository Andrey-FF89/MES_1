#pragma once
#include <QWidget>
#include <QTableWidget>
#include <QLabel>
#include "../stats/DeviationAnalyzer.h"

class ShiftSummaryPanel : public QWidget {
    Q_OBJECT
public:
    explicit ShiftSummaryPanel(QWidget *p = nullptr);
    void setStats(const QVector<DeviationStats> &st, const QString &periodLabel);
    bool exportCsv(const QString &path) const;
private:
    QTableWidget *table_ = nullptr;
    QLabel *header_ = nullptr;
    QVector<DeviationStats> last_;
    QString period_;
};
