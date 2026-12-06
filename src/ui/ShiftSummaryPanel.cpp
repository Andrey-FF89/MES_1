#include "ShiftSummaryPanel.h"
#include <QVBoxLayout>
#include <QLabel>
#include <QFile>
#include <QTextStream>
#include <QHeaderView>

ShiftSummaryPanel::ShiftSummaryPanel(QWidget *p) : QWidget(p) {
    auto *lay = new QVBoxLayout(this);
    header_ = new QLabel("Сводка отклонений", this);
    QFont f = header_->font(); f.setBold(true); f.setPointSize(f.pointSize() + 1);
    header_->setFont(f);
    table_ = new QTableWidget(this);
    table_->setColumnCount(9);
    QStringList h{"Тег", "Ед.", "Выходов (эпизодов)", "Точек вне нормы",
                  "Макс. откл. вверх", "Макс. откл. вниз", "Время вне нормы",
                  "Медиана", "P5 / P95"};
    table_->setHorizontalHeaderLabels(h);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->verticalHeader()->setVisible(false);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    lay->addWidget(header_);
    lay->addWidget(table_);
}

static QString fmtMs(qint64 ms) {
    const int s = int(ms / 1000);
    return QString("%1м %2с").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

void ShiftSummaryPanel::setStats(const QVector<DeviationStats> &st, const QString &label) {
    last_ = st; period_ = label;
    header_->setText("Сводка отклонений: " + label);
    table_->setRowCount(st.size());
    for (int i = 0; i < st.size(); ++i) {
        const auto &d = st[i];
        table_->setItem(i, 0, new QTableWidgetItem(d.tagName));
        table_->setItem(i, 1, new QTableWidgetItem(d.unit));
        table_->setItem(i, 2, new QTableWidgetItem(QString::number(d.events)));
        table_->setItem(i, 3, new QTableWidgetItem(QString::number(d.nOutPoints)));
        table_->setItem(i, 4, new QTableWidgetItem(QString::number(d.maxDevHi, 'f', 3)));
        table_->setItem(i, 5, new QTableWidgetItem(QString::number(d.maxDevLo, 'f', 3)));
        table_->setItem(i, 6, new QTableWidgetItem(fmtMs(d.outMs)));
        table_->setItem(i, 7, new QTableWidgetItem(QString::number(d.median, 'f', 3)));
        table_->setItem(i, 8, new QTableWidgetItem(
            QString("%1 / %2").arg(d.p5, 0, 'f', 2).arg(d.p95, 0, 'f', 2)));
    }
}

bool ShiftSummaryPanel::exportCsv(const QString &path) const {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    QTextStream ts(&f);
    ts.setGenerateByteOrderMark(true);           // Excel-friendly UTF-8
    ts << "Период;" << period_ << "\n";
    ts << "Тег;Единицы;Кол-во выходов;Точки вне нормы;Макс отклонение вверх;"
          "Макс отклонение вниз;Время вне нормы (сек);Медиана;P5;P95\n";
    for (const auto &d : last_)
        ts << d.tagName << ';' << d.unit << ';' << d.events << ';'
           << d.nOutPoints << ';' << d.maxDevHi << ';' << d.maxDevLo << ';'
           << d.outMs / 1000 << ';' << d.median << ';' << d.p5 << ';' << d.p95 << "\n";
    return true;
}
