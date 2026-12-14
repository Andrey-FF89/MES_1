#include "MainWindow.h"
#include "ModelCompareDialog.h"
#include "../stats/DeviationAnalyzer.h"
#include "../stats/Predictor.h"
#include "../core/Forecaster.h"
#include <QListWidget>
#include <QDateTimeEdit>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QToolBar>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QFileDialog>
#include <QMessageBox>
#include <QApplication>
#include <QStyle>
#include <QStatusBar>
#include <QTableWidget>
#include <QHeaderView>
#include <QSet>
#include <cmath>
#include <omp.h>

static inline qint64 ss_lastMs(const Series &s) {
    return s.isEmpty() ? 0 : s.last().ms;
}

MainWindow::MainWindow(Database &db, ModelStore &ms, QWidget *p)
    : QMainWindow(p), db_(db), ms_(ms) {
    tags_ = db_.tags();
    shifts_ = db_.shifts();
    buildUi();
    refresh();
}

void MainWindow::buildUi() {
    setWindowTitle("MES-мониторинг технологических показателей");
    resize(1360, 840);

    auto *panel = new QWidget(this);
    auto *pl = new QVBoxLayout(panel);

    pl->addWidget(new QLabel("Теги (клик — показать на графике):", panel));
    tagList_ = new QListWidget(panel);
    for (const auto &t : tags_) {
        auto *it = new QListWidgetItem(QString("%1 — %2 [%3]")
            .arg(t.name, t.description, t.unit), tagList_);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(Qt::Checked);
        it->setData(Qt::UserRole, t.id);
    }
    connect(tagList_, &QListWidget::itemChanged, this, [this](QListWidgetItem*){ refresh(); });
    connect(tagList_, &QListWidget::itemClicked, this, &MainWindow::onTagClicked);
    pl->addWidget(tagList_, 1);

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
    pl->addLayout(shiftRow);

    auto *modelRow = new QHBoxLayout();
    modelBox_ = new QComboBox(panel);
    modelBox_->addItem("Ridge (основная)", 0);
    modelBox_->addItem("Linear-Lag (базовая)", 1);
    modelRow->addWidget(new QLabel("Модель прогноза:", panel));
    modelRow->addWidget(modelBox_, 1);
    pl->addLayout(modelRow);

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
    forecastLabel_->setTextFormat(Qt::RichText);
    forecastLabel_->setStyleSheet("padding:6px; background:#eef3fb; border:1px solid #b9c8e0;");
    pl->addWidget(forecastLabel_);

    // таблица «прогноз по тегам»
    alarmsTable_ = new QTableWidget(panel);
    alarmsTable_->setColumnCount(5);
    alarmsTable_->setHorizontalHeaderLabels({"Тег", "Последнее", "Прогноз H",
                                             "ETA выхода", "Статус"});
    alarmsTable_->verticalHeader()->setVisible(false);
    alarmsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    alarmsTable_->horizontalHeader()->setStretchLastSection(true);
    alarmsTable_->setMaximumHeight(180);
    pl->addWidget(new QLabel("Предиктивная аналитика (по последним точкам интервала):", panel));
    pl->addWidget(alarmsTable_);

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

void MainWindow::onTagClicked(QListWidgetItem *it) {
    Q_UNUSED(it);
    refresh();   // setData внутри refresh использует currentRow
}

void MainWindow::refresh() {
    const QDateTime t0 = fromEd_->dateTime(), t1 = toEd_->dateTime();
    if (t0 >= t1) return;

    // выбранные (отмеченные) теги
    QVector<TagInfo> sel;
    for (int i = 0; i < tagList_->count(); ++i) {
        auto *it = tagList_->item(i);
        if (it->checkState() == Qt::Checked)
            for (const auto &t : tags_) if (t.id == it->data(Qt::UserRole).toInt())
                sel.push_back(t);
    }
    if (sel.isEmpty()) {
        summary_->setStats({}, "нет тегов");
        forecastLabel_->setText("Отмечен хотя бы один тег.");
        return;
    }

    // загрузка рядов из БД (окно расширяем в прошлое на лаги модели,
    // чтобы прогноз был корректен даже при малом числе точек в интервале)
    int maxLags = 0;
    for (const LagModel &m : ms_.all()) maxLags = qMax(maxLags, m.lags);
    const QDateTime loadFrom = t0.addSecs(-qint64(maxLags + 5) * 60);
    QVector<Series> series(sel.size());
    for (int i = 0; i < sel.size(); ++i)
        series[i] = db_.loadSeries(sel[i].id, loadFrom, t1);

    // OpenMP: параллельная сводка отклонений по тегам
    const qint64 tCalc0 = QDateTime::currentMSecsSinceEpoch();
    auto stats = DeviationAnalyzer::analyzeShift(sel, series);
    const double calcMs = QDateTime::currentMSecsSinceEpoch() - tCalc0;

    QString label = QString("%1 → %2").arg(t0.toString("yyyy-MM-dd hh:mm"),
                                           t1.toString("yyyy-MM-dd hh:mm"));
    summary_->setStats(stats, label);

    // OpenMP: параллельный инференс прогнозов по всем тегам
    const QString algo = modelBox_->currentIndex() == 0 ? "ridge" : "linear_lag";
    auto fcAll = Predictor::run(sel, series, ms_, algo);

    // таблица прогнозов + предупреждения + журнал алармов
    alarmsTable_->setRowCount(fcAll.size());
    QString warnHtml;
    int nWarn = 0;
    for (int i = 0; i < fcAll.size(); ++i) {
        const TagForecast &f = fcAll[i];
        alarmsTable_->setItem(i, 0, new QTableWidgetItem(f.tagName));
        alarmsTable_->setItem(i, 1, new QTableWidgetItem(QString::number(f.lastValue, 'f', 2)));
        alarmsTable_->setItem(i, 2, new QTableWidgetItem(
            f.valid ? QString::number(f.predHorizon, 'f', 2) : "—"));
        if (f.etaMs >= 0) {
            ++nWarn;
            // ETA считаем от последней ФАКТИЧЕСКОЙ точки ряда (прогноз
            // строится именно от неё), а не от конца выбранного интервала
            const qint64 endMs = ss_lastMs(series[i]);
            const QDateTime eta = QDateTime::fromMSecsSinceEpoch(endMs + f.etaMs, Qt::UTC);
            alarmsTable_->setItem(i, 3, new QTableWidgetItem(
                QString("+%1 мин → %2").arg(f.etaMs / 60000.0, 0, 'f', 0)
                                        .arg(eta.toString("hh:mm"))));
            alarmsTable_->setItem(i, 4, new QTableWidgetItem(
                QString("⚠ выход к порогу %1").arg(f.breachLevel)));
            alarmsTable_->item(i, 4)->setForeground(QColor(176, 0, 32));
            if (warnHtml.isEmpty())
                warnHtml = QString("<b style='color:#b00020'>⚠ ПРОГНОЗ: %1</b> пересечёт порог %2 "
                                   "через ~%3 мин (ожидаемо к %4). Модель %5, MAE=%6, RMSE=%7.")
                           .arg(f.tagName).arg(f.breachLevel)
                           .arg(f.etaMs / 60000.0, 0, 'f', 0)
                           .arg(eta.toString("hh:mm UTC"), f.algo)
                           .arg(f.mae, 0, 'f', 3).arg(f.rmse, 0, 'f', 3);
        } else {
            alarmsTable_->setItem(i, 3, new QTableWidgetItem("—"));
            alarmsTable_->setItem(i, 4, new QTableWidgetItem(f.valid ? "норма" : "нет модели/данных"));
        }
    }
    forecastLabel_->setText(!warnHtml.isEmpty()
        ? warnHtml + QString("  Всего предупреждений: %1.").arg(nWarn)
        : QString("Прогноз (%1): выход за регламент не ожидается ни по одному тегу "
                  "в горизонте моделей. Параллельный расчёт: %2 потоков, %3 мс.")
          .arg(algo).arg(omp_get_max_threads()).arg(calcMs, 0, 'f', 1));

    // график: кликнутый тег (или первый отмеченный)
    int chartIdx = tagList_->currentRow();
    if (chartIdx < 0 || tagList_->item(chartIdx)->checkState() != Qt::Checked) chartIdx = 0;
    int selIdx = -1;
    for (int i = 0; i < sel.size(); ++i)
        if (sel[i].id == tagList_->item(chartIdx)->data(Qt::UserRole).toInt()) selIdx = i;
    if (selIdx < 0) selIdx = 0;

    trend_->setTag(sel[selIdx]);
    const TagForecast &cf = fcAll[selIdx];
    // шаг ряда считаем по точкам внутри выбранного интервала (окно загрузки
    // шире — первые точки относятся к «предыстории» для лагов модели)
    qint64 stepMs = 60000;
    {
        const Series &ss = series[selIdx];
        for (int i = 1; i < ss.size(); ++i)
            if (ss[i].ms >= t0.toMSecsSinceEpoch()) { stepMs = ss[i].ms - ss[i-1].ms; break; }
    }
    // прогноз рисуем от конца выбранного интервала; если фактические данные
    // кончаются раньше (разрыв) — соединяем с последней фактической точкой
    const qint64 lastActual = ss_lastMs(series[selIdx]);
    const qint64 anchorMs = qMax(t1.toMSecsSinceEpoch(), lastActual);
    QVector<double> fcY = cf.traj.y, fcUp = cf.traj.upper, fcLo = cf.traj.lower;
    if (cf.valid && anchorMs > lastActual && !fcY.isEmpty()) {
        const qint64 gapSteps = (anchorMs - lastActual) / stepMs;
        if (gapSteps > 0 && gapSteps < fcY.size()) {
            fcY = fcY.mid(int(gapSteps));
            fcUp = fcUp.mid(int(gapSteps));
            fcLo = fcLo.mid(int(gapSteps));
        } else if (gapSteps >= fcY.size()) {
            fcY.clear(); fcUp.clear(); fcLo.clear();   // горизонт уже «просрочен»
        }
    }
    trend_->setData(series[selIdx], fcY, fcUp, fcLo, anchorMs, stepMs);

    logAlarms(sel, series);
}

void MainWindow::logAlarms(const QVector<TagInfo> &sel, const QVector<Series> &series) {
    // OUT_OF_SPEC: фиксируем начало каждого эпизода выхода за норму.
    // Дубли отсекаются на стороне БД (уникальный индекс), поэтому журнал
    // переживает перезапуск приложения.
    int logged = 0;
    for (int i = 0; i < sel.size() && logged < 200; ++i) {
        const TagInfo &t = sel[i];
        const Series &s = series[i];
        bool inEvent = false;
        for (const Point &p : s) {
            const bool bad = (p.v > t.hi || p.v < t.lo);
            if (bad && !inEvent) {
                inEvent = true;
                AlarmRecord a;
                a.tagId = t.id; a.kind = "OUT_OF_SPEC";
                a.ts = QDateTime::fromMSecsSinceEpoch(p.ms, Qt::UTC);
                a.value = p.v;
                a.thresholdHit = (p.v > t.hi) ? t.hi : t.lo;
                if (db_.logAlarm(a)) ++logged;   // false = дубль/ошибка
            } else if (!bad) inEvent = false;
        }
    }

    // FORECAST_BREACH: предупреждение по текущему прогнозу (горизонт моделей).
    const QString algo = modelBox_->currentIndex() == 0 ? "ridge" : "linear_lag";
    auto fcAll = Predictor::run(sel, series, ms_, algo);
    for (int i = 0; i < fcAll.size() && i < sel.size(); ++i) {
        const TagForecast &f = fcAll[i];
        if (!f.valid || f.etaMs < 0) continue;
        const qint64 lastMs = ss_lastMs(series[i]);
        AlarmRecord a;
        a.tagId = sel[i].id; a.kind = "FORECAST_BREACH";
        a.ts = QDateTime::fromMSecsSinceEpoch(lastMs, Qt::UTC);
        a.value = f.predHorizon;
        a.thresholdHit = f.breachLevel;
        a.etaTs = QDateTime::fromMSecsSinceEpoch(lastMs + f.etaMs, Qt::UTC);
        db_.logAlarm(a);
    }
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
