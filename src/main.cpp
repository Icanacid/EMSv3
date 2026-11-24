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

static uint32_t serialnumber = 0x00BB1000UL;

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

// bleData -> saveData (konversi balik dari satuan BLE ke satuan internal)
static void applyBleToSaveData() {
  saveData.BalancingDiff = bleData.bal_dif;
  saveData.BalancingMin = bleData.bal_min;
  saveData.AhCapacity = (uint32_t)bleData.cap * 100;
  saveData.delayTime_occ = bleData.docc;
  saveData.delayTime_ocd = bleData.docd;
  saveData.ChargeMax = (uint32_t)bleData.occ * 100;
  saveData.DischargeMax = (uint32_t)bleData.ocd * 100;
  saveData.TempBat = bleData.otb;
  saveData.recovery_OT = bleData.otbr;
  saveData.TempMas = bleData.otm;
  saveData.recovery_OTM = bleData.otmr;
  saveData.VMax = bleData.ovp;
  saveData.recovery_ovp = bleData.ovr;
  saveData.VMin = bleData.uvp;
  saveData.recovery_uvp = bleData.uvr;
  saveData.RShunt = (uint32_t)roundf(bleData.shunt * 1000.0f);
  saveData.DaySleep = bleData.sleep;
}

// ========================================
// Sama dengan bluetooth_TransmitData() di STM32
// ========================================

void bluetooth_TransmitData() {
  bleData.serialnumber = serialnumber;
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

void setup() {
  Serial.begin(115200);
  stm32Uart.begin();
  bluetooth_begin(&bleData);  // set default settings + load dari NVS ke bleData
  applyBleToSaveData();       // isi saveData dari settings yang tersimpan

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
    bluetooth_Param_Read(cmd, &bleData);
    Serial.println("[BLE] Received command: ");
    Serial.println(cmd);
    applyBleToSaveData();  // supaya tidak tertimpa saveData lama saat transmit berikutnya
    save_BT(bleData);
  }

  readDataBms();
  handleParamReady();  // setelah readDataBms agar balasan param langsung diproses
  sendRequestBms();    // satu jalur kirim: data + param
}