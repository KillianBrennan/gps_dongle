# Wireless GPS dongle

NEO-6M GPS → ESP32-C3 SuperMini (0.42" OLED) → WiFi + BLE.

## Wiring

GPS: OpenPilot V8 GPS (u-blox NEO-6Q, patch antenna on the back), factory defaults
9600 baud NMEA. Its 4-pin socket: the pin without a series part is GND, the one whose
part has the wide trace to the regulator is 5V, the other two are TX/RX.

| V8 GPS | ESP32-C3 SuperMini |
|--------|--------------------|
| GND    | GND                |
| 5V     | 5V                 |
| TX     | GPIO21 (pin "TX")  |
| RX     | GPIO20 (pin "RX")  |

Yes, GPS TX lands on the pin labelled TX: the ESP32's pin matrix lets any pin be RX,
set in `include/config.h`. GPIO21 is the core's UART0 boot-log pin, so the firmware
`pinMode()`s it before starting UART1 on it.

The GY-GPS6MV2 / NEO-6M module that came first saw no satellites at the same window
(not caused by the ESP32's radios: tested with WiFi/BLE off); the V8 got a fix in minutes.

## Build / flash

    uv tool install platformio     # once
    pio run -t upload              # if the upload fails: hold BOOT, tap RST, release BOOT
    pio device monitor             # raw NMEA is echoed over USB too

Settings (SSIDs, ports, pins) are in `include/config.h`.

## Connecting

**WiFi:** join the `GPS-Dongle` network (password `gpsdongle`). Then:
- TCP: `192.168.4.1:10110` streams NMEA 0183 (up to 4 clients)
- UDP: broadcast on port 10110

If `STA_SSID` is set, the dongle also joins that network, and the same TCP/UDP service is available at its IP there.

Examples: OpenCPN (Connections → Network, TCP, 192.168.4.1:10110), QGIS GPS panel,
gpsd (`gpsd -N tcp://192.168.4.1:10110`), `nc 192.168.4.1 10110`.

**BLE:** device `GPS-Dongle`, Nordic UART Service. NMEA arrives as notifications on the TX characteristic. Anything written to RX is passed through to the GPS (e.g. UBX config commands). Note: the ESP32-C3 has no *classic* Bluetooth, so apps that expect a Bluetooth SPP GPS will not see it. Use WiFi for those.

## OLED

    FIX 7 10:16:08    fix (or ---), satellites in use, UTC time
     46.95488         latitude
      7.43364         longitude
    586m    W1 B0     altitude, WiFi TCP clients, BLE clients

"no data!" means no bytes are coming from the GPS. Check TX/RX wiring and power.
The blue LED blinks while searching for a fix and stays on once it has one.
