// Wireless GPS dongle: NEO-6M -> ESP32-C3 -> WiFi (TCP/UDP NMEA) + BLE (Nordic UART)
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <TinyGPSPlus.h>
#include <NimBLEDevice.h>
#include "config.h"

// ---------- GPS ----------
HardwareSerial GPSSerial(1);
TinyGPSPlus gps;
char lineBuf[128];
size_t lineLen = 0;

// ---------- OLED ----------
U8G2_SSD1306_72X40_ER_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);

// ---------- WiFi ----------
WiFiServer tcpServer(NMEA_TCP_PORT);
WiFiClient tcpClients[MAX_TCP_CLIENTS];
WiFiUDP udp;

// ---------- BLE (Nordic UART Service) ----------
#define NUS_SERVICE "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define NUS_RX      "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define NUS_TX      "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"
NimBLECharacteristic *bleTx = nullptr;
volatile int bleClients = 0;

class ServerCB : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s, NimBLEConnInfo &info) override {
    bleClients++;
    // Ask for a bigger MTU-friendly, faster connection interval
    s->updateConnParams(info.getConnHandle(), 12, 24, 0, 400);
    NimBLEDevice::startAdvertising();  // allow more than one central
  }
  void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int) override {
    if (bleClients > 0) bleClients--;
    NimBLEDevice::startAdvertising();
  }
};

// Forward a few bytes written to BLE RX straight to the GPS (e.g. UBX config)
class RxCB : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
    std::string v = c->getValue();
    GPSSerial.write((const uint8_t *)v.data(), v.size());
  }
};

void setupBLE() {
  NimBLEDevice::init(BLE_NAME);
  NimBLEDevice::setMTU(247);
  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerCB());
  NimBLEService *svc = server->createService(NUS_SERVICE);
  bleTx = svc->createCharacteristic(NUS_TX, NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic *rx =
      svc->createCharacteristic(NUS_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rx->setCallbacks(new RxCB());
  svc->start();
  // 31-byte limit: flags + 128-bit service UUID fill the advertisement (21 B), so the
  // name goes into the scan response. Web Bluetooth filters match either.
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  NimBLEAdvertisementData advData, scanData;
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.addServiceUUID(NimBLEUUID(NUS_SERVICE));
  scanData.setName(BLE_NAME);
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);
  adv->start();
}

void setupWiFi() {
  bool sta = strlen(STA_SSID) > 0;
  WiFi.mode(sta ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP(AP_SSID, strlen(AP_PASS) ? AP_PASS : nullptr);
  if (sta) WiFi.begin(STA_SSID, STA_PASS);
  WiFi.setSleep(false);
  tcpServer.begin();
  tcpServer.setNoDelay(true);
}

int tcpClientCount() {
  int n = 0;
  for (auto &c : tcpClients) if (c && c.connected()) n++;
  return n;
}

void acceptClients() {
  WiFiClient incoming = tcpServer.accept();
  if (!incoming) return;
  for (auto &c : tcpClients) {
    if (!c || !c.connected()) {
      c.stop();
      c = incoming;
      c.setNoDelay(true);
      return;
    }
  }
  incoming.stop();  // full
}

// Send one complete NMEA sentence (including \r\n) to every consumer
void broadcastLine(const char *s, size_t n) {
  Serial.write((const uint8_t *)s, n);

  for (auto &c : tcpClients)
    if (c && c.connected()) c.write((const uint8_t *)s, n);

#if NMEA_UDP_PORT
  IPAddress bcast = WiFi.softAPIP();
  bcast[3] = 255;
  udp.beginPacket(bcast, NMEA_UDP_PORT);
  udp.write((const uint8_t *)s, n);
  udp.endPacket();
  if (WiFi.status() == WL_CONNECTED) {
    udp.beginPacket(WiFi.broadcastIP(), NMEA_UDP_PORT);
    udp.write((const uint8_t *)s, n);
    udp.endPacket();
  }
#endif

  if (bleClients > 0 && bleTx) {
    // Notifications are limited to MTU-3 bytes; chunk at 20 to be safe with any central
    const size_t chunk = 20;
    for (size_t i = 0; i < n; i += chunk) {
      bleTx->setValue((const uint8_t *)s + i, min(chunk, n - i));
      bleTx->notify();
    }
  }
}

void pumpGPS() {
  while (GPSSerial.available()) {
    char ch = GPSSerial.read();
    gps.encode(ch);
    if (ch == '$') lineLen = 0;  // resync on sentence start
    if (lineLen < sizeof(lineBuf) - 1) lineBuf[lineLen++] = ch;
    if (ch == '\n') {
      if (lineLen > 6 && lineBuf[0] == '$') broadcastLine(lineBuf, lineLen);
      lineLen = 0;
    }
  }
}

void drawOLED() {
  char l[4][16];
  bool fix = gps.location.isValid() && gps.location.age() < 3000;
  unsigned sats = gps.satellites.isValid() ? (unsigned)gps.satellites.value() : 0;
  char clock[9] = "--:--:--";
  if (gps.time.isValid() && gps.time.age() < 3000)
    snprintf(clock, sizeof clock, "%02d:%02d:%02d", gps.time.hour(), gps.time.minute(), gps.time.second());
  snprintf(l[0], sizeof l[0], "%s%2u %s", fix ? "FIX" : "---", sats, clock);
  if (fix) {
    snprintf(l[1], sizeof l[1], "%9.5f", gps.location.lat());
    snprintf(l[2], sizeof l[2], "%9.5f", gps.location.lng());
  } else {
    snprintf(l[1], sizeof l[1], "%s", gps.charsProcessed() ? "searching" : "no data!");
    l[2][0] = 0;
  }
  char alt[8] = "---m";
  if (fix && gps.altitude.isValid()) snprintf(alt, sizeof alt, "%dm", (int)lround(gps.altitude.meters()));
  char cl[8];
  snprintf(cl, sizeof cl, "W%d B%d", tcpClientCount(), (int)bleClients);
  snprintf(l[3], sizeof l[3], "%-*s%s", 14 - (int)strlen(cl), alt, cl);  // alt left, clients right

  oled.clearBuffer();
  oled.setFont(u8g2_font_5x8_tf);
  for (int i = 0; i < 4; i++) oled.drawStr(0, 9 + i * 10, l[i]);
  oled.sendBuffer();
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  // GPIO21 is registered to UART0 TX (boot log) in the Arduino core's peripheral
  // manager; pinMode() detaches it so UART1 can use it as RX.
  pinMode(GPS_RX_PIN, INPUT);
  pinMode(GPS_TX_PIN, OUTPUT);
  GPSSerial.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  Wire.begin(OLED_SDA, OLED_SCL);
  oled.begin();
  oled.setContrast(255);
  oled.clearBuffer();
  oled.setFont(u8g2_font_5x8_tf);
  oled.drawStr(0, 9, "GPS dongle");
  oled.drawStr(0, 19, "starting...");
  oled.sendBuffer();

  setupWiFi();
  setupBLE();
}

void loop() {
  pumpGPS();
  acceptClients();

  static uint32_t lastDraw = 0;
  if (millis() - lastDraw > 500) {
    lastDraw = millis();
    drawOLED();
    // LED: solid on with fix, blink while searching
    bool fix = gps.location.isValid() && gps.location.age() < 3000;
    digitalWrite(LED_PIN, fix ? LOW : !digitalRead(LED_PIN));
  }
  delay(1);
}
