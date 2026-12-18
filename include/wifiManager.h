#ifndef WIFIMANAGER_H
#define WIFIMANAGER_H

#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include "credentials.h"

#define WIFI_PREF_NAMESPACE "wifi"
#define WIFI_PREF_KEY_SSID "ssid"
#define WIFI_PREF_KEY_PASS "pass"

#define WIFI_MAX_RETRY 3
#define WIFI_CONNECT_TIMEOUT_MS 10000  // batas waktu tiap percobaan connect

// Di mode AP, kalau ada credentials tersimpan: coba sambung ulang ke WiFi tersebut berkala
#define WIFI_AP_RETRY_INTERVAL_MS 60000  // jarak antar percobaan sambung ulang
#define WIFI_AP_RETRY_SKIP_IF_CLIENT 1   // 1 = tunda percobaan selama ada perangkat tersambung ke AP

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

  // sambung ulang berkala saat mode AP
  bool apRetrying = false;
  uint32_t apLastRetryMs = 0;
  uint32_t apRetryStartMs = 0;

  bool hasCredentials();
  bool loadWiFiCredentials();
  bool saveWiFiCredentials(const String& newSsid, const String& newPass);

  void startConnect();
  void handleConnectFail();
  void startAP();
  void handleApReconnect();
};

#endif