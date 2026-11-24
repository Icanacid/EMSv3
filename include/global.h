#pragma once
#include <Arduino.h>

#define BMS_PARAM_INTERVAL 5000UL  // interval request parameter (ms)
unsigned long bmsParamLastRequestTime = 0;

unsigned long RS485BMSLastRequestTime = 0;
unsigned long bmsWaktuRequest = 0;
unsigned long bmsWaktuBalasan = 0;
unsigned long bmsWaktuPeringatan = 0;
unsigned long RS485BMSInterval = 1000;

unsigned long BMS_TIMEOUT_MS = 3000;

bool BMS_ALLDATA_READY = false;

unsigned long int mqttLastSendTimeInverter = 0;
unsigned long int mqttLastSendTimeBms = 0;

unsigned long int mqttSendInterval = 15000;  // 5 seconds

unsigned long lastPublishOK = 0;
unsigned long mqttErrorMaxTime = 1800000;  // 30 minutes

bool isMQTTLoopStarted = false;
bool mqttReadyToSend = false;
// ---- Inverter RS485 ----
unsigned long RS485InverterLastRequestTime = 0;
unsigned long RS485InverterInterval = 5000;  // jeda antar siklus polling (ms)
unsigned long RS485InverterTimeout = 500;    // batas tunggu balasan per blok (ms)