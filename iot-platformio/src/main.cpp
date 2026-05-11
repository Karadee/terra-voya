#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>

// ================= WIFI =================
const char* WIFI_SSID = "NAMA_WIFI_KAMU";
const char* WIFI_PASSWORD = "PASSWORD_WIFI_KAMU";

// ================= MQTT BROKER =================
const char* MQTT_BROKER = "broker.emqx.io";
const int MQTT_PORT = 1883;

// DEVICE_ID harus sama dengan DEVICE_ID di file index.html.
// Jika memakai broker publik, ganti menjadi unik agar tidak bentrok.
const char* DEVICE_ID = "terra-voya-device-01";

char TOPIC_DATA[96];
char TOPIC_CONTROL[96];
char TOPIC_STATUS[96];

// ================= PIN =================
#define SOIL_PIN 34
#define DHT_PIN 16
#define LDR_PIN 36
#define RELAY_PIN 25

// ================= DHT =================
#define DHTTYPE DHT22
DHT dht(DHT_PIN, DHTTYPE);

// ================= MQTT CLIENT =================
WiFiClient espClient;
PubSubClient mqttClient(espClient);

// ================= KALIBRASI SENSOR =================
int SOIL_DRY_RAW = 3000;
int SOIL_WET_RAW = 1300;
int SOIL_DRY_LIMIT_PERCENT = 35;

int LDR_LIGHT_LIMIT = 1500;

// Banyak relay aktif LOW.
// Kalau relay kamu ON/OFF terbalik, ubah menjadi false.
bool RELAY_ACTIVE_LOW = true;

// ================= TIMER =================
const unsigned long SENSOR_READ_INTERVAL = 3000;
const unsigned long MQTT_PUBLISH_INTERVAL = 3000;
const unsigned long AUTO_CHECK_INTERVAL = 10000;
const unsigned long WATERING_DURATION = 5000;

// ================= DATA SENSOR =================
float temperatureC = NAN;
float humidityValue = NAN;
bool dhtOK = false;

int soilRaw = 0;
int soilPercent = 0;
bool soilOK = true;
String soilStatus = "Tidak Terdeteksi";

int ldrRaw = 0;
String lightStatus = "Tidak Diketahui";

bool pumpRunning = false;
bool watered = false;
String pumpMode = "OFF";

unsigned long lastSensorRead = 0;
unsigned long lastMqttPublish = 0;
unsigned long lastAutoCheck = 0;
unsigned long pumpStartMillis = 0;
unsigned long lastWateredMillis = 0;
unsigned long lastMqttReconnect = 0;
unsigned long lastPrint = 0;

void setupTopics() {
  snprintf(TOPIC_DATA, sizeof(TOPIC_DATA), "terra-voya/%s/data", DEVICE_ID);
  snprintf(TOPIC_CONTROL, sizeof(TOPIC_CONTROL), "terra-voya/%s/control", DEVICE_ID);
  snprintf(TOPIC_STATUS, sizeof(TOPIC_STATUS), "terra-voya/%s/status", DEVICE_ID);
}

void setRelay(bool on) {
  if (RELAY_ACTIVE_LOW) {
    digitalWrite(RELAY_PIN, on ? LOW : HIGH);
  } else {
    digitalWrite(RELAY_PIN, on ? HIGH : LOW);
  }

  pumpRunning = on;
}

void startPump(const String& mode) {
  setRelay(true);
  pumpMode = mode;
  pumpStartMillis = millis();

  Serial.print("Pompa ON | Mode: ");
  Serial.println(mode);
}

void stopPump() {
  setRelay(false);
  pumpMode = "OFF";
  Serial.println("Pompa OFF");
}

int soilToPercent(int raw) {
  int percent = map(raw, SOIL_DRY_RAW, SOIL_WET_RAW, 0, 100);
  return constrain(percent, 0, 100);
}

bool isSoilSensorValid(int raw) {
  return raw > 50 && raw < 4050;
}

String getSoilStatus(int percent, bool valid) {
  if (!valid) {
    return "Tidak Terdeteksi";
  }

  if (percent < SOIL_DRY_LIMIT_PERCENT) {
    return "Kering";
  }

  return "Lembab";
}

String getLightStatus(int raw) {
  if (raw <= LDR_LIGHT_LIMIT) {
    return "Terang";
  }

  return "Gelap";
}

void readSensors() {
  unsigned long now = millis();

  if (now - lastSensorRead < SENSOR_READ_INTERVAL) {
    return;
  }

  lastSensorRead = now;

  soilRaw = analogRead(SOIL_PIN);
  soilOK = isSoilSensorValid(soilRaw);
  soilPercent = soilToPercent(soilRaw);
  soilStatus = getSoilStatus(soilPercent, soilOK);

  yield();

  ldrRaw = analogRead(LDR_PIN);
  lightStatus = getLightStatus(ldrRaw);

  yield();

  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (!isnan(h) && !isnan(t)) {
    humidityValue = h;
    temperatureC = t;
    dhtOK = true;
  } else {
    dhtOK = false;
  }

  yield();
}

void updatePumpLogic() {
  unsigned long now = millis();

  if (pumpRunning && now - pumpStartMillis >= WATERING_DURATION) {
    stopPump();
    watered = true;
    lastWateredMillis = now;
  }

  if (soilOK && soilStatus == "Lembab" && pumpRunning && pumpMode != "MANUAL") {
    stopPump();
  }

  if (now - lastAutoCheck >= AUTO_CHECK_INTERVAL) {
    lastAutoCheck = now;

    if (soilOK && soilStatus == "Kering" && !pumpRunning) {
      startPump("AUTO");
    }

    if (!soilOK && !pumpRunning) {
      startPump("BACKUP_TIMER");
    }
  }
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";

  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  Serial.print("Pesan MQTT diterima dari topic: ");
  Serial.println(topic);
  Serial.print("Isi pesan: ");
  Serial.println(message);

  if (String(topic) == String(TOPIC_CONTROL)) {
    if (message == "SIRAM") {
      if (!pumpRunning) {
        startPump("MANUAL");
      }
    }
  }
}

