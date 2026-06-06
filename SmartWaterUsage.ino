#include <AntaresESPMQTT.h>
#include <WiFi.h>
#include <PubSubClient.h> 
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ESP32Servo.h>
#include <NTPClient.h>
#include <WiFiUdp.h>

// =====================================================
// 1. KREDENSIAL & KONFIGURASI (TEMPLATE MODE)
// =====================================================
#define ACCESSKEY "MASUKKAN_ACCESS_KEY_ANTARES_ANDA"
#define WIFISSID "MASUKKAN_SSID_WIFI_ANDA"
#define PASSWORD "MASUKKAN_PASSWORD_WIFI_ANDA"

#define projectName "MASUKKAN_NAMA_PROJECT_ANTARES_ANDA"
#define deviceName "MASUKKAN_NAMA_DEVICE_ANTARES_ANDA"

const char* emqx_broker = "broker.emqx.io"; 
const int emqx_port = 1883;
const char* topicControl = "smartwater/control"; 

const char* botToken = "MASUKKAN_TOKEN_TELEGRAM_BOT_ANDA";
const char* chatId = "MASUKKAN_CHAT_ID_TELEGRAM_ANDA";

// =====================================================
// 2. PIN & KONSTANTA
// =====================================================
const int trigPin = 5;
const int echoPin = 18;
const int waterLevelPin = 34;
const int ledPin = 2;
const int servoPin = 13;

// DIMENSI TANDON NYATA
const float TINGGI_TANDON = 168.0;
const float JARI_JARI = 58.0;
const float PI_VAL = 3.14159265;

// Batas toleransi noise volume untuk tandon besar (diubah jadi 0.5 Liter atau 500 ml)
// Perubahan di bawah nilai ini akan dianggap sebagai noise/riak air belaka
const float THRESHOLD_NOISE = 0.50; 

// =====================================================
// 3. OBJEK & VARIABEL
// =====================================================
AntaresESPMQTT antares(ACCESSKEY);
WiFiClient netEMQX; 
PubSubClient emqxClient(netEMQX); 
WiFiClientSecure secured_client;
UniversalTelegramBot bot(botToken, secured_client);
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 28800);
Servo kranServo;

float volumeSekarang = 0;
float volumeSebelumnya = 0;
float penggunaanAir = 0;

float jarakTerakhirValid = 168.0; 

bool notifSent = false;
bool modeManual = false;
int targetServoPos = 90;

String statusPenuh = "";
String statusServo = "AUTO";
String statusEfisiensi = "HEMAT";
String formattedTime = "";
int hariSebelumnya = -1;

unsigned long lastAntares = 0;
unsigned long lastSerial = 0;
const long intervalAntares = 15000; 
const long intervalSerial = 2000;  

// =====================================================
// 4. CALLBACK EMQX (LOGIKA SUBSCRIBE)
// =====================================================
void emqxCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (int i = 0; i < length; i++) { message += (char)payload[i]; }

  Serial.println("\n--- PERINTAH DITERIMA (EMQX) ---");
  if (message == "1") {
    modeManual = true;
    targetServoPos = 0;
    statusServo = "BUKA (MANUAL)";
  } 
  else if (message == "0") {
    modeManual = true;
    targetServoPos = 90;
    statusServo = "TUTUP (MANUAL)";
  } 
  else if (message == "auto") {
    modeManual = false;
    statusServo = "AUTO";
  }
}

// =====================================================
// 5. RECONNECT EMQX
// =====================================================
void reconnectEMQX() {
  while (!emqxClient.connected()) {
    Serial.print("Menghubungkan ke EMQX...");
    String clientId = "ESP32_SmartWater_" + String(random(0xffff), HEX);
    if (emqxClient.connect(clientId.c_str())) {
      Serial.println("TERKONEKSI!");
      emqxClient.subscribe(topicControl);
    } else {
      Serial.print("GAGAL, rc=");
      Serial.print(emqxClient.state());
      delay(5000);
    }
  }
}

// =====================================================
// 6. SENSOR & HITUNG (SUDAH DIBAIKI SESUAI KODE 1)
// =====================================================
float bacaJarakRaw() {
  digitalWrite(trigPin, LOW); delayMicroseconds(2);
  digitalWrite(trigPin, HIGH); delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  
  long durasi = pulseIn(echoPin, HIGH, 30000);

  if (durasi == 0) {
    return -1.0; 
  }
  
  float hasil = durasi * 0.034 / 2;

  if (hasil > TINGGI_TANDON || hasil <= 0.5) {
    return -1.0;
  }
  return hasil;
}

float getFilteredJarak() {
  float total = 0;
  int pembacaanValid = 0;
  
  for (int i = 0; i < 5; i++) {
    float raw = bacaJarakRaw();
    if (raw > 0) {
      total += raw;
      pembacaanValid++;
    }
    delay(10);
  }
  
  if (pembacaanValid > 0) {
    jarakTerakhirValid = total / pembacaanValid;
    return jarakTerakhirValid;
  }
  
  return jarakTerakhirValid; 
}

