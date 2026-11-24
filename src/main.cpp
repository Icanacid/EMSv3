#include <Arduino.h>

#include "ble.h"
#include "bms.h"
#include "global.h"
#include "uart.h"

#define BLE_INTERVAL 1000UL

bluetooth_data_t bleData;
static unsigned long lastBleSend = 0;
static bool paramLoaded = false;

BMSDriver bms(BMSDriver::ADDR_0x91);

// Padanan saveData di STM32 (satuan sama: Ah*100, A*100, shunt*1000)
static struct {
  uint16_t BalancingDiff;
  uint16_t BalancingMin;
  uint32_t AhCapacity;
  uint16_t delayTime_occ;
  uint16_t delayTime_ocd;
  uint32_t ChargeMax;
  uint32_t DischargeMax;
  uint8_t TempBat;
  uint8_t recovery_OT;
  uint8_t TempMas;
  uint8_t recovery_OTM;
  uint16_t VMax;
  uint16_t recovery_ovp;
  uint16_t VMin;
  uint16_t recovery_uvp;
  uint32_t RShunt;
  uint8_t DaySleep;
} saveData;

// Parse command BLE (JSON) lalu simpan ke bms.param. Hanya field yang ada di JSON yang diubah.
static bool bleCommandToBmsParam(const char* cmd) {
  auto& p = bms.param;
  bool any = false;
  float v = 0;

  // Cari "key": di JSON, ambil angkanya ke v. Tanda kutip ikut dicocokkan, jadi "ocd" tidak salah cocok dengan "docd".
  auto get = [&](const char* key) {
    char pat[16];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char* s = strstr(cmd, pat);
    if (!s) return false;
    v = strtof(s + strlen(pat), nullptr);
    return any = true;
  };
#define SET(key, field) \
  if (get(key)) p.field = (decltype(p.field))roundf(v)

  SET("ovp", vMax);
  SET("ovr", recoveryOvp);
  SET("uvp", vMin);
  SET("uvr", recoveryUvp);
  SET("occ", chargeMax);
  SET("docc", delayOcc);
  SET("ocd", dischargeMax);
  SET("docd", delayOcd);
  SET("otb", tBatMax);
  SET("otbr", recoveryOtb);
  SET("otm", tMasterMax);
  SET("otmr", recoveryOtm);
  SET("cap", ahCapacity);
  SET("bal_min", balMin);
  SET("bal_dif", balDiff);
  SET("sleep", daySleep);
  if (get("shunt")) p.rShunt = v;  // float, tidak dibulatkan

#undef SET
  return any;
}

// ========================================
// Sama dengan bluetooth_TransmitData() di STM32
// ========================================

void bluetooth_TransmitData() {
  bleData.serialnumber = bms.data.serialNumber;
  bleData.soc = (int)(bms.data.soc);
  bleData.voltage = bms.data.vpack;
  bleData.current = bms.data.ipack;
  bleData.temperature = bms.data.temperature[0];
  for (int i = 0; i < bms.cellCount(); i++) {
    bleData.cell[i] = bms.data.cellVoltage[i];
  }

  bleData.status = (int)bms.data.error;

  // Settings dari hasil request parameter (satuan sudah asli, tidak perlu /100 atau /1000).
  // Sebelum balasan pertama diterima, bleData tetap berisi default/NVS.
  if (paramLoaded) {
    bleData.bal_dif = bms.param.balDiff;
    bleData.bal_min = bms.param.balMin;
    bleData.cap = bms.param.ahCapacity;
    bleData.docc = bms.param.delayOcc;
    bleData.docd = bms.param.delayOcd;
    bleData.occ = bms.param.chargeMax;
    bleData.ocd = bms.param.dischargeMax;
    bleData.otb = bms.param.tBatMax;
    bleData.otbr = bms.param.recoveryOtb;
    bleData.otm = bms.param.tMasterMax;
    bleData.otmr = bms.param.recoveryOtm;
    bleData.ovp = bms.param.vMax;
    bleData.ovr = bms.param.recoveryOvp;

    bleData.uvp = bms.param.vMin;
    bleData.uvr = bms.param.recoveryUvp;

    bleData.shunt = bms.param.rShunt;
    bleData.sleep = bms.param.daySleep;
  }

  // Bluetooth Send Data
  bluetooth_send(bleData);
}

