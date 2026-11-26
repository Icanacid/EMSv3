#include "wifiManager.h"

static WebServer server(80);
static bool apMode = false;

void WifiManager::wifiInit() {
  apMode = false;

  if (!LittleFS.exists(WIFI_CREDENTIAL_FILE)) {
    Serial.println("[WiFi] Credentials not found");

    startAP();

    return;
  }

  Serial.println("[WiFi] Credentials found");

  if (!connectSTA()) {
    Serial.println("[WiFi] STA failed");

    startAP();
  }
}

void WifiManager::wifiLoop() {
  unsigned long now = millis();
  static unsigned long lastWiFiReconnect = 0;

  String ssid;
  String password;

  if (!loadWiFiCredentials(ssid, password)) {
    Serial.println("[WiFi] Failed to load credentials");
  }

  // Tidak ada WiFi
  if (!wifiIsConnected()) {
    Serial.println("[WiFi] Connection lost.");
    if (now - lastWiFiReconnect >= 3000) {
      lastWiFiReconnect = now;

      Serial.println("[WiFi] Attempting reconnect...");

      WiFi.disconnect();
      WiFi.begin(ssid.c_str(), password.c_str());
    }
  }

  if (apMode) {
    server.handleClient();
  }
}

void WifiManager::startAP() {
  apMode = true;

  WiFi.mode(WIFI_AP);

  const char* apSSID = "ESP32-Setup";
  const char* apPassword = "12345678";

  WiFi.softAP(apSSID, apPassword);

  Serial.println();
  Serial.println("[WiFi] AP Mode");

  Serial.print("[WiFi] AP SSID     : ");
  Serial.println(apSSID);

  Serial.print("[WiFi] AP Password : ");
  Serial.println(apPassword);

  Serial.print("[WiFi] AP IP       : ");
  Serial.println(WiFi.softAPIP());

  // --------------------------------------------------------
  // Web configuration page
  // --------------------------------------------------------

  server.on("/", HTTP_GET, []() {
    String html = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta name="viewport"
          content="width=device-width, initial-scale=1">

    <title>ESP32 WiFi Setup</title>
</head>

<body>

<h2>ESP32 WiFi Setup</h2>

<form action="/save" method="POST">

    <label>SSID</label><br>

    <input
        type="text"
        name="ssid"
        required
    >

    <br><br>

    <label>Password</label><br>

    <input
        type="password"
        name="password"
    >

    <br><br>

    <input
        type="submit"
        value="Save"
    >

</form>

</body>
</html>
)rawliteral";

    server.send(200, "text/html", html);
  });

  // --------------------------------------------------------
  // Save credentials
  // --------------------------------------------------------

  server.on("/save", HTTP_POST, [this]() {
    String ssid = server.arg("ssid");
    String password = server.arg("password");

    Serial.println();
    Serial.println("[WiFi] New credentials received");

    if (saveWiFiCredentials(ssid.c_str(), password.c_str())) {
      server.send(200, "text/html",
                  "<h2>Credentials saved</h2>"
                  "<p>ESP32 restarting...</p>");

      delay(1000);

      ESP.restart();
    } else {
      server.send(500, "text/html", "<h2>Failed to save credentials</h2>");
    }
  });

  server.begin();

  Serial.println("[WiFi] Web server started");
}

bool WifiManager::wifiIsConnected() { return WiFi.status() == WL_CONNECTED; }

bool WifiManager::wifiIsAPMode() { return apMode; }

String WifiManager::wifiGetIPAddress() { return WiFi.localIP().toString(); }

bool WifiManager::connectSTA() {
  String ssid;
  String password;

  if (!loadWiFiCredentials(ssid, password)) {
    return false;
  }

  Serial.println();
  Serial.println("[WiFi] STA Mode");

  Serial.print("[WiFi] SSID : ");
  Serial.println(ssid);

  WiFi.mode(WIFI_STA);

  WiFi.begin(ssid.c_str(), password.c_str());

  Serial.print("[WiFi] Connecting");

  uint32_t startTime = millis();

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);

    Serial.print(".");

    if (millis() - startTime > 15000) {
      Serial.println();
      Serial.println("[WiFi] Connection timeout");

      return false;
    }
  }

  Serial.println();
  Serial.println("[WiFi] Connected");

  Serial.print("[WiFi] IP : ");
  Serial.println(WiFi.localIP());

  return true;
}

bool WifiManager::saveWiFiCredentials(const char* ssid, const char* password) {
  File file = LittleFS.open(WIFI_CREDENTIAL_FILE, "w");

  if (!file) {
    Serial.println("[WiFi] Failed to open credentials file");

    return false;
  }

  file.println("SSID=" + String(ssid));
  file.println("PASSWORD=" + String(password));

  file.close();

  Serial.println("[WiFi] Credentials saved");

  return true;
}

bool WifiManager::loadWiFiCredentials(String& ssid, String& password) {
  File file = LittleFS.open(WIFI_CREDENTIAL_FILE, "r");

  if (!file) {
    Serial.println("[WiFi] Credentials file not found");

    return false;
  }

  while (file.available()) {
    String line = file.readStringUntil('\n');

    line.trim();

    if (line.startsWith("SSID=")) {
      ssid = line.substring(5);
    } else if (line.startsWith("PASSWORD=")) {
      password = line.substring(9);
    }
  }

  file.close();

  if (ssid.length() == 0) {
    Serial.println("[WiFi] SSID is empty");

    return false;
  }

  return true;
}