#ifndef BMS_H
#define BMS_H

#include <Arduino.h>

#ifndef BMS_REQUEST_BALANCING
#define BMS_REQUEST_BALANCING 0
#endif

// Satu driver untuk BMS beralamat 0x91 dan 0x99.
// Buat satu objek per alamat; objek hanya memproses frame yang byte pertamanya (alamat) cocok:
//
//   BMSDriver bms91(BMSDriver::ADDR_0x91);
//   BMSDriver bms99(BMSDriver::ADDR_0x99);
//
//   // frame yang sama boleh diberikan ke keduanya, yang tidak cocok otomatis diabaikan
//   bms91.process(buf, len);
//   bms99.process(buf, len);
//
// Request data juga disusun oleh driver (urutan request mengikuti protokol tiap alamat):
//
//   uint8_t frame[8]; bool awalSiklus;
//   if (bms.buildRequest(frame, &awalSiklus)) rs485BMS.send(frame, 8);
//
// Opsional:
//   -DBMS_LOG_ENABLE=0          matikan log Serial (default 1)
//   -DBMS_REQUEST_BALANCING=0   0x91: jangan minta data balancing (tidak diparse); default 1

class BMSDriver {
 public:
  enum : uint8_t { ADDR_0x91 = 0x91, ADDR_0x99 = 0x99 };

  // ========= DATA =========
  typedef struct {
    int8_t sign;
    uint8_t soc;
    uint8_t soh;
    uint8_t balancingStatus[64];
    uint16_t error;
    uint16_t warning;
    uint16_t cellVoltage[63];
    uint16_t temperature[12];

    float vpack;
    float ipack;

    bool dataReady;  // 0x91: pack + cell + temp lengkap | 0x99: frame temp (akhir siklus) sudah diterima
  } bmsData;

  // ========= COUNTERS (cegah duplikat frame; hanya dipakai alamat 0x91) =========
  typedef struct {
    uint8_t counterPack;
    uint8_t counterCell[4];  // 1 counter per subchannel (0-3)
    uint8_t counterTemp;
    uint8_t counterBal[4];
  } Counters;

  explicit BMSDriver(uint8_t address) : _addr(address), _is91(address == ADDR_0x91) {}

  bmsData data{};
  Counters counters{};

  void init();
  void resetCounters();
  void clearReady();
  bool process(uint8_t* msg, uint16_t len);

  uint8_t address() const { return _addr; }

  // Susun request berikutnya di frame[8] (sudah termasuk CRC) lalu maju ke langkah berikutnya.
  // Pengiriman & pengaturan interval tetap tugas pemanggil.
  // awalSiklus (opsional) diisi true bila ini request pertama siklus (pack); pada saat itu counter
  // driver otomatis di-reset. Return false bila alamat objek tidak dikenal (frame tidak diisi).
  bool buildRequest(uint8_t* frame, bool* awalSiklus = nullptr);

  void restartRequests() { _reqStep = 0; }  // paksa siklus request mulai dari awal

  uint8_t cellCount() const;

 private:
  const uint8_t _addr;
  const bool _is91;  // false -> 0x99
  uint8_t _reqStep = 0;

  void parsePack(const uint8_t* msg);
  void parseCell(const uint8_t* msg);
  void parseTemp(const uint8_t* msg);
  bool checkAllReady() const;
};

#endif