void printDataBms() {
  const auto& d = bms.data;
  const bool is91 = (bms.address() == BMSDriver::ADDR_0x91);

  Serial.printf("===== BMS 0x%02X =====\n", bms.address());
  Serial.printf("SOC     : %u %%\n", d.soc);
  Serial.printf("SOH     : %u %%\n", d.soh);
  Serial.printf("Vpack   : %.3f V\n", d.vpack);
  Serial.printf("Ipack   : %.2f A (sign=%d)\n", d.ipack, d.sign);
  Serial.printf("Error   : 0x%08lX\n", (unsigned long)d.error);
  Serial.printf("Warning : 0x%08lX\n", (unsigned long)d.warning);

  Serial.print("Cell (mV):");
  for (uint8_t i = 0; i < bms.cellCount(); i++) {
    Serial.printf(" %u", d.cellVoltage[i]);
  }
  Serial.println();

  const uint8_t tempCount = is91 ? 15 : 5;
  Serial.print("Temp    :");
  for (uint8_t i = 0; i < tempCount; i++) {
    Serial.printf(" %u", d.temperature[i]);
  }
  Serial.println();

  if (is91) {
    Serial.printf("AH      : %u\n", d.ah);
    Serial.printf("Cycle   : %u\n", d.cycle);
    Serial.printf("CD / LD : %u / %u\n", d.cd, d.ld);

    Serial.print("Temp 1-4:");
    for (uint8_t i = 0; i < 4; i++) {
      Serial.printf(" %d", d.packTemp[i]);
    }
    Serial.println();

    Serial.printf("SN      : %08lX\n", (unsigned long)d.serialNumber);
    Serial.printf("FW      : %08lX\n", (unsigned long)d.firmwareVersion);
    Serial.printf("COMM    : BQ=%u MCU=%u EMS=%u CAN=%u | save soc=%u\n", d.commBq, d.commMcu, d.commEms, d.commCan,
                  d.saveSoc);
  }
  Serial.println();
}

// Satu-satunya jalur kirim ke BMS: satu frame per slot (RS485BMSInterval).
// Request parameter disisipkan di slot ini, supaya tidak ada dua frame
// yang dikirim berurutan tanpa jeda (STM32 bisa menganggapnya satu frame rusak).
void sendRequestBms() {
  if (millis() - RS485BMSLastRequestTime < RS485BMSInterval) return;
  RS485BMSLastRequestTime = millis();

  uint8_t frame[26];  // muat frame terpanjang (param = 26 byte, data = 8 byte)
  size_t frameLen;

  // Param diminta tiap slot sampai balasan pertama masuk, lalu tiap BMS_PARAM_INTERVAL
  const bool paramDue = !paramLoaded || (millis() - bmsParamLastRequestTime >= BMS_PARAM_INTERVAL);

  if (paramDue && bms.buildParamRequest(frame)) {
    frameLen = 26;
    bmsParamLastRequestTime = millis();
    Serial.print("ASK PARAM == ");
  } else {
    if (!bms.buildRequest(frame)) return;  // alamat tidak dikenal
    frameLen = 8;
    Serial.print("ASK == ");
  }

  stm32Uart.send(frame, frameLen);

  for (size_t i = 0; i < frameLen; i++) {
    Serial.printf("0x%02X ", frame[i]);
  }
  Serial.println();
}

void readDataBms() {
  static uint8_t rx[STM32_UART_MAX_FRAME];
  uint16_t len = 0;

  if (stm32Uart.readFrame(rx, len)) {
    if (bms.process(rx, len)) {
      bmsWaktuBalasan = millis();

      if (bms.data.dataReady) {
        printDataBms();
        BMS_ALLDATA_READY = true;
        bms.resetCounters();
        bms.clearReady();
      }
    }
  }

  const unsigned long sekarang = millis();
  if (sekarang - bmsWaktuBalasan >= BMS_TIMEOUT_MS && sekarang - bmsWaktuPeringatan >= BMS_TIMEOUT_MS) {
    bmsWaktuPeringatan = sekarang;
    Serial.println("[PERINGATAN] BMS tidak menjawab. Cek kabel TX/RX, baud rate, dan alamat.");
  }
}

void printParamBms() {
  const auto& p = bms.param;

  Serial.println("===== PARAMETER BMS =====");
  Serial.printf("Ah Max / Ah Cap : %u / %u\n", p.ahMax, p.ahCapacity);
  Serial.printf("Bal Diff / Min  : %u mV / %u mV\n", p.balDiff, p.balMin);
  Serial.printf("Charge Max      : %u A (delay %u s)\n", p.chargeMax, p.delayOcc);
  Serial.printf("Discharge Max   : %u A (delay %u s)\n", p.dischargeMax, p.delayOcd);
  Serial.printf("Short Circuit   : %u A\n", p.shortCircuit);
  Serial.printf("R-Shunt         : %.3f\n", p.rShunt);
  Serial.printf("Vmax / rec OVP  : %u / %u mV\n", p.vMax, p.recoveryOvp);
  Serial.printf("Vmin / rec UVP  : %u / %u mV\n", p.vMin, p.recoveryUvp);
  Serial.printf("T-Bat / rec     : %u / %u C\n", p.tBatMax, p.recoveryOtb);
  Serial.printf("T-Master / rec  : %u / %u C\n", p.tMasterMax, p.recoveryOtm);
  Serial.printf("Day Sleep       : %u hari\n", p.daySleep);
  Serial.printf("SoH Flag/Cycle/Ah: %u / %u / %u\n", p.sohFlag, p.cycle, p.ah);
  Serial.println();
}

// Dipanggil tiap loop: tangani balasan parameter (pertama maupun update berikutnya)
static void handleParamReady() {
  if (!bms.param.ready) return;
  bms.param.ready = false;  // clear setelah dibaca

  if (!paramLoaded) {
    paramLoaded = true;
    Serial.println("[INFO] BMS parameter received");
    printParamBms();
  }
}

