#include <Arduino.h>

#include "ble.h"
#include "bms.h"
#include "global.h"
#include "uart.h"

#define BLE_INTERVAL 1000UL

bluetooth_data_t bleData;
static unsigned long lastBleSend = 0;

BMSDriver bms(BMSDriver::ADDR_0x91);

// ========================================
// Variabel sumber (padanan variabel di STM32).
// Ganti dengan pembacaan BMS aktual.
// ========================================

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
  bleData.soc = (int)(bms.data.soc);  // gunakan data dari BMSs
  bleData.voltage = bms.data.vpack;
  bleData.current = bms.data.ipack;
  bleData.temperature = bms.data.temperature[0];
  for (int i = 0; i < bms.cellCount(); i++) {
    bleData.cell[i] = bms.data.cellVoltage[i];
  }

  bleData.status = bms.data.error;  // gunakan data dari BMSs

  bleData.bal_dif = saveData.BalancingDiff;
  bleData.bal_min = saveData.BalancingMin;
  bleData.cap = saveData.AhCapacity / 100;
  bleData.docc = saveData.delayTime_occ;
  bleData.docd = saveData.delayTime_ocd;
  bleData.occ = saveData.ChargeMax / 100;
  bleData.ocd = saveData.DischargeMax / 100;
  bleData.otb = saveData.TempBat;
  bleData.otbr = saveData.recovery_OT;
  bleData.otm = saveData.TempMas;
  bleData.otmr = saveData.recovery_OTM;
  bleData.ovp = saveData.VMax;
  bleData.ovr = saveData.recovery_ovp;

  bleData.uvp = saveData.VMin;
  bleData.uvr = saveData.recovery_uvp;

  bleData.shunt = (float)(saveData.RShunt) / 1000.0f;
  bleData.sleep = saveData.DaySleep;
  // Bluetooth Send Data
  bluetooth_send(bleData);
}

static void printDataBms() {
  const bool is91 = (bms.address() == BMSDriver::ADDR_0x91);
  const uint8_t jumlahCell = bms.cellCount();
  const uint8_t jumlahSuhu = is91 ? 12 : 5;
  const char* satuanCell = is91 ? "mV" : "";

  Serial.println("========== DATA BMS ==========");
  Serial.printf("Alamat    : 0x%02X\n", bms.address());
  Serial.printf("SOC / SOH : %u %% / %u %%\n", bms.data.soc, bms.data.soh);
  Serial.printf("Tegangan  : %.2f V\n", bms.data.vpack);
  Serial.printf("Arus      : %.2f A\n", bms.data.ipack);
  Serial.printf("Error     : 0x%04X\n", bms.data.error);
  Serial.printf("Warning   : 0x%04X\n", bms.data.warning);

  uint16_t vMin = 0xFFFF, vMax = 0;
  for (uint8_t i = 0; i < jumlahCell; i++) {
    if (bms.data.cellVoltage[i] < vMin) vMin = bms.data.cellVoltage[i];
    if (bms.data.cellVoltage[i] > vMax) vMax = bms.data.cellVoltage[i];
  }
  Serial.printf("Cell: min %u %s, max %u %s, selisih %u %s\n", vMin, satuanCell, vMax, satuanCell, vMax - vMin,
                satuanCell);

  // 0x91: nilai mentah satuan 0.1 | 0x99: driver sudah membaginya (derajat utuh)
  Serial.print("Suhu: ");
  for (uint8_t i = 0; i < jumlahSuhu; i++) {
    const float suhu = is91 ? bms.data.temperature[i] / 10.0f : (float)bms.data.temperature[i];
    Serial.printf(" %.1f", suhu);
  }
  Serial.println(" C");
  Serial.println("==============================");
}

void sendRequestBms() {
  if (millis() - RS485BMSLastRequestTime < RS485BMSInterval) return;
  RS485BMSLastRequestTime = millis();

  uint8_t frame[8];
  if (!bms.buildRequest(frame)) return;  // alamat tidak dikenal

  stm32Uart.send(frame, sizeof(frame));  // ganti dari rs485BMS.send(...)

  Serial.print("ASK == ");
  for (uint8_t i = 0; i < 8; i++) {
    Serial.print("0x");
    Serial.print(frame[i], HEX);
    Serial.print(" ");
  }
  Serial.println();
}

void readDataBms() {
  static uint8_t rx[STM32_UART_MAX_FRAME];  // ganti dari RS485_MAX_FRAME
  uint16_t len = 0;

  if (stm32Uart.readFrame(rx, len)) {  // ganti dari rs485BMS.readFrame(...)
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
  sendRequestBms();
}