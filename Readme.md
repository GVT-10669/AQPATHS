# AQPATHS: AI-Powered Smart Air Quality Monitoring, Analysis, and Prediction System

An AI + IoT-based air-quality monitoring system built using ESP32, environmental sensors, Firebase, and Statistical Machine Learning.

AQPATHS monitors environmental conditions in real time, detects abnormal air-quality readings, analyzes trends, and predicts upcoming changes.

## Project Overview

AQPATHS is designed as a low-cost smart air-quality monitoring solution combining embedded systems, cloud connectivity, data visualization, and statistical analysis.

### Key Features

- Real-time air-quality monitoring using MQ135.
- Temperature and humidity monitoring using DHT22.
- ESP32-based sensor data acquisition.
- Statistical anomaly detection using Mean ± 2σ.
- Trend analysis using linear regression.
- Short-term air-quality prediction.
- OLED display with LED and buzzer alerts.
- Firebase Realtime Database integration.
- Interactive web dashboard.
- AI assistant and notification integrations through a Cloudflare Worker.

## System Architecture

![AQPATHS System Architecture](docs/architecture/system_architecture.png)

*Replace the image path above with your actual architecture image path.*

## Dashboard Preview

Add your most useful dashboard screenshots below.

![Dashboard Overview](docs/screenshots/dashboard_overview.png)

![Air Quality Analysis](docs/screenshots/air_quality_analysis.png)

## Hardware Implementation

The project uses an ESP32 DevKit V1 with MQ135 and DHT22 sensors, an SSD1306 OLED display, three status LEDs, and an active buzzer.

![Complete Hardware Wiring](docs/hardware/complete_wiring_diagram.png)

### Hardware Components

| Component | Purpose |
|---|---|
| ESP32 DevKit V1 | Main microcontroller |
| MQ135 | Air-quality sensing |
| DHT22 | Temperature and humidity |
| SSD1306 OLED | Local data display |
| Red, Yellow, Green LEDs | Status indication |
| Active Buzzer | Alert notification |

## Machine Learning

AQPATHS uses statistical machine-learning techniques for:

- **Anomaly Detection:** Identifies unusual readings using a mean and standard-deviation threshold.
- **Trend Analysis:** Uses linear regression to identify rising or falling air-quality trends.
- **Prediction:** Estimates the next air-quality reading using the calculated trend.
- **Evaluation:** Uses Mean Absolute Error (MAE) to evaluate prediction performance.

The Python implementation is available in `ml/statml.py`.

### Run the Python Analysis

Navigate to the `ml` directory:

```bash
python statml.py
```

To specify input and output files:

```bash
python statml.py --input data.csv --output results.csv
```

The Python analysis uses the standard library and requires no third-party packages.

## Hardware Pin Configuration

| Component | ESP32 GPIO |
|---|---:|
| MQ135 Analog Output | 34 |
| DHT22 Data | 4 |
| Red LED | 26 |
| Yellow LED | 27 |
| Green LED | 14 |
| Buzzer | 25 |
| OLED SDA | 21 |
| OLED SCL | 22 |

## Technology Stack

- **Embedded Systems:** ESP32, Arduino C++
- **Sensors:** MQ135, DHT22
- **Frontend:** HTML, CSS, JavaScript, Chart.js
- **Database:** Firebase Realtime Database
- **Machine Learning:** Python, Statistical Analysis, Linear Regression
- **Cloud Integration:** Cloudflare Workers
- **AI Integration:** Groq API

## Project Documentation

The complete project report, architecture diagram, dashboard screenshots, and hardware wiring documentation are available in the `docs/` directory.

[View Complete Project Report (PDF)](docs/reports/REPLACE_WITH_ACTUAL_REPORT_FILENAME.pdf)

## Repository Structure

```text
AQPATHS/
├── firmware/
│   └── aqpths.ino
├── dashboard/
│   └── index.html
├── ml/
│   ├── statml.py
│   ├── data.csv
│   └── requirements.txt
├── worker/
│   └── worker.js
├── docs/
│   ├── architecture/
│   ├── screenshots/
│   ├── reports/
│   └── hardware/
├── .env.example
├── .gitignore
├── LICENSE
└── README.md
```

## Important Notes

- The displayed air-quality value is a project-specific indicator derived from MQ135 readings, not a certified AQI measurement.
- Sensor accuracy depends on calibration and environmental conditions.
- Sample dataset results should not be interpreted as certified real-world air-quality measurements.
- API keys, passwords, and other sensitive credentials must never be committed to the repository.

## License

This project is licensed under the MIT License. See the [LICENSE](LICENSE) file for details.

## Authors

**Project: AQPATHS**

Developed by:

- G.Venkata Teja
- C.Chaitanya Kireet

Institution: Kalasalingam Academy of Research and Education

