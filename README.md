# EMSv3 (Energy Management System) untuk ELBI BESS

Firmware ESP32 yang membaca data **BMS** (baterai) dan **inverter**, menampilkannya ke aplikasi lewat **Bluetooth Low Energy (BLE)**, dan mengirimnya ke server lewat **MQTT** dalam format **CBOR**.

> Versi ini ditujukan untuk BMS **LV (Low Voltage)**.

## Daftar Isi

- [Fitur](#fitur)
- [Arsitektur](#arsitektur)
- [Perangkat Keras](#perangkat-keras)
- [Struktur Proyek](#struktur-proyek)
- [Instalasi](#instalasi)
- [Konfigurasi](#konfigurasi)
- [Cara Penggunaan](#cara-penggunaan)
- [Protokol BLE](#protokol-ble)
- [Data MQTT](#data-mqtt)
- [Panduan Pengembangan](#panduan-pengembangan)
- [Keterbatasan dan Roadmap](#keterbatasan-dan-roadmap)
- [Troubleshooting](#troubleshooting)

## Fitur

- Membaca data BMS: SOC, SOH, tegangan dan arus pack, tegangan sel, suhu, dan kode error.
- Membaca dan menulis parameter proteksi BMS, serta reset SOC dan reset BMS dari aplikasi.
- Membaca data inverter lewat Modbus RTU (RS485): baterai, grid, beban, solar, dan generator.
- Konfigurasi WiFi lewat halaman web (Access Point), tanpa perlu flash ulang.
- Publikasi data ke broker MQTT setiap 10 detik.

## Arsitektur

```mermaid
flowchart LR
    BMS[BMS] <-- "UART 9600" --> ESP[ESP32]
    INV[Inverter] <-- "RS485 Modbus RTU" --> ESP
    APP[Aplikasi HP] <-- "BLE (JSON)" --> ESP
    ESP -- "WiFi + MQTT (CBOR)" --> SRV[Server]
```

`loop()` di `src/main.cpp` menjalankan semua modul secara bergantian: WiFi, BLE, BMS, inverter, lalu publikasi MQTT. Karena semuanya berbagi satu loop, hindari `delay()` atau proses *blocking* yang lama saat menambah fitur.

## Perangkat Keras

- ESP32 dengan **flash 16 MB**
- Modul transceiver RS485 (untuk inverter)
- BMS dengan komunikasi UART
- Inverter yang didukung (lihat tabel di bawah)

### Wiring

| Fungsi | Pin ESP32 | Keterangan |
|---|---|---|
| BMS RX | GPIO 16 | Ke TX BMS (UART2) |
| BMS TX | GPIO 17 | Ke RX BMS (UART2) |
| RS485 RX | GPIO 19 | Ke RO transceiver (UART1) |
| RS485 TX | GPIO 18 | Ke DI transceiver (UART1) |
| RS485 DE/RE | GPIO 21 | DE dan RE digabung |

Kedua jalur memakai 9600 baud. Pastikan GND tersambung dan level tegangan sinyal aman untuk ESP32 (3,3 V).

### Inverter yang Didukung

| Model | Makro di `config.h` | Mode operasi | Setting TOU | Catatan |
|---|---|---|---|---|
| Deye 5 kW | `INVERTER_MODEL_DEYE5KW` | Belum | Baca saja | Default |
| Deye 15 kW (3 fasa) | `INVERTER_MODEL_DEYE15KW` | Belum | Belum | |
| HFP Zamdon 3,6 kW | `INVERTER_MODEL_ZAMDON` | Ya | Tidak tersedia | Tidak ada data generator |

## Struktur Proyek

<img width="937" height="807" alt="image" src="https://github.com/user-attachments/assets/8e2430f0-b25c-4103-96f8-5899caca61c3" />

```
EMSv3/
├── include/
│   ├── config.h               # Jumlah sel, model dan jumlah inverter
│   ├── credentialsExample.h   # Template kredensial
│   ├── bms.h, bmsUart.h       # BMS
│   ├── inverter*.h, rs485.h   # Inverter
│   ├── ble.h, wifiManager.h   # BLE dan WiFi
│   └── mqttManager.h, cborManager.h, ESP32MQTTClient.h
├── src/
│   ├── main.cpp               # Titik masuk dan alur utama
│   ├── bms.cpp, bmsUart.cpp   # Protokol BMS
│   ├── inverterManager.cpp    # Pemilih driver inverter
│   ├── inverter<Model>.cpp    # Driver per model
│   ├── ble.cpp                # Server BLE
│   ├── wifiManager.cpp        # WiFi dan halaman setup
│   ├── mqttManager.cpp        # Koneksi dan publish MQTT
│   ├── cborManager.cpp        # Penyusun payload CBOR
│   ├── ESP32MQTTClient.cpp    # Library MQTT (disertakan di repo)
│   ├── rs485.cpp              # Komunikasi RS485
│   └── uart.cpp               # Kode lama, belum dipakai
├── partitions/ems_16MB.csv    # Tabel partisi
└── platformio.ini
```

## Instalasi

### 1. Siapkan alat

Pasang [VS Code](https://code.visualstudio.com/) dengan ekstensi [PlatformIO](https://platformio.org/install/ide?install=vscode), atau PlatformIO CLI.

### 2. Clone repository

```bash
git clone https://github.com/Icanacid/EMSv3.git
cd EMSv3
```

### 3. Buat file kredensial

```bash
cp include/credentialsExample.h include/credentials.h
```

Isi `include/credentials.h`, contohnya:

```cpp
#define DEVICE_ID "aio7.2kwh-001"  // perlu diubah sesuai device, misal: "aio7.2kwh-001", "bess16kwh-001
#define BLE_DEVICE_NAME "elbi-ble-" DEVICE_ID

#define SERVER_URL       "broker.example.com"  // tanpa "mqtt://"
#define SERVER_PORT      1883                  // angka, TANPA tanda kutip

#define SERVER_AUTH_USER "user"
#define SERVER_AUTH_PASS "password"

#define SERVER_PUB_TOPIC "bess/sensor-dev"
#define SERVER_SUB_TOPIC "bess/setting/" DEVICE_ID

#define SERVER_CLIENT_ID "elbi-bess-" DEVICE_ID             // harus unik per perangkat
#define INVERTER_ID      "elbi-inv-" DEVICE_ID
#define BATTERY_ID       "elbi-bat-" DEVICE_ID
```

`credentials.h` sudah masuk `.gitignore`. **Jangan commit file ini.**

### 4. Sesuaikan konfigurasi

Atur jumlah sel dan model inverter di `include/config.h`, lalu sesuaikan `DEVICE_ID` di `include/credentials.h`. Penjelasannya ada di [Konfigurasi](#konfigurasi).

### 5. Build dan upload

```bash
pio run                  # build
pio run -t upload        # upload ke ESP32
pio device monitor       # serial monitor (115200)
```

## Konfigurasi

### Isi `config.h`

```cpp
// #define DEBUG

#define MAX_CELL 8      // jumlah sel: 8 atau 16
// #define MAX_CELL 16

// #define INVERTER_MODEL_ZAMDON
#define INVERTER_MODEL_DEYE5KW
// #define INVERTER_MODEL_DEYE15KW
// #define INVERTER_MODEL_LUXPOWER   // tidak digunakan
#define INVERTER_COUNT 1

#define CELL_PER_FRAME 16
```

| Makro | Fungsi |
|---|---|
| `DEBUG` | Uncomment untuk menampilkan log detail di serial monitor |
| `MAX_CELL` | Jumlah sel baterai, `8` atau `16` |
| `INVERTER_MODEL_*` | Merk/tipe inverter yang dipakai |
| `INVERTER_COUNT` | Jumlah inverter di bus RS485 |
| `CELL_PER_FRAME` | Jumlah sel per frame data BMS, biarkan `16` |

### Jumlah sel

Sesuaikan `MAX_CELL` dengan susunan baterai, termasuk pada BESS AIO yang bisa 8 atau 16 sel. Aktifkan **satu baris saja**.

```cpp
#define MAX_CELL 8      // baterai 8 sel
// #define MAX_CELL 16
```

### Penamaan perangkat: BESS AIO dan BESS biasa

Nama perangkat diatur lewat `DEVICE_ID` di `include/credentials.h` (bukan di `config.h`). Untuk **BESS AIO**, awali dengan `aio`:

```cpp
// BESS AIO
#define DEVICE_ID "aio7.2kwh-001"

// BESS biasa (tanpa awalan "aio")
// #define DEVICE_ID "001"
```

Sesuaikan kapasitas dan nomor urut dengan unitnya. `DEVICE_ID` dipakai pada nama Access Point WiFi (`ESP32-Setup-aio7.2kwh-001`), serta pada `INVERTER_ID` dan `BATTERY_ID` jika ditulis seperti contoh di bagian Instalasi. Batasi panjangnya maksimal 20 karakter karena nama WiFi maksimal 32 karakter.

`BLE_DEVICE_NAME` dan `SERVER_CLIENT_ID` diatur terpisah, jadi ubah juga jika perlu.

### Memilih inverter

Uncomment **satu** model yang dipakai dan beri komentar (`//`) pada model lainnya. Contoh untuk Zamdon:

```cpp
#define INVERTER_MODEL_ZAMDON
// #define INVERTER_MODEL_DEYE5KW
// #define INVERTER_MODEL_DEYE15KW
```

Setelah mengubah konfigurasi, build dan upload ulang firmware.

Jika inverter lebih dari satu, atur Modbus slave ID-nya berurutan mulai dari 1. ID pada data MQTT menjadi `INVERTER_ID-01`, `-02`, dan seterusnya.

## Cara Penggunaan

### Menghubungkan ke WiFi

1. Nyalakan perangkat. Jika belum ada WiFi tersimpan, ESP32 membuat Access Point:
   - SSID: `ESP32-Setup-<DEVICE_ID>`
   - Password: `12345678`
2. Sambungkan HP atau laptop ke AP tersebut.
3. Buka `http://192.168.4.1` di browser.
4. Isi SSID dan password WiFi, lalu tekan **Save**. Perangkat akan restart.

Jika koneksi gagal 3 kali (10 detik per percobaan), perangkat kembali ke mode AP. Selama tidak ada klien yang tersambung ke AP, perangkat mencoba WiFi tersimpan lagi setiap 60 detik.

### Memantau lewat BLE

1. Buka aplikasi BLE (aplikasi pendamping, atau nRF Connect untuk pengujian).
2. Sambungkan ke perangkat bernama `BLE_DEVICE_NAME`.
3. Aktifkan **notify** pada karakteristik `FFE2`. Data dikirim setiap 1 detik.

## Protokol BLE

| Item | UUID | Fungsi |
|---|---|---|
| Service | `0000FFE0-0000-1000-8000-00805F9B34FB` | Service utama |
| RX | `0000FFE1-...` | Aplikasi menulis perintah |
| TX | `0000FFE2-...` | ESP32 mengirim data (notify/read) |

### Data dari ESP32

JSON dikirim dalam beberapa potongan (*chunk*), jadi aplikasi harus menggabungkannya sampai lengkap.

```json
{
  "serial_number": "0001ABCD",
  "soc": 80,
  "voltage": 26.40,
  "current": 5.20,
  "temperature": 30.00,
  "error_code": 0,
  "cell_voltage": [3300, 3301, 3299, 3300, 3302, 3300, 3298, 3300],
  "settings": {
    "ovp": 3650, "ovr": 3450, "uvp": 2800, "uvr": 2900,
    "occ": 50, "docc": 1, "ocd": 100, "docd": 1,
    "otb": 47, "otbr": 42, "otm": 90, "otmr": 80,
    "cap": 100, "shunt": 0.50, "bal_min": 3300, "bal_dif": 10, "sleep": 7
  }
}
```

### Perintah ke ESP32

| Perintah | Fungsi |
|---|---|
| `{"cmd":1}` | Reset SOC |
| `{"cmd":2}` | Reset BMS |
| `{"ovp":3600,"ovr":3450}` | Ubah parameter BMS |

Aturan format:

- Setiap perintah diakhiri `}` atau baris baru, maksimal 511 karakter.
- JSON harus **datar** (tanpa objek bersarang).
- **Jangan beri spasi** antara nama key dan `:`. Untuk `cmd`, tulis persis seperti contoh.
- Parameter hanya ditulis jika parameter BMS sudah berhasil dibaca. Key yang tidak dikirim memakai nilai terakhir dari BMS.

| Key | Arti | Satuan |
|---|---|---|
| `ovp` / `ovr` | Batas overvoltage sel / pemulihan | mV (kelipatan 10) |
| `uvp` / `uvr` | Batas undervoltage sel / pemulihan | mV (kelipatan 10) |
| `occ` / `docc` | Batas arus charge / delay | A / detik |
| `ocd` / `docd` | Batas arus discharge / delay | A / detik |
| `otb` / `otbr` | Batas suhu baterai / pemulihan | °C |
| `otm` / `otmr` | Batas suhu master / pemulihan | °C |
| `cap` | Kapasitas baterai | Ah |
| `shunt` | Resistansi shunt | mΩ |
| `bal_min` | Tegangan minimum balancing | mV (kelipatan 20) |
| `bal_dif` | Selisih tegangan untuk balancing | mV |
| `sleep` | Waktu sleep | hari |

> ⚠️ **Perhatian:** nilai yang ditulis ke BMS **belum divalidasi**, dan BLE belum memakai autentikasi. Nilai yang salah bisa menonaktifkan proteksi baterai. Kirim hanya nilai yang sesuai datasheet sel, dan batasi akses fisik di sekitar perangkat.

## Data MQTT

- Broker: `mqtt://SERVER_URL:SERVER_PORT` (tanpa TLS)
- Topik: `SERVER_PUB_TOPIC`
- Format: CBOR, QoS 1, setiap 10 detik

Struktur payload (ditampilkan sebagai JSON agar mudah dibaca):

```jsonc
{
  "device_id": "ems-001",           // SERVER_CLIENT_ID
  "status": 0,
  "inverter": [{
    "inverter_id": "elbi-inv-001",
    "operation_mode": "load_first",  // bisa kosong jika driver belum mendukung
    "error_code": ["F35", "W31"],
    "battery":   { "power", "energy_charge", "energy_discharge", "voltage", "timestamp" },
    "generator": { "power", "energy", "voltage", "timestamp" },
    "grid":      { "power", "power_each[3]", "energy", "energy_total", "voltage[3]", "current[3]", "freq", "timestamp" },
    "load":      { "power", "power_each[3]", "energy", "energy_total", "voltage[3]", "current[3]", "freq", "timestamp" },
    "solar":     { "power", "power_each[6]", "energy", "energy_total", "voltage[6]", "current[6]", "timestamp" },
    "setting":   { "tou_enable", "days{monday..sunday}", "slots[6]{start,end,power,soc,grid_charge}" }
  }],
  "bms": [{
    "battery_id": "elbi-bat-001",
    "soc": 80, "soh": 100, "vpack": 26.4, "ipack": 5.2,
    "cell_voltage": [],   // selalu 16 elemen
    "temp": [],           // [mosfet, suhu1, suhu2, suhu3]
    "error_code": 0
  }],
  "container": { "hvac_id": "HVAC-002", "hvac_temp": 25.0 }  // masih data dummy
}
```

Field yang tidak didukung driver dikirim sebagai `0` atau string kosong, jadi `0` tidak selalu berarti hasil pengukuran. Jika inverter tidak merespons, `error_code` berisi `COMM_TIMEOUT`.

## Panduan Pengembangan

### Menambah merk atau tipe inverter baru

<img width="734" height="627" alt="image" src="https://github.com/user-attachments/assets/7af12f0f-807d-4520-8b8a-8c67cd21b819" />

Cukup buat sepasang file driver baru, lalu daftarkan agar bisa dipilih di `config.h`. Contoh di bawah memakai nama `Abc`.

**1. Buat dua file** sesuai nama inverter:

```
include/inverterAbc.h
src/inverterAbc.cpp
```

Salin dari driver Zamdon atau Deye yang paling mirip, lalu ganti include guard, makro model, prefix pengaturan (misalnya `ZAMDON_` menjadi `ABC_`), daftar register, dan cara parsingnya.

**2. Samakan fungsinya.** Nama namespace dan fungsi harus sama persis dengan driver yang sudah ada:

```cpp
// include/inverterAbc.h
#ifndef INVERTER_ABC_H
#define INVERTER_ABC_H

#include <Arduino.h>

#include "config.h"
#include "inverterManager.h"

#if defined(INVERTER_MODEL_ABC)

namespace InverterDriver {

void begin();                                   // inisialisasi RS485
void update();                                  // polling, non-blocking
bool getData(uint8_t index, InverterData& out); // isi data inverter

}  // namespace InverterDriver

#endif  // INVERTER_MODEL_ABC
#endif  // INVERTER_ABC_H
```

Isi `src/inverterAbc.cpp` juga dibungkus dengan `#if defined(INVERTER_MODEL_ABC)`.

**3. Daftarkan di `src/inverterManager.cpp`**, sebelum bagian `#else`:

```cpp
#elif defined(INVERTER_MODEL_ABC)
#include "inverterAbc.h"
```

**4. Tambahkan pilihan di `include/config.h`**, lalu aktifkan hanya model tersebut:

```cpp
#define INVERTER_MODEL_ABC
```

**5. Build dan uji.** Jalankan `pio run`, aktifkan `DEBUG`, lalu cocokkan data di serial monitor dengan tampilan inverter.

`inverter_id` diisi otomatis oleh `InverterManager`, jadi driver tidak perlu mengisinya.

### Menambah field pada payload

1. Tambahkan field di struct (`inverterManager.h` atau `bms.h`).
2. Isi nilainya di driver atau parser.
3. Encode di `buildCombinedCbor()`. **Perbarui juga jumlah elemen map/array**, jika tidak encoding akan rusak.
4. Perbarui `printData()` dan sisi server.

### Alur kerja yang disarankan

- Buat branch per fitur (`feature/nama-fitur`), lalu ajukan Pull Request.
- Pastikan `pio run` berhasil untuk setiap model inverter yang terdampak.
- Uji di perangkat asli dengan `DEBUG` aktif sebelum merge.

## Keterbatasan dan Roadmap

**Keamanan (prioritas utama)**

- [ ] Validasi batas nilai parameter sebelum ditulis ke BMS
- [ ] Pairing atau autentikasi BLE
- [ ] Password AP unik per perangkat dan proteksi halaman setup
- [ ] MQTT over TLS

**Fitur**

- [ ] Menerima perintah dari server (subscribe MQTT belum dipanggil, callback masih kosong)
- [ ] Menulis setting ke inverter (TOU, mode operasi)
- [ ] Sinkronisasi waktu NTP (timestamp Zamdon saat ini kosong)
- [ ] Data HVAC asli menggantikan nilai dummy
- [ ] Update firmware OTA (perlu ubah tabel partisi)

**Perapian kode**

- [ ] Hapus `uart.cpp`/`uart.h` yang tidak dipakai (pin sama dengan BMS)
- [ ] Bersihkan variabel tidak terpakai di `global.h`
- [ ] Kunci versi platform `espressif32` di `platformio.ini`

## Troubleshooting

| Gejala | Yang perlu dicek |
|---|---|
| Error `credentials.h: No such file` | Jalankan langkah 3 pada instalasi |
| `[WARNING] BMS is not responding` | TX/RX silang, GND, baud 9600, alamat BMS `0x91` |
| `COMM_TIMEOUT` pada inverter | Kabel A/B, pin DE/RE, slave ID, model di `config.h` |
| MQTT tidak terkirim | WiFi, URL, port (angka), username dan password |
| Data BLE tidak muncul | Notify `FFE2` sudah aktif |
| Halaman setup tidak terbuka | Tersambung ke AP, gunakan `http://` bukan `https://` |
