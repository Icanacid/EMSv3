#ifndef WIFIMANAGER_H
#define WIFIMANAGER_H

#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include "credentials.h"

#define WIFI_PREF_NAMESPACE "wifi"  // maks 15 karakter
#define WIFI_PREF_KEY_SSID "ssid"
#define WIFI_PREF_KEY_PASS "pass"

#define WIFI_MAX_RETRY 3               // sesuai diagram: "sudah 3x retry?"
#define WIFI_CONNECT_TIMEOUT_MS 10000  // batas waktu tiap percobaan connect

class WifiManager {
 public:
  void init();  // panggil sekali di setup()
  void loop();  // panggil terus-menerus di loop()

  bool isConnected();
  bool isAPMode();
  String getIPAddress();
  void clearCredentials();  // hapus SSID & password, lalu restart

 private:
  enum State { STATE_IDLE, STATE_CONNECTING, STATE_CONNECTED, STATE_AP };

  State state = STATE_IDLE;
  String ssid;
  String password;
  uint8_t retryCount = 0;
  uint32_t connectStartMs = 0;

  bool hasCredentials();
  bool loadWiFiCredentials();
  bool saveWiFiCredentials(const String& newSsid, const String& newPass);

  void startConnect();
  void handleConnectFail();
  void startAP();
};

#endif