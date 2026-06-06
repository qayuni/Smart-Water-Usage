# 🚰 Smart Water Usage: IoT-Based Smart Water Monitoring & Automation System with Anti-Spike Algorithm

[![Platform](https://img.shields.io/badge/Platform-ESP32-blue?logo=espressif&logoColor=white)](https://www.espressif.com/en/products/socs/esp32)
[![Framework](https://img.shields.io/badge/Framework-Arduino-00979D?logo=arduino&logoColor=white)](https://www.arduino.cc/)
[![IoT Cloud](https://img.shields.io/badge/IoT%20Cloud-Antares-orange)](https://antares.id/)
[![MQTT Broker](https://img.shields.io/badge/MQTT--Broker-EMQX-green)](https://www.emqx.com/)

Smart Water Usage adalah solusi berbasis **Internet of Things (IoT)** menggunakan mikrokontroler **ESP32** untuk mendigitalisasi dan mengotomatisasi sistem manajemen air tandon skala rumah tangga (Kapasitas $\approx$ 1.775 Liter). Sistem ini mengintegrasikan pemantauan volume *real-time*, kalkulasi akumulasi konsumsi air harian harian (NTP Server), kendali kran digital jarak jauh via EMQX MQTT, serta sistem peringatan dini interaktif melalui **Telegram Bot**.

---

## 📑 Daftar Isi
1. [Arsitektur Aliran Data](#-arsitektur-aliran-data)
2. [Fitur Utama](#-fitur-utama)
3. [Spesifikasi Hardware & Pinout](#-spesifikasi-hardware--pinout)
4. [Skema Logika & Aturan Operasional](#-skema-logika--aturan-operasional)
5. [Panduan Instalasi](#-panduan-instalasi)
6. [Struktur Payload Data](#-struktur-payload-data)

---

## 🌐 Arsitektur Aliran Data

Sistem ini membagi transmisi data dan fungsionalitas kontrol ke dalam tiga saluran utama demi menjaga efisiensi bandwidth dan stabilitas respons alat:

<img width="3591" height="1927" alt="Arsitektur Diagram Smart Water Usage" src="https://github.com/user-attachments/assets/b8968650-1b32-4f47-98f3-aee30548bde7" />

* **Antares Cloud Platform**: Berfungsi sebagai pangkalan data utama (*Data Logger*) untuk menyimpan metrik performa air setiap 15 detik.
* **EMQX MQTT Broker**: Saluran *low-latency* khusus untuk mendengarkan perintah kontrol manual kran (Buka/Tutup/Auto) secara *real-time*.
* **Telegram Bot Platform**: Jalur komunikasi darurat satu arah (*Push Notification*) untuk mengirimkan alarm langsung ke ponsel pengguna saat air kritis.

---

## 🚀 Fitur Utama

### 1. Algoritma Filtrasi Stabil (Stable-Mode Ultrasonik)
* **🧠 Memori Jarak Valid Terakhir**: Jika sensor ultrasonik mengalami *timeout* atau eror pantulan (membaca 0 cm atau melompat ekstrem $>168\text{ cm}$), sistem secara otomatis mengabaikan nilai tersebut dan mengunci data ke pembacaan valid terakhir (`jarakTerakhirValid`).
* **📉 Pelindung Kebocoran Data (Noise Filter)**: Dilengkapi penentu `THRESHOLD_NOISE = 0.50 Liter`. Fluktuasi volume kecil akibat riak atau guncangan permukaan air tidak akan dihitung sebagai konsumsi air, sehingga grafik akumulasi harian dijamin akurat.

### 2. Otomatisasi & Kontrol Cerdas Kran
* **🛡️ Fail-Safe Protection (Water Level Switch)**: Sensor fisik pelampung diposisikan sebagai prioritas utama. Jika air menyentuh batas atas (tandon penuh), kran servo dipaksa mengunci pada sudut $90^\circ$ (TUTUP) dan mematikan mode manual guna mencegah air meluap.
* **🤖 Auto-Refill System**: Saat sistem berada dalam mode otomatis, kran servo akan membuka secara mandiri ($0^\circ$) jika air berada di bawah $500\text{ Liter}$ dan menutup kembali ($90^\circ$) jika kuantitas air sudah mencukupi.

### 3. Analisis Efisiensi Konsumsi
* **⏰ Reset Harian Otomatis**: Memanfaatkan sinkronisasi waktu presisi dari server `pool.ntp.org` (WITA / GMT+8). Sistem mendeteksi pergantian hari dan otomatis mereset variabel `penggunaanAir` menjadi 0.
* **📊 Klasifikasi Status**: Sistem secara cerdas mengelompokkan perilaku penggunaan air harian menjadi 3 kategori: **HEMAT** ($<70\text{ L}$), **NORMAL** ($70\text{ L} - 120\text{ L}$), dan **BOROS** ($>120\text{ L}$).

---

## 🛠️ Spesifikasi Hardware & Pinout

| Komponen Hardware | Pin ESP32 | Tipe Signal | Deskripsi Fungsi |
| :--- | :--- | :--- | :--- |
| **Sensor Ultrasonik (HC-SR04)** | `TRIG: 5` \| `ECHO: 18` | Digital Input/Output | Mengukur jarak permukaan air untuk hitung volume |
| **Water Level Switch** | `GPIO 34` | Digital Input | Sensor fisik interupsi pembatas tandon penuh |
| **Motor Servo (Kran)** | `GPIO 13` (PWM) | Digital Output | Penggerak mekanis katup kran air |
| **LED Indikator** | `GPIO 2` | Digital Output | Lampu peringatan lokal saat volume air kritis |

### 📐 Spesifikasi Geometri Wadah
* **Tinggi Maksimal Tandon ($T$):** $168.0\text{ cm}$
* **Jari-Jari Wadah ($r$):** $58.0\text{ cm}$
* **Konstanta Pi ($\pi$):** $3.14159265$
* **Rumus Volume Aktual:** $V = \frac{\pi \times r^2 \times (T - Jarak)}{1000}$ *(Hasil akhir dalam satuan **Liter**)*

---

## 📊 Skema Logika & Aturan Operasional

Sistem mengambil keputusan berdasarkan hierarki prioritas kondisi berikut ini:

<img width="2922" height="2999" alt="flowchart" src="https://github.com/user-attachments/assets/efbf2fb1-d5d7-4b68-8592-f1b200eaea35" />

---

## ⚙️ Panduan Instalasi

### 1. Prasyarat (Prerequisites)
Pastikan Arduino IDE Anda telah terinstal *board package* ESP32 dan memiliki library berikut:
* `AntaresESPMQTT`
* `PubSubClient` 
* `UniversalTelegramBot` 
* `ESP32Servo`
* `NTPClient`

### 2. Konfigurasi Firmware
Silakan sesuaikan kredensial di dalam file kode utama Anda menggunakan tabel parameter berikut:

| Parameter Kredensial | Deskripsi Pengisian |
| :--- | :--- |
| **ACCESSKEY** | Token akses akun dari console Antares IoT Anda |
| **WIFISSID** | Nama jaringan WiFi yang digunakan di lokasi |
| **PASSWORD** | Kata sandi jaringan WiFi Anda |
| **projectName** | Nama aplikasi proyek yang dibuat di platform Antares |
| **deviceName** | Nama device spesifik di dalam project Antares |
| **botToken** | HTTP API Token dari BotFather Telegram Anda |
| **chatId** | ID Chat Telegram personal/grup untuk menerima alert |

---

### 3. Kompilasi & Flash
1. Hubungkan ESP32 ke komputer menggunakan kabel data USB mikro/Type-C yang mendukung jalur data.
2. Pilih Board pada Arduino IDE: `Tools` > `Board` > `ESP32 Arduino` > `ESP32 Dev Module`.
3. Klik tombol **Upload** (->) dan tunggu hingga muncul pesan `Done uploading`.

---

## 📊 Struktur Payload Data (Antares)

Data dikirimkan ke platform Antares secara berkala setiap 15 detik menggunakan format JSON terstruktur sebagai berikut:

```json
{
  "waktu": "15:42:05",
  "volume": 1254.25,
  "penggunaan": 42.15,
  "efisiensi": "HEMAT",
  "servo_status": "TUTUP (OTOMATIS)",
  "water_level": "TIDAK PENUH"
}
