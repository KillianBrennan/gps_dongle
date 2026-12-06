#pragma once

// ---- Wiring (ESP32-C3 SuperMini) ----
// OpenPilot V8 GPS (u-blox NEO-6Q, factory defaults: 9600 baud NMEA)
// GPS TX  -> GPIO21 (board pin "TX" -- crossed, the ESP32 pin matrix doesn't care)
// GPS RX  -> GPIO20 (board pin "RX")
// GPS 5V  -> 5V
// GPS GND -> GND
#define GPS_RX_PIN   21
#define GPS_TX_PIN   20
#define GPS_BAUD     9600

// Built-in 0.42" OLED (SSD1306 72x40)
#define OLED_SDA     5
#define OLED_SCL     6

#define LED_PIN      8      // blue LED, active LOW

// ---- WiFi ----
// The dongle always opens its own access point.
#define AP_SSID      "GPS-Dongle"
#define AP_PASS      "gpsdongle"   // min 8 chars, "" for open

// Optionally also join an existing network (leave STA_SSID "" to disable).
#define STA_SSID     ""
#define STA_PASS     ""

#define NMEA_TCP_PORT 10110
#define NMEA_UDP_PORT 10110   // broadcast; set 0 to disable
#define MAX_TCP_CLIENTS 4

// ---- BLE ----
#define BLE_NAME     "GPS-Dongle"
