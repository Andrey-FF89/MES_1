#include "MainWindow.h"
#include "ModelCompareDialog.h"
#include "../stats/DeviationAnalyzer.h"
#include <QListWidget>
#include <QDateTimeEdit>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QDockWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QFileDialog>
#include <QMessageBox>
#include <QApplication>
#include <QStyle>
#include <QStatusBar>
#include <cmath>
#include <omp.h>

MainWindow::MainWindow(Database &db, ModelStore &ms, QWidget *p)
    : QMainWindow(p), db_(db), ms_(ms) {
    tags_ = db_.tags();
    shifts_ = db_.shifts();
    buildUi();
    refresh();
}

void MainWindow::buildUi() {
    setWindowTitle("MES-мониторинг технологических показателей");
    resize(1280, 800);

    auto *panel = new QWidget(this);
    auto *pl = new QVBoxLayout(panel);

    pl->addWidget(new QLabel("Теги:", panel));
    tagList_ = new QListWidget(panel);
    tagList_->setSelectionBehavior(QAbstractItemView::SelectItems);
    for (const auto &t : tags_) {
    }
    // Qt6: множественный выбор через checkboxes
    for (const auto &t : tags_) {
        auto *it = new QListWidgetItem(QString("%1 — %2 [%3]")
            .arg(t.name, t.description, t.unit), tagList_);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(Qt::Checked);
        it->setData(Qt::UserRole, t.id);
    }
    connect(tagList_, &QListWidget::itemChanged, this, [this](QListWidgetItem*){ refresh(); });

    auto *timeRow = new QHBoxLayout();
    timeRow->addWidget(new QLabel("Интервал:", panel));
    fromEd_ = new QDateTimeEdit(panel);
    toEd_ = new QDateTimeEdit(panel);
    fromEd_->setDisplayFormat("yyyy-MM-dd hh:mm");
    toEd_->setDisplayFormat("yyyy-MM-dd hh:mm");
    if (!shifts_.isEmpty()) {
        fromEd_->setDateTime(shifts_.first().start);
        toEd_->setDateTime(shifts_.last().end);
    } else {
        fromEd_->setDateTime(QDateTime::currentDateTimeUtc().addDays(-1));
        toEd_->setDateTime(QDateTime::currentDateTimeUtc());
    }
    timeRow->addWidget(fromEd_); timeRow->addWidget(toEd_);
    pl->addLayout(timeRow);

    auto *shiftRow = new QHBoxLayout();
    shiftRow->addWidget(new QLabel("Смена:", panel));
    shiftBox_ = new QComboBox(panel);
    shiftBox_->addItem("— произвольный интервал —", -1);
    for (const auto &s : shifts_)
        shiftBox_->addItem(QString("#%1 %2 %3→%4 (%5)")
            .arg(s.id).arg(s.type == "D" ? "Дн" : "Ноч")
            .arg(s.start.toString("MM-dd hh:mm"), s.end.toString("MM-dd hh:mm"), s.crew),
            s.id);
    shiftRow->addWidget(shiftBox_, 1);
    modelBox_ = new QComboBox(panel);
    modelBox_->addItem("Ridge (основная)", 0);
    modelBox_->addItem("Linear-Lag (базовая)", 1);
    shiftRow->addWidget(new QLabel("Модель прогноза:", panel));
    shiftRow->addWidget(modelBox_);
    pl->addLayout(shiftRow);

    auto *btns = new QHBoxLayout();
    auto *refreshBtn = new QPushButton("Пересчитать", panel);
    auto *csvBtn = new QPushButton("Экспорт сводки в CSV…", panel);
    btns->addWidget(refreshBtn); btns->addWidget(csvBtn);
    pl->addLayout(btns);
    connect(refreshBtn, &QPushButton::clicked, this, &MainWindow::refresh);
    connect(csvBtn, &QPushButton::clicked, this, &MainWindow::exportCsv);
    connect(shiftBox_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]{
        int id = shiftBox_->currentData().toInt();
        for (const auto &s : shifts_) if (s.id == id) {
            fromEd_->setDateTime(s.start); toEd_->setDateTime(s.end); break;
        }
        refresh();
    });
    connect(modelBox_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]{ refresh(); });
    connect(fromEd_, &QDateTimeEdit::dateTimeChanged, this, [this]{ refresh(); });
    connect(toEd_, &QDateTimeEdit::dateTimeChanged, this, [this]{ refresh(); });

    forecastLabel_ = new QLabel("Прогноз: —", panel);
    forecastLabel_->setWordWrap(true);
    forecastLabel_->setStyleSheet("padding:6px; background:#eef3fb; border:1px solid #b9c8e0;");
    pl->addWidget(forecastLabel_);

    trend_ = new TrendWidget(this);
    summary_ = new ShiftSummaryPanel(this);

    auto *split = new QSplitter(Qt::Vertical, this);
    split->addWidget(trend_);
    auto *dockHost = new QWidget(split);
    auto *dh = new QVBoxLayout(dockHost); dh->setContentsMargins(0,0,0,0);
    dh->addWidget(summary_);
    split->addWidget(dockHost);
    split->setStretchFactor(0, 3); split->setStretchFactor(1, 2);

    auto *central = new QWidget(this);
    auto *cl = new QHBoxLayout(central);
    cl->addWidget(panel, 1);
    cl->addWidget(split, 3);
    setCentralWidget(central);

    auto *tb = addToolBar("Main");
    tb->addAction(style()->standardIcon(QStyle::SP_FileDialogInfoView),
                  "Сравнение ML-моделей", this, &MainWindow::showCompare);
}

