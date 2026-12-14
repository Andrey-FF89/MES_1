-- ============================================================
-- MES-модуль мониторинга: схема базы данных (SQLite)
-- Исполняется скриптом scripts/init_db.py (идемпотентно)
-- ============================================================

PRAGMA journal_mode = WAL;

-- Теги: датчики и лабораторные анализы
CREATE TABLE IF NOT EXISTS tag (
    id          INTEGER PRIMARY KEY,
    name        TEXT    NOT NULL UNIQUE,   -- напр. T101 — температура реактора
    unit        TEXT    NOT NULL,          -- ед. изм.: °C, бар, м3/ч, %
    description TEXT
);

-- Регламент: пороги по каждому тегу
CREATE TABLE IF NOT EXISTS threshold (
    tag_id      INTEGER PRIMARY KEY REFERENCES tag(id),
    lo          REAL    NOT NULL,          -- нижняя граница нормы
    hi          REAL    NOT NULL,          -- верхняя граница нормы
    warn_lo     REAL,                      -- (опц.) предупредительные границы
    warn_hi     REAL
);

-- Смены: задаются таблицей (согласно требованиям)
-- shift_type: 'D' — дневная (08:00–20:00), 'N' — ночная (20:00–08:00 след. дня)
CREATE TABLE IF NOT EXISTS shift (
    id          INTEGER PRIMARY KEY,
    start_ts    TEXT NOT NULL,             -- ISO-8601 UTC, напр. 2026-11-10T08:00:00+00:00
    end_ts      TEXT NOT NULL,
    shift_type  TEXT NOT NULL CHECK (shift_type IN ('D','N')),
    crew        TEXT                       -- бригада (для отчёта)
);
CREATE INDEX IF NOT EXISTS idx_shift_start ON shift(start_ts);

-- Исторический ряд (все теги в одной таблице, «long format»)
CREATE TABLE IF NOT EXISTS measurement (
    tag_id  INTEGER NOT NULL REFERENCES tag(id),
    ts      TEXT    NOT NULL,              -- ISO-8601 UTC с точностью до секунды
    value   REAL    NOT NULL,
    PRIMARY KEY (tag_id, ts)
) WITHOUT ROWID;

-- Лабораторные анализы — отдельный тип тегов, но тот же ряд;
-- флаг lab у тега задаётся в tag.description ('lab').

-- Метрики качества ML-моделей (заполняет train_models.py)
CREATE TABLE IF NOT EXISTS ml_model (
    id         INTEGER PRIMARY KEY,
    tag_id     INTEGER NOT NULL REFERENCES tag(id),
    algo       TEXT    NOT NULL,           -- ridge | linear_lag (сравнение двух моделей)
    horizon_min INTEGER NOT NULL,          -- горизонт прогноза, мин (10–15)
    lags       INTEGER NOT NULL,
    mae        REAL,
    rmse       REAL,
    r2         REAL,
    trained_at TEXT,
    params_file TEXT                       -- JSON с весами для инференса в C++
);

-- Журнал событий/предупреждений (заполняет приложение)
CREATE TABLE IF NOT EXISTS alarm_log (
    id        INTEGER PRIMARY KEY AUTOINCREMENT,
    tag_id    INTEGER NOT NULL REFERENCES tag(id),
    ts        TEXT NOT NULL,               -- момент регистрации события
    kind      TEXT NOT NULL CHECK (kind IN ('OUT_OF_SPEC','FORECAST_BREACH')),
    value     REAL,                        -- фактическое или прогнозное значение
    threshold_hit REAL,                    -- какой порог пересечён
    eta_ts    TEXT                         -- ожидаемое время выхода (для прогноза)
);
