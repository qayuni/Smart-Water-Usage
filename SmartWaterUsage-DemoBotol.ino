//CODE DEMONSTRASI Smart Water Usage Menggunakan Botol Kecil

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

// UKURAN CUP BESAR ES TEH
const float TINGGI_TANDON = 16.0;   
const float JARI_JARI = 4.5;        
const float PI_VAL = 3.14159265;

// Batas toleransi noise volume (10 ml atau 0.01 Liter)
// Perubahan di bawah nilai ini dianggap sebagai noise riak air
const float THRESHOLD_NOISE = 0.01; 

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

float jarakTerakhirValid = 8.0; 

bool notifSent = false;
bool modeManual = false;

int targetServoPos = 0;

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
// 4. CALLBACK EMQX
// =====================================================
void emqxCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  Serial.println("\n--- PERINTAH DITERIMA (EMQX) ---");
  if (message == "1") {
    modeManual = true;
    targetServoPos = 90;
    statusServo = "BUKA (MANUAL)";
  } 
  else if (message == "90") { //
    modeManual = true;
    targetServoPos = 0;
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
      Serial.println(emqxClient.state());
      delay(5000);
    }
  }
}

// =====================================================
// 6. SENSOR & HITUNG (DENGAN FILTER ANTI-ERROR & NOISE)
// =====================================================
float bacaJarakRaw() {
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  // Batasi timeout pulseIn di 30000 mikrodetik
  long durasi = pulseIn(echoPin, HIGH, 30000);
  float hasil;

  if (durasi == 0) {
    return -1.0;
  } else {
    hasil = durasi * 0.034 / 2;
  }

  if (hasil > TINGGI_TANDON || hasil <= 0.1) {
    return -1.0; 
  }
  return hasil;
}

float bacaJarakFiltered() {
  float total = 0;
  int count = 0;
  
  for (int i = 0; i < 5; i++) {
    float raw = bacaJarakRaw();
    if (raw > 0) {
      total += raw;
      count++;
    }
    delay(10);
  }
  
  if (count > 0) {
    jarakTerakhirValid = total / count;
    return jarakTerakhirValid;
  }

  return jarakTerakhirValid; 
}

float hitungVolume(float jarakSensor) {
  float tinggiAir = TINGGI_TANDON - jarakSensor;
  if (tinggiAir < 0) {
    tinggiAir = 0;
  }
  float volume = (PI_VAL * JARI_JARI * JARI_JARI * tinggiAir) / 1000.0;
  return volume;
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

  // WIFI + ANTARES
  antares.wifiConnection(WIFISSID, PASSWORD);
  antares.setMqttServer();

  // EMQX
  emqxClient.setServer(emqx_broker, emqx_port);
  emqxClient.setCallback(emqxCallback);

  // TELEGRAM
  secured_client.setCACert(TELEGRAM_CERTIFICATE_ROOT);

  // NTP
  timeClient.begin();

  // SERVO
  kranServo.attach(servoPin);
  kranServo.write(0); //

  // Inisialisasi awal nilai tengah untuk cadangan jika saat dinyalakan sensor langsung error
  jarakTerakhirValid = TINGGI_TANDON; 

  // VOLUME INISIALISASI AWAL
  volumeSebelumnya = hitungVolume(bacaJarakFiltered());
  volumeSekarang = volumeSebelumnya;

  Serial.println("\n>>> SISTEM SMART WATER SIAP <<<");
}

// =====================================================
// 8. LOOP
// =====================================================
void loop() {
  antares.checkMqttConnection();
  if (!emqxClient.connected()) {
    reconnectEMQX();
  }
  emqxClient.loop();

  // =====================================================
  // UPDATE WAKTU
  // =====================================================
  timeClient.update();
  formattedTime = timeClient.getFormattedTime();

  int hariSekarang = timeClient.getDay();
  if (hariSebelumnya != -1 && hariSekarang != hariSebelumnya) {
    penggunaanAir = 0;
  }
  hariSebelumnya = hariSekarang;

  // =====================================================
  // BACA SENSOR (SUDAH DI-FILTER AMAN DARI NILAI 0)
  // =====================================================
  float jarak = bacaJarakFiltered();
  volumeSekarang = hitungVolume(jarak);

  int waterLevelPhysical = digitalRead(waterLevelPin);

  // =====================================================
  // LOGIKA SERVO
  // =====================================================
  if (waterLevelPhysical == HIGH) {
    statusPenuh = "PENUH";
    statusServo = "TUTUP (PROTEKSI)";
    kranServo.write(0); 
    modeManual = false;
  } 
  else {
    statusPenuh = "TIDAK PENUH";
    if (modeManual) {
      kranServo.write(targetServoPos);
    } 
    else {
      if (volumeSekarang < 0.3) {
        kranServo.write(90);
        statusServo = "BUKA (OTOMATIS)";
      } 
      else {
        kranServo.write(0);
        statusServo = "TUTUP (OTOMATIS)";
      }
    }
  }

  // =====================================================
  // LOGIKA AKUMULASI PENGGUNAAN AIR NYATA (SUDAH DIKUNCI)
  // =====================================================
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

  // =====================================================
  // STATUS EFISIENSI
  // =====================================================
  if (penggunaanAir > 1.5) {
    statusEfisiensi = "BOROS";
  } 
  else if (penggunaanAir < 0.5) {
    statusEfisiensi = "HEMAT";
  } 
  else {
    statusEfisiensi = "NORMAL";
  }

  // =====================================================
  // LED + TELEGRAM
  // =====================================================
  if (volumeSekarang < 0.25) {
    digitalWrite(ledPin, HIGH);
    if (!notifSent) {
      bot.sendMessage(
        chatId,
        "⚠️ PERINGATAN AIR RENDAH\nVolume: " + 
        String(volumeSekarang, 2) + " Liter",
        ""
      );
      notifSent = true;
    }
  } 
  else {
    digitalWrite(ledPin, LOW);
    notifSent = false;
  }

  // =====================================================
  // PUBLISH KE ANTARES
  // =====================================================
  if (millis() - lastAntares > intervalAntares) {
    antares.add("waktu", formattedTime);
    antares.add("volume", volumeSekarang);
    antares.add("penggunaan", penggunaanAir);
    antares.add("efisiensi", statusEfisiensi);
    antares.add("servo_status", statusServo);
    antares.add("water_level", statusPenuh);

    antares.publish(projectName, deviceName);
    Serial.println(">>> DATA TERKIRIM KE ANTARES <<<");
    lastAntares = millis();
  }

  // =====================================================
  // SERIAL MONITOR
  // =====================================================
  if (millis() - lastSerial > intervalSerial) {
    Serial.println("------------------------------------");
    Serial.print("Waktu         : "); Serial.println(formattedTime);
    Serial.print("Status Cup    : "); Serial.println(statusPenuh);
    Serial.print("Volume Air    : "); Serial.print(volumeSekarang, 2); Serial.println(" Liter");
    Serial.print("Penggunaan    : "); Serial.print(penggunaanAir, 2); Serial.println(" Liter");
    Serial.print("Efisiensi     : "); Serial.println(statusEfisiensi);
    Serial.print("Status Servo  : "); Serial.println(statusServo);
    Serial.println("------------------------------------");
    lastSerial = millis();
  }
}