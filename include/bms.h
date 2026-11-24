#ifndef BMS_H
#define BMS_H

#include <Arduino.h>

#ifndef BMS_REQUEST_BALANCING
#define BMS_REQUEST_BALANCING 0
#endif

class BMSDriver {
 public:
  enum : uint8_t { ADDR_0x91 = 0x91, ADDR_0x99 = 0x99 };

  // ========= DATA =========
  typedef struct {
    int8_t sign;
    uint8_t soc;
    uint8_t soh;
    uint8_t balancingStatus[64];
    uint32_t error;    // 0x91: ErrorCode 32 bit (msg[11..14])
    uint32_t warning;  // 0x91: Warning 32 bit (msg[15..18])
    uint16_t cellVoltage[63];
    uint16_t temperature[15];  // 0x91: 15 suhu (msg[4..33])

    // 0x91, frame pack (nilai mentah)
    uint16_t ah;
    uint16_t cycle;
    int16_t packTemp[4];
    uint8_t cd;
    uint8_t ld;

    // 0x91, frame info (type 0x04)
    uint32_t serialNumber;
    uint32_t firmwareVersion;
    uint8_t commBq;
    uint8_t commMcu;
    uint8_t commEms;
    uint8_t saveSoc;
    uint8_t commCan;

    float vpack;
    float ipack;

    bool dataReady;  // 0x91: pack + cell + temp lengkap | 0x99: frame temp (akhir siklus) sudah diterima
  } bmsData;

  // ========= PARAMETER (balasan frame 0x10, sudah dikonversi ke satuan asli) =========
  typedef struct {
    uint16_t ahMax;
    uint16_t ahCapacity;
    uint8_t balDiff;        // mV
    uint16_t balMin;        // mV
    uint16_t chargeMax;     // A
    uint8_t delayOcc;       // detik
    uint16_t dischargeMax;  // A
    uint8_t delayOcd;       // detik
    uint16_t shortCircuit;  // A
    float rShunt;           // mOhm
    uint16_t vMax;          // mV
    uint16_t recoveryOvp;   // mV
    uint16_t vMin;          // mV
    uint16_t recoveryUvp;   // mV
    uint8_t tBatMax;        // C
    uint8_t recoveryOtb;    // C
    uint8_t tMasterMax;     // C
    uint8_t recoveryOtm;    // C
    uint8_t daySleep;       // hari
    uint8_t sohFlag;
    uint8_t nSlave;
    uint8_t currentAdcOffset;
    uint8_t canInv;
    uint8_t cycle;
    uint8_t ah;
    bool ready;  // true setelah balasan parameter valid diterima (di-clear oleh main setelah dibaca)
  } bmsParam;

  // ========= COUNTERS (cegah duplikat frame; hanya dipakai alamat 0x91) =========
  typedef struct {
    uint8_t counterPack;
    uint8_t counterCell[4];  // 1 counter per subchannel (0-3)
    uint8_t counterTemp;
    uint8_t counterBal[4];
  } Counters;

  explicit BMSDriver(uint8_t address) : _addr(address), _is91(address == ADDR_0x91) {}

  bmsData data{};
  bmsParam param{};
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

  // Request parameter (0x91): frame[8] sudah termasuk CRC. Balasan (26 byte) diproses process()
  // dan hasilnya masuk ke param (param.ready = true).
  bool buildParamRequest(uint8_t* frame);

  void restartRequests() { _reqStep = 0; }  // paksa siklus request mulai dari awal

  uint8_t cellCount() const;

 private:
  const uint8_t _addr;
  const bool _is91;  // false -> 0x99
  uint8_t _reqStep = 0;

  static const uint16_t kParamReqLen = 26;

  void parsePack(const uint8_t* msg);
  void parseCell(const uint8_t* msg);
  void parseTemp(const uint8_t* msg);
  bool checkAllReady() const;
  bool processParam(const uint8_t* msg, uint16_t len);
};

#endif