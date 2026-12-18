#include <Arduino.h>

#include "ble.h"
#include "bms.h"
#include "cborManager.h"
#include "inverterManager.h"
#include "mqttManager.h"
#include "wifiManager.h"

BLEHandler ble;
WifiManager wifi;
MQTTManager mqtt;
CborManager cbor;
BMS bms;

// Declare Data Struct
BLEHandler::bluetoothData_t bleData;

static unsigned long lastBleSend = 0;
static uint32_t lastPublish = 0;

char cmd[BUFFER_SIZE];
uint8_t cborBuf[8192];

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

void setup() {
  Serial.begin(115200);
  wifi.init();
  bms.begin();
  ble.begin(&bleData);
  mqtt.begin();
  inverterManager.begin();

  Serial.println("[MAIN] System initialized");
  delay(1000);
}

void loop() {
  wifi.loop();
  ble.loop();

  if (ble.isConnected()) {
    if (millis() - lastBleSend >= BLE_INTERVAL) {
      lastBleSend = millis();
      ble.TransmitData(&bleData, &bms.data, &bms.param, bms.isParamLoaded());
    }
  }

  char cmd[BUFFER_SIZE];
  if (ble.getData(cmd, sizeof(cmd))) {
    if (strncmp(cmd, "{\"cmd\":", 7) == 0) {
      switch (cmd[7]) {
        case '1':
          Serial.println("[BLE] cmd 1: reset SOC");
          bms.sendResetSocBms();
          break;
        case '2':
          Serial.println("[BLE] cmd 2: reset BMS");
          bms.sendResetBms();
          break;
        default:
          Serial.println("[BLE] cmd tidak dikenal");
      }
    } else {
      ble.paramRead(cmd, &bleData);
      bleCommandToBmsParam(cmd);
      bms.sendParamWriteBms();
    }
  }

  bms.readDataBms();
  bms.sendRequestBms();
  inverterManager.update();

  if (wifi.isConnected() && mqtt.isConnected() && millis() - lastPublish >= INTERVAL_MQTT_PUBLISH) {
    size_t len = cbor.buildCombinedCbor(cborBuf, sizeof(cborBuf));
    cbor.printData();
    if (len > 0 && mqtt.publish(cborBuf, len, 1, false)) {
      lastPublish = millis();
    }
  }
}