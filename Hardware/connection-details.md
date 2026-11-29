# Hardware Connection Details – Smart Walker

This document describes the complete electrical connections between the **ESP8266 NodeMCU**, **MPU6050**, **NEO-6M GPS module**, **SOS push button**, **Buzzer driver circuit**, and **ESP32-CAM** as configured in [`Firmware/SmartWalker_Main.ino`](../Firmware/SmartWalker_Main.ino).

![Smart Walker Circuit Diagram](circuit-diagram.png)

---

## 1. ESP8266 NodeMCU Pin Allocation Summary

| Firmware Macro | NodeMCU Pin | Direction / Type | Connected Module |
|---|---|---|---|
| `MPU_SDA` | `D2` (GPIO4) | I2C Data | MPU6050 `SDA` |
| `MPU_SCL` | `D1` (GPIO5) | I2C Clock | MPU6050 `SCL` |
| `GPS_RX` | `D5` (GPIO14) | SoftwareSerial RX | NEO-6M GPS `TX` |
| `GPS_TX` | `D0` (GPIO16) | SoftwareSerial TX (optional) | NEO-6M GPS `RX` |
| `SOS_PIN` | `D6` (GPIO12) | Digital Input (`INPUT_PULLUP`) | SOS Push Button |
| `BUZZER_PIN` | `D7` (GPIO13) | Digital Output (`HIGH` = ON) | NPN Buzzer Driver Base |

---

## 2. Module-by-Module Connections

### A. MPU6050 Accelerometer & Gyroscope (I2C)

| MPU6050 Pin | ESP8266 NodeMCU Pin | Notes |
|---|---|---|
| `VCC` | `3.3V` | Do not power with 5V if board lacks regulator |
| `GND` | `GND` | Common ground |
| `SDA` | `D2` (`GPIO4`) | I2C Data (`0x68` address) |
| `SCL` | `D1` (`GPIO5`) | I2C Clock (`100 kHz`) |

- Keep `AD0` unconnected or tied to `GND` so the I2C address remains `0x68`.
- Keep the walker upright during startup so the firmware calibrates the normal reference vector accurately.

---

### B. NEO-6M GPS Module (UART via SoftwareSerial)

| NEO-6M GPS Pin | ESP8266 NodeMCU Pin | Notes |
|---|---|---|
| `VCC` | `3.3V` or `5V` | Check your specific NEO-6M breakout regulator rating |
| `GND` | `GND` | Common ground |
| `TX` | `D5` (`GPIO14`) | Sends NMEA data at `9600` baud to ESP8266 |
| `RX` | `D0` (`GPIO16`) | Optional (only needed if sending commands to GPS) |

- Note: UART connections are crossed (`GPS TX` -> `ESP8266 RX / D5`).
- Place the GPS antenna facing upward with a clear view of the sky for faster satellite fixes.

---

### C. SOS Push Button

| Push Button Terminal | ESP8266 NodeMCU Pin | Notes |
|---|---|---|
| Terminal 1 | `D6` (`GPIO12`) | Configured with internal `INPUT_PULLUP` |
| Terminal 2 | `GND` | Active-LOW when pressed |

- **Short press** (released before `longPressSec`, default 2s): Triggers SOS alert & Telegram notification.
- **Long press** (held for `longPressSec` or longer): Mutes the buzzer.

---

### D. Buzzer & NPN Transistor Driver Circuit

| Signal / Node | Connection | Notes |
|---|---|---|
| Control input | `D7` (`GPIO13`) -> Base resistor (e.g., `1 kΩ`) -> NPN Base | `HIGH` activates buzzer (`BUZZER_ACTIVE HIGH`) |
| NPN Emitter | `GND` | Common ground with ESP8266 and power supply |
| Buzzer `+` | Regulated Buzzer Supply (`5V` or rated voltage) | According to buzzer rating |
| Buzzer `-` | NPN Collector | Switched to GND when `D7` is `HIGH` |

> **Important:** Do **not** drive a high-current buzzer directly from an ESP8266 GPIO pin. Always use an NPN transistor (e.g., `2N2222` or `BC547`) with a base current-limiting resistor (`1 kΩ`). Add a flyback diode (e.g., `1N4148` or `1N4007`) across the buzzer if using a magnetic/inductive buzzer.

---

### E. ESP32-CAM (Standalone Camera Module)

| ESP32-CAM Pin | Connection | Notes |
|---|---|---|
| `5V` | Regulated `5V` Power Supply | Must supply sufficient current (≥ 1A recommended for Wi-Fi + camera) |
| `GND` | `GND` | Power ground |

- The ESP32-CAM runs its own CameraWebServer sketch independently on the **same Wi-Fi network** as the ESP8266.
- Enter its stream URL (e.g., `http://<esp32-cam-ip>:81/stream`) in `Firmware/SmartWalker_Main.ino` or in the web dashboard / `/settings` page.

---

## 3. Power & Safety Guidelines

1. **Common Ground:** Ensure the ESP8266, MPU6050, GPS module, SOS button, and buzzer driver share a common `GND`.
2. **Regulated Supplies:** Use stable regulated `5V` / `3.3V` supplies capable of handling Wi-Fi TX current spikes on both ESP8266 and ESP32-CAM.
3. **Pre-Power Check:** Double-check polarity (`VCC`/`GND`) and I2C wiring (`SDA`/`SCL`) before powering on.
