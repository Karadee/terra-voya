# Terra-Voya IoT + GitHub Pages + MQTT

Website:
- index.html

Kode ESP32 PlatformIO:
- iot-platformio/platformio.ini
- iot-platformio/src/main.cpp

## Alur sistem

Sensor → ESP32 → MQTT Broker → Website GitHub Pages

Tombol siram:
Website → MQTT Broker → ESP32 → Relay Pompa

## Yang harus diubah

Di iot-platformio/src/main.cpp:
- WIFI_SSID
- WIFI_PASSWORD

Pastikan DEVICE_ID di ESP32 sama dengan DEVICE_ID di index.html.

## Upload ESP32

1. Buka VS Code.
2. Open Folder: iot-platformio.
3. Build.
4. Upload.
5. Buka Serial Monitor 115200.
6. Pastikan muncul MQTT terhubung dan data dikirim ke MQTT.

## Upload website ke GitHub Pages

1. Buat repository GitHub.
2. Upload file index.html dan folder iot-platformio.
3. Pastikan index.html ada di root repository.
4. Masuk Settings → Pages.
5. Source: Deploy from a branch.
6. Branch: main.
7. Folder: /root.
8. Save.
