#ifndef WIFIMANAGER_H
#define WIFIMANAGER_H

#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>

#define WIFI_CREDENTIAL_FILE "/mydir/wificredentials.txt"

class WifiManager {
 public:
  void wifiInit();
  void wifiLoop();
  bool connectSTA();
  bool wifiIsAPMode();
  String wifiGetIPAddress();
  bool wifiIsConnected();

 private:
  bool saveWiFiCredentials(const char* ssid, const char* password);
  bool loadWiFiCredentials(String& ssid, String& password);
  void startAP();
};

#endif