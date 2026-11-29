# Smart Walker – IoT Smart Walking Frame

## 1. Project Overview

The **Smart Walker** is an IoT-based smart walking assistance and safety monitoring system designed for elderly people and individuals with mobility difficulties.

The system uses an **ESP8266 NodeMCU** as the main controller to monitor the walking frame's tilt condition, detect possible abnormal tilting, and provide emergency SOS alerts.

An **MPU6050** accelerometer and gyroscope sensor is used to measure the walking frame's orientation. A **NEO-6M GPS** module provides location information during emergencies.

An **ESP32-CAM** provides a live camera stream, while a web-based dashboard displays sensor information, GPS location, SOS status, and camera video.

When an emergency event occurs, the system activates a buzzer and sends a Telegram notification to the configured user.

## 2. Main Features

- Tilt monitoring using MPU6050.
- Possible fall / abnormal tilt detection.
- GPS-based location tracking.
- Emergency SOS push button.
- Audible buzzer alert.
- Telegram emergency notifications.
- Live camera streaming using ESP32-CAM.
- Web-based monitoring dashboard.
- Real-time sensor status updates.
- Wi-Fi connectivity.
- Configurable tilt threshold and alert timing.
- Dashboard settings for Wi-Fi, camera URL, and alert parameters.

## 3. Used Components

| No. | Component | Quantity | Purpose |
|---|---|---:|---|
| 1 | ESP8266 NodeMCU | 1 | Main controller |
| 2 | ESP32-CAM | 1 | Live camera streaming |
| 3 | MPU6050 | 1 | Tilt and orientation monitoring |
| 4 | NEO-6M GPS Module | 1 | GPS location tracking |
| 5 | Push Button | 1 | Emergency SOS input |
| 6 | Buzzer | 1 | Audible emergency alert |
| 7 | NPN Transistor / Driver | 1 | Buzzer switching |
| 8 | Resistors | As required | Driver circuit |
| 9 | Power Supply / Battery | As required | System power |
| 10 | Jumper Wires | As required | Circuit connections |
| 11 | Smart Walker Frame | 1 | Physical platform |

## 4. Hardware Connections

See [Hardware/connection-details.md](Hardware/connection-details.md) and [Hardware/circuit-diagram.png](Hardware/circuit-diagram.png) for full wiring details.

![Smart Walker Circuit Diagram](Hardware/circuit-diagram.png)

### A. ESP8266 NodeMCU – MPU6050

| MPU6050 Pin | ESP8266 Pin |
|---|---|
| VCC | 3.3V |
| GND | GND |
| SDA | D2 |
| SCL | D1 |

The MPU6050 measures the orientation of the walking frame. During startup, the system records its normal upright position as the reference position.

### B. ESP8266 NodeMCU – NEO-6M GPS

| GPS Pin | ESP8266 Pin |
|---|---|
| GPS TX | D5 |
| GPS RX | D0 (optional) |
| GND | GND |
| VCC | According to GPS module specifications |

The GPS module sends location data to the ESP8266 through SoftwareSerial.

### C. ESP8266 NodeMCU – SOS Push Button

| Push Button | ESP8266 |
|---|---|
| One terminal | D6 |
| Other terminal | GND |

The input uses the internal `INPUT_PULLUP` configuration.

- Short press: Activates SOS.
- Long press: Mutes the buzzer.

### D. ESP8266 NodeMCU – Buzzer

| Buzzer Driver Connection | Connection |
|---|---|
| Driver input | D7 |
| Driver GND | Common GND |
| Buzzer supply | According to buzzer rating |
| Buzzer output | Through the driver circuit |

The buzzer is controlled through a driver circuit. Do not connect a high-current buzzer directly to the ESP8266 GPIO.

### E. ESP32-CAM

The ESP32-CAM works as a separate camera controller.

- Connect the ESP32-CAM to a suitable regulated 5V supply.
- Connect it to the same Wi-Fi network used by the ESP8266.
- Configure its live stream URL in the Smart Walker dashboard.
- The dashboard displays the camera stream using the configured URL.

The ESP32-CAM and ESP8266 operate as separate Wi-Fi-connected devices.

## 5. Software and Technologies Used

| Software / Technology | Purpose |
|---|---|
| Arduino IDE | Microcontroller programming |
| ESP8266 Arduino Core | ESP8266 firmware |
| ESP32 Camera Firmware | Camera streaming |
| HTML | Dashboard structure |
| CSS | Dashboard design |
| JavaScript | Dashboard updates and browser alerts |
| Telegram Bot API | Emergency notifications |
| TinyGPSPlus Library | GPS data processing |
| ESP8266WebServer | Local web server |
| Wire Library | MPU6050 I2C communication |
| EEPROM | Saving system settings |

## 6. Working Principle

