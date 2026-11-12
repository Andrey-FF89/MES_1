#!/usr/bin/env python3
"""
Этап 3. Обучение ML-моделей прогноза технологических параметров.

Две модели на каждый тег (сравнение двух моделей — опция из ТЗ):
  * ridge       — гребневая регрессия с лаговыми признаками  (ОСНОВНАЯ)
  * linear_lag  — обычная линейная регрессия с теми же лагами (БАЗОВАЯ для сравнения)

Целевая величина: y(t + H), H = --horizon-min (10–15 минут).
Признаки: X_t = [y(t), y(t-1), ..., y(t-L+1)] (L лагов, шаг ряда = step_s).

Разделение выборки: временной сплит (holdout = последние 20% ряда,
перемешивание запрещено, чтобы не было утечки будущего в прошлое).
Метрики на отложенной выборке: MAE, RMSE, R^2.

Стандартизация признаков выполняется «вручную» (среднее/стд по TRAIN),
поэтому в JSON попадают уже пересчитанные веса сырого ряда — инференс
в чистом C++ сводится к dot-product + вычитанию смещения.

Зона доверия прогноза: sigma_resid (СКО остатков на train) — используется
приложением как ±1.96*sigma (95%-полоса).

Выход:
  models/model_<tag>_<algo>.json   — веса для C++
  таблица ml_model в БД            — метрики качества

Запуск: python3 scripts/train_models.py [--horizon-min 15] [--lags 30] [--db db/mes.sqlite]
"""
import argparse
import json
import sqlite3
from datetime import datetime, timezone
from pathlib import Path

import numpy as np
from sklearn.linear_model import Ridge, LinearRegression

ROOT = Path(__file__).resolve().parent.parent


# ------------------------------------------------------------------ загрузка
def load_series(db_path: Path):
    con = sqlite3.connect(db_path)
    tags = {tid: name for tid, name in con.execute("SELECT id, name FROM tag")}
    step = None
    prev = {}
    series = {}
    for tid, ts, v in con.execute(
        "SELECT tag_id, ts, value FROM measurement ORDER BY tag_id, ts"
    ):
        if tid not in series:
            series[tid] = []
            prev[tid] = None
        if prev[tid] is not None:
            d = (datetime.fromisoformat(ts) - prev[tid]).total_seconds()
            step = d if step is None else min(step, d)
        prev[tid] = datetime.fromisoformat(ts)
        series[tid].append(float(v))
    con.close()
    return tags, {t: np.asarray(a, dtype=np.float64) for t, a in series.items()}, step


# ------------------------------------------------------- признаки/сплит/метрики
def make_xy(y: np.ndarray, lags: int, horizon_steps: int):
    """Окно признаков [y(t), y(t+1), ..., y(t+L-1)] -> target y(t+L-1+H).

    Все признаки строго ПРЕДШЕСТВУЮТ цели (последний признак — момент
    t+L-1, цель — на H шагов позже), утечки будущего нет.
    """
    n = len(y)
    m = n - lags - horizon_steps + 1
    idx = np.arange(m)[:, None] + np.arange(lags)[None, :]   # (m, lags)
    X = y[idx]
    Y = y[idx[:, -1] + horizon_steps]                        # target после окна
    return X, Y


def metrics(y_true, y_pred):
    err = y_true - y_pred
    mae = float(np.mean(np.abs(err)))
    rmse = float(np.sqrt(np.mean(err ** 2)))
    ss_res = float(np.sum(err ** 2))
    ss_tot = float(np.sum((y_true - y_true.mean()) ** 2))
    return mae, rmse, 1.0 - ss_res / ss_tot


def fit_predict(Xtr, Ytr, Xte, algo: str, alpha: float):
    if algo == "ridge":
        model = Ridge(alpha=alpha)
    elif algo == "linear_lag":
        model = LinearRegression()
    else:
        raise ValueError(algo)
    model.fit(Xtr, Ytr)
    return model.coef_.astype(np.float64), float(model.intercept_), \
        model.predict(Xtr), model.predict(Xte)


# ------------------------------------------------------------------- обучение
def train_tag(tag_id, name, y, step, lags, horizon_min, alpha, out_dir, rows):
    h = max(1, int(round(horizon_min * 60 / step)))
    X, Y = make_xy(y, lags, h)
    split = int(len(X) * 0.8)                      # временной holdout 20%
    Xtr, Ytr, Xte, Yte = X[:split], Y[:split], X[split:], Y[split:]
    mu, sd = Xtr.mean(axis=0), Xtr.std(axis=0)
    sd[sd < 1e-12] = 1.0
    Ztr, Zte = (Xtr - mu) / sd, (Xte - mu) / sd

    for algo in ("ridge", "linear_lag"):
        coef_z, b0, pred_tr, pred_te = fit_predict(Ztr, Ytr, Zte, algo, alpha)
        mae, rmse, r2 = metrics(Yte, pred_te)
        sigma_resid = float(np.std(Ytr - pred_tr, ddof=coef_z.size + 1))

        # пересчёт весов в пространство сырых значений:
        # y_hat = b0 + sum_j coef_j/sd_j * (x_j - mu_j)
        w = coef_z / sd
        b = b0 - float(np.dot(coef_z, mu / sd))
        payload = {
            "tag_id": tag_id, "tag_name": name, "algo": algo,
            "lags": lags, "lag_step_s": int(step), "horizon_min": horizon_min,
            "w": [float(x) for x in w], "b": float(b),
            "sigma_resid": sigma_resid,
            "mae": mae, "rmse": rmse, "r2": r2,
            "n_train": int(split), "n_test": int(len(Xte)),
            "trained_at": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        }
        fpath = out_dir / f"model_{tag_id}_{name}_{algo}.json"
        fpath.write_text(json.dumps(payload, indent=1), encoding="utf-8")
        rows.append((tag_id, algo, horizon_min, lags, mae, rmse, r2,
                     payload["trained_at"], str(fpath.relative_to(ROOT))))
        print(f"[tag {tag_id} {name:>5}] {algo:<10} "
              f"MAE={mae:7.4f}  RMSE={rmse:7.4f}  R2={r2:7.4f}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--db", default=str(ROOT / "db" / "mes.sqlite"))
    ap.add_argument("--horizon-min", type=int, default=15, choices=range(10, 16))
    ap.add_argument("--lags", type=int, default=30)
    ap.add_argument("--alpha", type=float, default=1.0, help="Ridge alpha")
    args = ap.parse_args()

    tags, series, step = load_series(Path(args.db))
    out_dir = ROOT / "models"
    out_dir.mkdir(exist_ok=True)

    rows = []
    for tid, y in sorted(series.items()):
        train_tag(tid, tags[tid], y, step, args.lags, args.horizon_min,
                  args.alpha, out_dir, rows)

    con = sqlite3.connect(args.db)
    con.execute("DELETE FROM ml_model WHERE horizon_min = ?", (args.horizon_min,))
    con.executemany(
        "INSERT INTO ml_model(tag_id, algo, horizon_min, lags, mae, rmse, r2,"
        " trained_at, params_file) VALUES (?,?,?,?,?,?,?,?,?)", rows)
    con.commit()
    con.close()
    print(f"\nOK: {len(rows)} моделей -> {out_dir}/ , метрики -> таблица ml_model")


if __name__ == "__main__":
    main()
