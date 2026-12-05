# FILE: ml/statml.py
"""
AQPATHS — Statistical ML Edge Intelligence Validation & Offline Simulator
Mirrors the on-device ESP32 algorithm in firmware/aqpths.ino:
  - Rolling window (size = 12)
  - Rolling mean & population standard deviation
  - Z-score anomaly detection: |aq - mean| > max(2 * std_dev, 1.0)
  - Ordinary least squares (OLS) linear trend slope & next-step prediction
"""

import argparse
import csv
import math
from pathlib import Path
from typing import Dict, List, Optional

WINDOW_SIZE = 12
MIN_BASELINE = 8


def classify_status(aq: float, is_anomaly: bool) -> str:
    if is_anomaly:
        return "ANOMALY"
    if aq >= 60.0:
        return "POOR"
    if aq >= 30.0:
        return "MODERATE"
    return "GOOD"


def analyze_window(window: List[float]) -> Dict[str, Optional[float]]:
    n = len(window)
    if n < MIN_BASELINE:
        return {
            "mean": None,
            "std_dev": None,
            "slope": None,
            "prediction": None,
            "anomaly": False,
        }

    mean_aq = sum(window) / n
    variance = sum((x - mean_aq) ** 2 for x in window) / n
    std_dev = math.sqrt(variance)

    current_aq = window[-1]
    anomaly = abs(current_aq - mean_aq) > max(2.0 * std_dev, 1.0)

    sum_x = sum(range(n))
    sum_y = sum(window)
    sum_xy = sum(i * y for i, y in enumerate(window))
    sum_x2 = sum(i * i for i in range(n))

    denom = n * sum_x2 - sum_x * sum_x
    if denom != 0:
        slope = (n * sum_xy - sum_x * sum_y) / denom
        prediction = current_aq + slope
    else:
        slope = 0.0
        prediction = current_aq

    return {
        "mean": round(mean_aq, 2),
        "std_dev": round(std_dev, 2),
        "slope": round(slope, 3),
        "prediction": round(prediction, 1),
        "anomaly": anomaly,
    }


def run_simulation(csv_path: Path, output_path: Optional[Path] = None) -> None:
    if not csv_path.exists():
        raise FileNotFoundError(f"Dataset not found: {csv_path}")

    window: List[float] = []
    results: List[Dict[str, object]] = []
    anomaly_count = 0
    prediction_errors: List[float] = []
    prev_prediction: Optional[float] = None

    with csv_path.open("r", newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for idx, row in enumerate(reader, start=1):
            mq_raw = int(row["mq135_raw"])
            aq = float(row.get("aq_index") or (mq_raw / 4095.0) * 100.0)
            temp = float(row["temperature_c"])
            hum = float(row["humidity_pct"])

            if prev_prediction is not None:
                prediction_errors.append(abs(aq - prev_prediction))

            window.append(aq)
            if len(window) > WINDOW_SIZE:
                window.pop(0)

            metrics = analyze_window(window)
            is_anomaly = bool(metrics["anomaly"])
            if is_anomaly:
                anomaly_count += 1

            status = classify_status(aq, is_anomaly)
            prev_prediction = metrics["prediction"]

            results.append(
                {
                    "sample": idx,
                    "timestamp": row.get("timestamp", f"t+{idx*2}s"),
                    "mq135_raw": mq_raw,
                    "aq_index": round(aq, 1),
                    "temperature_c": round(temp, 1),
                    "humidity_pct": round(hum, 1),
                    "mean": metrics["mean"] if metrics["mean"] is not None else "",
                    "std_dev": metrics["std_dev"] if metrics["std_dev"] is not None else "",
                    "slope": metrics["slope"] if metrics["slope"] is not None else "",
                    "predicted_aq": metrics["prediction"] if metrics["prediction"] is not None else "",
                    "anomaly": is_anomaly,
                    "status": status,
                }
            )

    mae = sum(prediction_errors) / len(prediction_errors) if prediction_errors else 0.0

    print(f"Loaded {len(results)} samples from {csv_path.name}")
    print(f"Window size: {WINDOW_SIZE} | Baseline min: {MIN_BASELINE}")
    print(f"Detected anomalies: {anomaly_count}")
    print(f"1-step linear forecast MAE: {mae:.2f} AQ units\n")

    print(f"{'#':>3} | {'AQ':>5} | {'Temp':>5} | {'Hum':>4} | {'Mean':>5} | {'Std':>4} | {'Slope':>6} | {'Pred':>5} | {'Status'}")
    print("-" * 68)
    for r in results:
        mean_s = f"{r['mean']:5.1f}" if r["mean"] != "" else "  -  "
        std_s = f"{r['std_dev']:4.1f}" if r["std_dev"] != "" else "  - "
        slope_s = f"{r['slope']:+6.2f}" if r["slope"] != "" else "   -  "
        pred_s = f"{r['predicted_aq']:5.1f}" if r["predicted_aq"] != "" else "  -  "
        print(
            f"{r['sample']:>3} | {r['aq_index']:>5.1f} | {r['temperature_c']:>5.1f} | "
            f"{r['humidity_pct']:>4.0f} | {mean_s} | {std_s} | {slope_s} | {pred_s} | {r['status']}"
        )

    if output_path:
        with output_path.open("w", newline="", encoding="utf-8") as out_f:
            writer = csv.DictWriter(out_f, fieldnames=list(results[0].keys()))
            writer.writeheader()
            writer.writerows(results)
        print(f"\nSaved scored predictions to {output_path}")


if __name__ == "__main__":
    default_csv = Path(__file__).parent / "data.csv"
    parser = argparse.ArgumentParser(description="Run AQPATHS statistical ML simulation.")
    parser.add_argument("--input", type=Path, default=default_csv, help="Input sensor CSV path")
    parser.add_argument("--output", type=Path, default=None, help="Optional output CSV path")
    args = parser.parse_args()

    run_simulation(args.input, args.output)