1. The system starts when the power supply is connected.
2. ESP8266 connects to the configured Wi-Fi network.
3. MPU6050 initializes and calibrates its reference position.
4. GPS continuously receives satellite information.
5. ESP8266 monitors the tilt angle of the walking frame.
6. If the measured tilt exceeds the configured threshold for the confirmation period, a tilt alert is activated.
7. The buzzer activates and a Telegram alert is sent.
8. When the SOS button is pressed briefly, an emergency SOS event is generated.
9. The system activates the buzzer and sends a Telegram notification.
10. GPS coordinates are included in the Telegram message when a valid GPS fix is available.
11. The web dashboard displays the system status and camera stream.

## 7. Step-by-Step Setup Guide

### Step 1 – Install Arduino IDE

1. Download and install Arduino IDE.
2. Open Arduino IDE.
3. Install the ESP8266 board package through Boards Manager.
4. Select **NodeMCU 1.0 (ESP-12E Module)**.

### Step 2 – Install Required Libraries

Install the following library:

- **TinyGPSPlus**

The ESP8266 Wi-Fi, web server, HTTP client, EEPROM, Wire, and SoftwareSerial libraries are provided by the relevant Arduino cores.

### Step 3 – Assemble the Hardware

1. Connect MPU6050 to ESP8266 using `D1` (SCL) and `D2` (SDA).
2. Connect the NEO-6M GPS module to the configured GPS UART pins (`D5` and optional `D0`).
3. Connect the SOS button to `D6` and `GND`.
4. Connect the buzzer driver input to `D7`.
5. Power the ESP32-CAM separately using a suitable regulated 5V supply.
6. Verify all wiring and common ground connections.

### Step 4 – Configure the Firmware

1. Open [Firmware/SmartWalker_Main.ino](Firmware/SmartWalker_Main.ino) in Arduino IDE.
2. Enter your Wi-Fi SSID (`DEFAULT_WIFI_SSID`).
3. Enter your Wi-Fi password (`DEFAULT_WIFI_PASSWORD`).
4. Enter your Telegram Bot Token (`TELEGRAM_BOT_TOKEN`).
5. Enter your Telegram Chat ID (`TELEGRAM_CHAT_ID`).
6. Check the ESP32-CAM stream URL (`DEFAULT_CAMERA_URL`).
7. Verify the pin configuration.

### Step 5 – Configure Telegram Bot

1. Open Telegram.
2. Search for `@BotFather`.
3. Create a new bot using `/newbot`.
4. Copy the bot token.
5. Open your newly created bot.
6. Press **Start** and send a message.
7. Obtain your Chat ID using the Telegram Bot API `getUpdates` endpoint.
8. Add the token and Chat ID to the firmware.
9. Keep the bot token private.

### Step 6 – Upload the Firmware

1. Connect ESP8266 NodeMCU to the computer through USB.
2. Select the correct board and COM port.
3. Click **Verify**.
4. Click **Upload**.
5. Open Serial Monitor at `115200` baud.
6. Check the Wi-Fi connection and dashboard IP address.

### Step 7 – Open the Dashboard

1. Connect your computer or mobile phone to the same Wi-Fi network.
2. Open the IP address displayed in Serial Monitor.
3. View the live system status.
4. Configure the ESP32-CAM stream URL.
5. Open the **Settings** page (`/settings`) to adjust system parameters.

### Step 8 – Test the System

1. Keep the walker upright during startup calibration.
2. Check the MPU6050 sensor status.
3. Test the tilt detection using a controlled and safe movement.
4. Press the SOS button briefly.
5. Check the buzzer operation.
6. Verify Telegram notifications.
7. Check GPS coordinates outdoors with a valid satellite fix.
8. Verify the ESP32-CAM live stream.
9. Check that the dashboard updates correctly.

## 8. Important Notes

- The ESP8266 and ESP32-CAM require suitable regulated power supplies.
- Use a transistor or suitable driver for the buzzer.
- GPS coordinates may not be available indoors or before a satellite fix.
- Browser notifications require browser permission and the dashboard to remain open.
- Telegram notifications require internet connectivity.
- The current MPU6050 implementation uses accelerometer-based relative tilt measurement. It is a prototype tilt-monitoring feature, not a certified human fall-detection system.
- Test all emergency functions safely before practical use.

## 9. Future Scope

- Advanced fall detection using sensor fusion.
- Mobile application integration.
- Cloud-based health and activity monitoring.
- Battery level monitoring.
- Voice-based emergency assistance.
- Improved GPS tracking and geofencing.
- Additional safety sensors.
- Dedicated caregiver monitoring system.

## 10. Project Purpose

The main objective of this project is to improve walking assistance and emergency awareness through IoT technology, sensor monitoring, GPS tracking, and remote notifications.

**Project Name:** Smart Walker – IoT Smart Walking Frame  
**Main Controller:** ESP8266 NodeMCU  
**Camera Controller:** ESP32-CAM  
**Communication:** Wi-Fi and Telegram Bot API

## Repository Structure

```text
Smart-Walker-IoT/
│
├── README.md
│
├── Firmware/
│   └── SmartWalker_Main.ino
│
├── Hardware/
│   ├── circuit-diagram.png
│   └── connection-details.md
│
└── Images/
    └── (Add project-front.jpg, project-dashboard.jpg, project-working.jpg)
```
