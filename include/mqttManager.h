
#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include <Arduino.h>

#include "ESP32MQTTClient.h"
#include "credentials.h"

#define INTERVAL_MQTT_PUBLISH 10000

class MQTTManager {
 public:
  bool begin();
  bool publish(const uint8_t* payload, size_t length, uint8_t qos = 0, bool retain = false);
  bool subscribe(uint8_t qos);
  bool isConnected();
};

#endif