float hitungVolume(float jarakSensor) {
  float tinggiAir = TINGGI_TANDON - jarakSensor;
  if (tinggiAir < 0) tinggiAir = 0;
  return (PI_VAL * JARI_JARI * JARI_JARI * tinggiAir) / 1000.0;
}

// =====================================================
// 7. SETUP
// =====================================================
void setup() {
  Serial.begin(115200);
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(waterLevelPin, INPUT);
  pinMode(ledPin, OUTPUT);

  antares.wifiConnection(WIFISSID, PASSWORD);
  antares.setMqttServer();

  emqxClient.setServer(emqx_broker, emqx_port);
  emqxClient.setCallback(emqxCallback);

  secured_client.setCACert(TELEGRAM_CERTIFICATE_ROOT);
  timeClient.begin();
  
  kranServo.attach(servoPin);
  kranServo.write(90);
  
  jarakTerakhirValid = TINGGI_TANDON;
  
  volumeSebelumnya = hitungVolume(getFilteredJarak());
  volumeSekarang = volumeSebelumnya;
  
  Serial.println("\n>>> SISTEM SMART WATER SIAP (STABLE MODE) <<<");
}

// =====================================================
// 8. LOOP
// =====================================================
void loop() {
  antares.checkMqttConnection();
  if (!emqxClient.connected()) { reconnectEMQX(); }
  emqxClient.loop(); 

  timeClient.update();
  formattedTime = timeClient.getFormattedTime();

  int hariSekarang = timeClient.getDay();
  if (hariSebelumnya != -1 && hariSekarang != hariSebelumnya) { penggunaanAir = 0; }
  hariSebelumnya = hariSekarang;

  float jarak = getFilteredJarak();
  
  volumeSekarang = hitungVolume(jarak);

  int waterLevelPhysical = digitalRead(waterLevelPin);

  // --- LOGIKA KONTROL SERVO ---
  if (waterLevelPhysical == HIGH) { 
    statusPenuh = "PENUH";
    statusServo = "TUTUP (PROTEKSI)";
    kranServo.write(90);
    modeManual = false;
  } 
  else {
    statusPenuh = "TIDAK PENUH";
    if (modeManual) {
      kranServo.write(targetServoPos);
    } 
    else {
      if (volumeSekarang < 500.0) {
        kranServo.write(0);
        statusServo = "BUKA (OTOMATIS)";
      } else {
        kranServo.write(90);
        statusServo = "TUTUP (OTOMATIS)";
      }
    }
  }

  if (volumeSebelumnya > volumeSekarang) {
    float selisih = volumeSebelumnya - volumeSekarang;
    
    if (selisih >= THRESHOLD_NOISE) {
      penggunaanAir += selisih;
      volumeSebelumnya = volumeSekarang;
    }
  } 
  else if (volumeSekarang > volumeSebelumnya) {
    volumeSebelumnya = volumeSekarang;
  }

  // --- PENENTUAN EFISIENSI ---
  if (penggunaanAir > 120.0) statusEfisiensi = "BOROS";
  else if (penggunaanAir < 70.0) statusEfisiensi = "HEMAT";
  else statusEfisiensi = "NORMAL";

  // --- TELEGRAM NOTIFIKASI ---
  if (volumeSekarang < 450.0) {
    digitalWrite(ledPin, HIGH);
    if (!notifSent) {
      bot.sendMessage(chatId, "⚠️ PERINGATAN AIR RENDAH\nVolume: " + String(volumeSekarang, 1) + " L", "");
      notifSent = true;
    }
  } else {
    digitalWrite(ledPin, LOW);
    notifSent = false;
  }

  // --- PUBLISH KE ANTARES ---
  if (millis() - lastAntares > intervalAntares) {
    antares.add("waktu", formattedTime);
    antares.add("volume", volumeSekarang);
    antares.add("penggunaan", penggunaanAir);
    antares.add("efisiensi", statusEfisiensi);
    antares.add("servo_status", statusServo);
    antares.add("water_level", statusPenuh);
    
    antares.publish(projectName, deviceName);
    Serial.println(">>> DATA + WAKTU TERKIRIM KE ANTARES <<<");
    lastAntares = millis();
  }

  // --- TAMPILAN SERIAL ---
  if (millis() - lastSerial > intervalSerial) {
    Serial.println("------------------------------------");
    Serial.print("Waktu       : "); Serial.println(formattedTime);
    Serial.print("Status Bak  : "); Serial.println(statusPenuh);
    Serial.print("Volume      : "); Serial.print(volumeSekarang, 2); Serial.println(" L");
    Serial.print("Penggunaan  : "); Serial.print(penggunaanAir, 2); Serial.println(" L");
    Serial.print("Efisiensi   : "); Serial.println(statusEfisiensi);
    Serial.print("Status Servo: "); Serial.println(statusServo);
    Serial.println("------------------------------------");
    lastSerial = millis();
  }
}