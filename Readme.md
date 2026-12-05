# AQPATHS: AI-Powered Smart Air Quality Monitor

AQPATHS is an AI + IoT air-quality monitoring system built using ESP32, MQ135 and DHT22. It streams sensor readings to Firebase and displays them on a web dashboard with statistical ML for anomaly detection, trend analysis and next-reading prediction.

## Features

- ESP32 collects sensor readings every 2 seconds and sends data to Firebase every 5 seconds.
- Live dashboard with charts, trends, predictions and event logs using Chart.js.
- Statistical ML: mean ± 2σ anomaly detection, linear-regression trend analysis and next-reading prediction.
- OLED display, LEDs and buzzer for hardware status alerts.
- Optional Telegram and WhatsApp (CallMeBot) notifications with cooldown.
- Optional Groq-powered AI assistant through a Cloudflare Worker.
- Python offline analysis (`statml.py`) with MAE/RMSE evaluation and carbon-footprint estimation.

## Architecture

```text
ESP32 → Firebase Realtime Database → Web Dashboard
                                         |
                                         v
                              Cloudflare Worker → Groq
```

## Hardware Connections

| Component | ESP32 Pin |
|---|---|
| MQ135 (Analog Out) | GPIO 34 |
| DHT22 | GPIO 4 |
| Red / Yellow / Green LEDs | GPIO 26 / 27 / 14 |
| Buzzer | GPIO 25 |
| SSD1306 OLED (I2C) | SDA 21, SCL 22 |

## Setup

1. Install Arduino IDE and the required libraries: ArduinoJson, DHT Sensor Library, Adafruit Unified Sensor, Adafruit GFX and Adafruit SSD1306.
2. Open `firmware/aqpths.ino` and configure Wi-Fi and Firebase settings locally.
3. Create a Firebase Realtime Database and configure the dashboard.
4. Upload the firmware and open Serial Monitor at **115200 baud**.

For Python analysis, install the dependencies from `ml/requirements.txt` and run the script using its supported command-line arguments.

## Optional Integrations

- **AI Assistant:** Deploy `worker/worker.js` to Cloudflare Workers and configure your Groq API key as a Worker secret.
- **Notifications:** Configure your own Telegram bot or CallMeBot credentials.

Never commit API keys, Wi-Fi credentials or bot tokens.

## Limitations

- MQ135 readings are experimental, uncalibrated indicators—not certified AQI measurements.
- Firebase's current demo write permissions are not suitable for public deployment.
- Prediction accuracy depends on sensor data quality and quantity.

## Future Work

Sensor calibration, historical data storage, CSV export, authenticated device communication and comparison with reference air-quality stations.

## Author

**G. Venkata Teja**  
Kalasalingam University

[LinkedIn](https://www.linkedin.com/in/teja-gandikota-5b6929374/)