void connectMqtt() {
  if (mqttClient.connected()) {
    return;
  }

  unsigned long now = millis();

  if (now - lastMqttReconnect < 5000) {
    return;
  }

  lastMqttReconnect = now;

  Serial.println("Menghubungkan ke MQTT broker...");

  String clientId = "esp32-" + String(DEVICE_ID) + "-" + String(random(0xffff), HEX);

  bool connected = mqttClient.connect(
    clientId.c_str(),
    TOPIC_STATUS,
    0,
    true,
    "offline"
  );

  if (connected) {
    Serial.println("MQTT terhubung!");

    mqttClient.publish(TOPIC_STATUS, "online", true);
    mqttClient.subscribe(TOPIC_CONTROL);

    Serial.print("Topic data    : ");
    Serial.println(TOPIC_DATA);
    Serial.print("Topic control : ");
    Serial.println(TOPIC_CONTROL);
    Serial.print("Topic status  : ");
    Serial.println(TOPIC_STATUS);
  } else {
    Serial.print("MQTT gagal, rc=");
    Serial.println(mqttClient.state());
  }
}

void publishSensorData() {
  unsigned long now = millis();

  if (!mqttClient.connected()) {
    return;
  }

  if (now - lastMqttPublish < MQTT_PUBLISH_INTERVAL) {
    return;
  }

  lastMqttPublish = now;

  String tempValue = dhtOK ? String(temperatureC, 1) : "null";
  String humValue = dhtOK ? String(humidityValue, 1) : "null";

  String json = "{";
  json += "\"online\":true,";
  json += "\"deviceId\":\"" + String(DEVICE_ID) + "\",";
  json += "\"temperatureC\":" + tempValue + ",";
  json += "\"humidity\":" + humValue + ",";
  json += "\"dhtOK\":" + String(dhtOK ? "true" : "false") + ",";
  json += "\"soilRaw\":" + String(soilRaw) + ",";
  json += "\"soilPercent\":" + String(soilPercent) + ",";
  json += "\"soilOK\":" + String(soilOK ? "true" : "false") + ",";
  json += "\"soilStatus\":\"" + soilStatus + "\",";
  json += "\"ldrRaw\":" + String(ldrRaw) + ",";
  json += "\"lightStatus\":\"" + lightStatus + "\",";
  json += "\"pumpStatus\":\"" + String(pumpRunning ? "ON" : "OFF") + "\",";
  json += "\"pumpMode\":\"" + pumpMode + "\",";
  json += "\"watered\":" + String(watered ? "true" : "false") + ",";
  json += "\"lastWateredMillis\":" + String(lastWateredMillis) + ",";
  json += "\"deviceMillis\":" + String(millis());
  json += "}";

  mqttClient.publish(TOPIC_DATA, json.c_str(), true);

  Serial.println("Data dikirim ke MQTT:");
  Serial.println(json);
}

void printSensorData() {
  Serial.println();
  Serial.println("========== Terra-Voya MQTT ==========");

  Serial.print("WiFi        : ");
  Serial.println(WiFi.status() == WL_CONNECTED ? "Terhubung" : "Terputus");

  Serial.print("MQTT        : ");
  Serial.println(mqttClient.connected() ? "Terhubung" : "Terputus");

  Serial.print("DHT22       : ");
  if (dhtOK) {
    Serial.print(temperatureC, 1);
    Serial.print(" C | ");
    Serial.print(humidityValue, 1);
    Serial.println(" %");
  } else {
    Serial.println("Gagal membaca data");
  }

  Serial.print("Soil Raw    : ");
  Serial.println(soilRaw);

  Serial.print("Soil        : ");
  Serial.print(soilPercent);
  Serial.print(" % (");
  Serial.print(soilStatus);
  Serial.println(")");

  Serial.print("LDR Raw     : ");
  Serial.print(ldrRaw);
  Serial.print(" (");
  Serial.print(lightStatus);
  Serial.println(")");

  Serial.print("Pompa       : ");
  Serial.print(pumpRunning ? "ON" : "OFF");
  Serial.print(" | Mode: ");
  Serial.println(pumpMode);

  Serial.print("Sudah Siram : ");
  Serial.println(watered ? "Ya" : "Belum");

  Serial.print("Topic Data  : ");
  Serial.println(TOPIC_DATA);

  Serial.println("=====================================");
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  setupTopics();
  randomSeed(esp_random());

  pinMode(SOIL_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);
  pinMode(RELAY_PIN, OUTPUT);

  stopPump();
  dht.begin();

  analogReadResolution(12);
  analogSetPinAttenuation(SOIL_PIN, ADC_11db);
  analogSetPinAttenuation(LDR_PIN, ADC_11db);

  Serial.println();
  Serial.println("Menghubungkan ke WiFi...");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    yield();
  }

  Serial.println();
  Serial.println("WiFi terhubung!");
  Serial.print("IP ESP32: ");
  Serial.println(WiFi.localIP());

  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(1024);

  Serial.println("Terra-Voya MQTT siap berjalan.");
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    connectMqtt();
  }

  mqttClient.loop();

  readSensors();
  updatePumpLogic();
  publishSensorData();

  if (millis() - lastPrint >= 3000) {
    lastPrint = millis();
    printSensorData();
  }

  delay(10);
}