void MainWindow::refresh() {
    const QDateTime t0 = fromEd_->dateTime(), t1 = toEd_->dateTime();
    if (t0 >= t1) return;

    // выбранные теги
    QVector<TagInfo> sel;
    for (int i = 0; i < tagList_->count(); ++i) {
        auto *it = tagList_->item(i);
        if (it->checkState() == Qt::Checked)
            for (const auto &t : tags_) if (t.id == it->data(Qt::UserRole).toInt())
                sel.push_back(t);
    }
    if (sel.isEmpty()) { summary_->setStats({}, "нет тегов"); return; }

    // загрузка рядов из БД
    QVector<Series> series(sel.size());
    for (int i = 0; i < sel.size(); ++i)
        series[i] = db_.loadSeries(sel[i].id, t0, t1);

    // OpenMP: параллельная сводка по тегам
    auto stats = DeviationAnalyzer::analyzeShift(sel, series);

    QString label = QString("%1 → %2").arg(t0.toString("yyyy-MM-dd hh:mm"),
                                           t1.toString("yyyy-MM-dd hh:mm"));
    summary_->setStats(stats, label);

    // график по первому выбранному тегу + прогноз основной моделью
    trend_->setTag(sel[0]);
    const int algoIdx = modelBox_->currentIndex();
    const QString algo = algoIdx == 0 ? "ridge" : "linear_lag";
    QVector<QPointF> fc;
    qint64 endMs = 0; double sigma = 0; int hz = 15;
    QString warn;
    for (const LagModel &m : ms_.all()) {
        if (m.tagId != sel[0].id || m.algo != algo) continue;
        if (series[0].size() < m.lags) break;
        endMs = series[0].last().ms;
        sigma = m.sigmaResid;
        hz = m.horizonMin;
        // строим прогнозную траекторию на horizon вперёд (рекурсивно)
        QVector<double> buf;
        for (const Point &p : series[0]) buf.push_back(p.v);
        const qint64 stepMs = buf.size() > 1 ? series[0][1].ms - series[0][0].ms : 60000;
        const int h = qMax(1, int(std::lround(m.horizonMin * 60000.0 / stepMs)));
        for (int k = 0; k < h; ++k) {
            double pred = m.b;
            const int e = buf.size() - 1;
            for (int j = 0; j < m.lags; ++j) pred += m.w[j] * buf[e - m.lags + 1 + j];
            fc.append(QPointF((k + 1) * stepMs / 60000.0, pred));
            buf.push_back(pred);
        }
        // предупреждение: пересечение порога прогнозом
        qint64 eta = DeviationAnalyzer::breachEta(series[0], m, sel[0].lo, sel[0].hi, h + 30);
        if (eta > 0) {
            const QDateTime when = QDateTime::fromMSecsSinceEpoch(endMs + eta, Qt::UTC);
            warn = QString("<b style='color:#b00020'>⚠ ПРОГНОЗ выхода %1 за регламент</b>"
                           " через ~%2 мин (ожидаемо к %3). Модель: %4, MAE=%5.")
                   .arg(sel[0].name)
                   .arg(eta / 60000.0, 0, 'f', 1)
                   .arg(when.toString("hh:mm UTC"), m.algo)
                   .arg(m.mae, 0, 'f', 3);
        } else {
            warn = QString("Прогноз (%1): выход за регламент не ожидается в горизонте %2 мин."
                           "  Метрики модели: MAE=%3, RMSE=%4, R²=%5")
                   .arg(m.algo).arg(m.horizonMin)
                   .arg(m.mae, 0, 'f', 3).arg(m.rmse, 0, 'f', 3).arg(m.r2, 0, 'f', 3);
        }
        break;
    }
    trend_->setData(series[0], fc, endMs, hz, sigma);
    forecastLabel_->setText(warn.isEmpty() ? "Прогноз: недостаточно данных" : warn);
}

void MainWindow::exportCsv() {
    const QString fn = QFileDialog::getSaveFileName(this, "Экспорт сводки",
                                                    "shift_summary.csv", "CSV (*.csv)");
    if (fn.isEmpty()) return;
    if (summary_->exportCsv(fn))
        statusBar()->showMessage("Сводка экспортирована: " + fn, 5000);
    else
        QMessageBox::warning(this, "Ошибка", "Не удалось записать файл");
}

void MainWindow::showCompare() {
    ModelCompareDialog dlg(tags_, ms_, this);
    dlg.exec();
}