// Frame write parameter: [ID][0x20][0x11][val1..val19 sesuai tabel][CRC lo][CRC hi] = 29 byte
static void sendParamWriteBms() {
  if (!paramLoaded) {  // bms.param belum terisi dari BMS -> field lain (mis. Ah Max) masih 0
    Serial.println("[WRITE] dibatalkan: parameter BMS belum pernah diterima");
    return;
  }

  const auto& p = bms.param;
  uint8_t f[29] = {};
  size_t i = 0;

  auto u8 = [&](uint8_t v) { f[i++] = v; };
  auto u16 = [&](uint16_t v) {
    const uint16_t x = (uint16_t)min((uint32_t)v * 100, (uint32_t)65535);  // x100, dibatasi agar tidak overflow
    f[i++] = x >> 8;                                                       // H
    f[i++] = x & 0xFF;                                                     // L
  };
  auto volt = [](uint16_t mv) { return (uint8_t)constrain((int)(mv / 10) - 110, 0, 255); };  // (mV/10) - 110

  u8(bms.address());                       // 0     bat ID
  u8(0x20);                                // 1     function: write
  u8(0x11);                                // 2
  u16(p.ahCapacity);                       // 3-4   x1 Ah
  u16(p.ahCapacity);                       // 5-6   x1 Ah
  u8(p.balDiff);                           // 7     x1 mV
  u8(p.balMin / 20);                       // 8     /20 mV
  u16(p.chargeMax);                        // 9-10  x1 A
  u8(p.delayOcc);                          // 11    x1 detik
  u16(p.dischargeMax);                     // 12-13 x1 A
  u8(p.delayOcd);                          // 14    x1 detik
  u16(p.shortCircuit);                     // 15-16 x1 A
  u8((uint8_t)roundf(p.rShunt * 200.0f));  // 17 x200 mOhm
  u8(volt(p.vMax));                        // 18
  u8(volt(p.recoveryOvp));                 // 19
  u8(volt(p.vMin));                        // 20
  u8(volt(p.recoveryUvp));                 // 21
  u8(p.tBatMax);                           // 22
  u8(p.recoveryOtb);                       // 23
  u8(p.tMasterMax);                        // 24
  u8(p.recoveryOtm);                       // 25
  u8(p.daySleep);                          // 26

  const uint16_t crc = Stm32Uart::crc16(f, i);
  f[i++] = crc & 0xFF;         // CRC low
  f[i++] = (crc >> 8) & 0xFF;  // CRC high

  stm32Uart.send(f, i);

  Serial.print("WRITE PARAM == ");
  for (size_t k = 0; k < i; k++) Serial.printf("0x%02X ", f[k]);
  Serial.println();

  // Beri jeda ke request berikutnya & baca ulang parameter untuk verifikasi
  RS485BMSLastRequestTime = millis();
  bmsParamLastRequestTime = 0;
}

static void sendBmsCommand(uint8_t cmdId, const char* nama) {
  uint8_t f[8] = {bms.address(), 0x30, cmdId, 0x00, 0x00, 0x00};

  const uint16_t crc = Stm32Uart::crc16(f, 6);
  f[6] = crc & 0xFF;         // CRC low
  f[7] = (crc >> 8) & 0xFF;  // CRC high

  stm32Uart.send(f, sizeof(f));

  Serial.printf("%s == ", nama);
  for (uint8_t k = 0; k < sizeof(f); k++) Serial.printf("0x%02X ", f[k]);
  Serial.println();

  RS485BMSLastRequestTime = millis();  // jeda ke request periodik berikutnya
}

void sendResetSocBms() { sendBmsCommand(0x01, "RESET SOC"); }  // id 0x01: reset SOC

void sendResetBms() { sendBmsCommand(0x02, "RESET BMS"); }

void setup() {
  Serial.begin(115200);
  stm32Uart.begin();
  bluetooth_begin(&bleData);  // set default settings + load dari NVS ke bleData

  Serial.println("[MAIN] System initialized");
}

void loop() {
  bluetooth_loop();

  if (bluetooth_isConnected() && millis() - lastBleSend >= BLE_INTERVAL) {
    lastBleSend = millis();
    bluetooth_TransmitData();
  }

  // Padanan if(BT_isReceive) di main STM32
  char cmd[BUFFER_SIZE];
  if (bluetooth_getCommand(cmd, sizeof(cmd))) {
    if (strncmp(cmd, "{\"cmd\":", 7) == 0) {
      switch (cmd[7]) {
        case '1':
          Serial.println("[BLE] cmd 1: reset SOC");
          sendResetSocBms();
          break;
        case '2':
          Serial.println("[BLE] cmd 2: reset BMS");
          sendResetBms();
          break;
        default:
          Serial.println("[BLE] cmd tidak dikenal");
      }
    } else {
      bluetooth_Param_Read(cmd, &bleData);
      bleCommandToBmsParam(cmd);
      sendParamWriteBms();
      // printParamBms();
    }
  }

  readDataBms();
  handleParamReady();  // setelah readDataBms agar balasan param langsung diproses
  sendRequestBms();    // satu jalur kirim: data + param
}