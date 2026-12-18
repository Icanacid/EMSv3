#include "wifiManager.h"

static WebServer server(80);
static Preferences prefs;
static bool routesRegistered = false;  // route web server cukup didaftarkan sekali

void WifiManager::init() {
  WiFi.persistent(false);        // jangan biarkan library WiFi menulis ke flash
  WiFi.setAutoReconnect(false);  // retry dikontrol manual sesuai diagram

  retryCount = 0;

  if (!hasCredentials()) {
    Serial.println("[WiFi] Credentials not found");
    startAP();
    return;
  }

  if (!loadWiFiCredentials()) {
    Serial.println("[WiFi] Failed to load credentials");
    startAP();
    return;
  }

  Serial.println("[WiFi] Credentials loaded");
  startConnect();
}

void WifiManager::loop() {
  switch (state) {
    case STATE_CONNECTING:
      // Berhasil connect?
      if (WiFi.status() == WL_CONNECTED) {
        Serial.println("[WiFi] Connected");
        Serial.print("[WiFi] IP : ");
        Serial.println(WiFi.localIP());

        retryCount = 0;
        state = STATE_CONNECTED;
      } else if (millis() - connectStartMs >= WIFI_CONNECT_TIMEOUT_MS) {
        Serial.println("[WiFi] Connection timeout");
        handleConnectFail();
      }
      break;

    case STATE_CONNECTED:
      // Loop wifi -> wifi putus?
      if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[WiFi] Connection lost");
        handleConnectFail();
      }
      break;

    case STATE_AP:
      server.handleClient();
      handleApReconnect();  // coba sambung ulang ke WiFi tersimpan secara berkala
      break;

    case STATE_IDLE:
    default:
      break;
  }
}

bool WifiManager::isConnected() { return WiFi.status() == WL_CONNECTED; }

bool WifiManager::isAPMode() { return state == STATE_AP; }

String WifiManager::getIPAddress() {
  if (state == STATE_AP) {
    return WiFi.softAPIP().toString();
  }
  return WiFi.localIP().toString();
}

void WifiManager::clearCredentials() {
  if (prefs.begin(WIFI_PREF_NAMESPACE, false)) {
    prefs.clear();
    prefs.end();
  }
  Serial.println("[WiFi] Credentials cleared");
  delay(100);
  ESP.restart();
}

// Connect
void WifiManager::startConnect() {
  Serial.println();
  Serial.printf("[WiFi] Connecting to '%s' (attempt %u/%u)\n", ssid.c_str(), retryCount + 1, WIFI_MAX_RETRY);

  WiFi.disconnect();
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());

  connectStartMs = millis();
  state = STATE_CONNECTING;
}

void WifiManager::handleConnectFail() {
  retryCount++;

  if (retryCount >= WIFI_MAX_RETRY) {
    Serial.println("[WiFi] Max retry reached");
    startAP();
  } else {
    startConnect();
  }
}

void WifiManager::startAP() {
  state = STATE_AP;
  apRetrying = false;
  apLastRetryMs = millis();

  WiFi.disconnect();
  WiFi.mode(WIFI_AP);

  String apSSID = "ESP32-Setup-" DEVICE_ID;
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

  // startAP() bisa terpanggil lagi (mis. setelah sempat tersambung): jangan daftarkan route dua kali
  if (routesRegistered) {
    server.begin();
    Serial.println("[WiFi] Web server started");
    return;
  }
  routesRegistered = true;

  server.on("/", HTTP_GET, []() {
    String html = R"rawliteral(
    <!DOCTYPE html>
    <html lang="en">
    <head>
      <meta charset="UTF-8">
      <meta name="viewport" content="width=device-width, initial-scale=1.0">
      <title>ELBI BESS WiFi Setup</title>

      <style>
        body {
          margin: 0;
          font-family: -apple-system, BlinkMacSystemFont,
                      "Segoe UI", Roboto,
                      Helvetica, Arial, sans-serif;
          background: #f2f2f2;
          display: flex;
          justify-content: center;
          align-items: center;
          height: 100vh;
        }

        .card {
          background: #ffffff;
          padding: 0;
          width: 100%;
          max-width: 320px;
          border-radius: 8px;
          box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
          overflow: hidden;
        }

        .card-header {
          background-color: #019A44;
          padding-top: 20px;
          padding-bottom: 10px;
        }

        h2 {
          margin-top: 0;
          text-align: center;
          font-size: 24px;
        }

        label {
          font-size: 14px;
        }

        input {
          width: 100%;
          padding: 8px;
          margin: 6px 0 14px 0;
          box-sizing: border-box;
          font-family: inherit;
        }

        button {
          width: 100%;
          padding: 10px;
          background: #019A44;
          color: #ffffff;
          border: none;
          border-radius: 4px;
          font-size: 16px;
          font-family: inherit;
          cursor: pointer;
        }

        button:active {
          opacity: 0.85;
        }
      </style>
    </head>

    <body>
      <div class="card">

        <!-- card header -->
        <div class="card-header">
          <img
            style="width:100px;margin:0 auto 10px auto;display:block;"
            src='data:image/png;base64,
            iVBORw0KGgoAAAANSUhEUgAAAIQAAAAqCAMAAABFjAMLAAABJlBMVEVHcEz////BkH/////9/v3+//7////////////7/fv+//71+fb9/v3
            9/v37+ff+//7iHyX+//7kHib////+//7////8/fz9/v3////7/fv////t9O36/Pra6t37/vz0+vb9/v35+/n////n8uj7/vz8+/r3+/fh7+
            Tz+fTmHCb2+fX9/v3+/v7WKSn6/Pr7/fv9/v3+/v7WJif9/v34+/jlHifaJyr5/Pr8/fzTMS/7/fvlHSX4+/jlKC/mJzDgHyXiNTrkHibjI
            Cf86urvsbDwgoXrYmf89fT0rrD////nHCbnGiT////+///nICnpMTn97u7//PzrPkX60dLsT1b2q67oKDHwc3j0nqH73t/uYmj+9fXzjJDy
            foL5yMr3trj4vsD4v8GY8huEAAAASXRSTlMA9wHXJDnv/ukuUA8jcRr7iETw7bbPVtvhHckJgwKuFDuP9Q1AxmAFKfZL6OQQl6N98jCcNN0
            faM8JwMZ5lrlCX6Bv/Gvny/XwfWsP/wAABRpJREFUWMO9mGd7okoUxwHRsRESuxGxRMGLRoNd19TdW8CHJCbZ9Ozu/f5f4k7BMkDMfbHkvE
            nA8zA//nPawDAO4xhG5TOVVFYXRT03bSuRAvPJBhFiWnscEhcLYCAT9XRbi30yxUFUTsLlASAM0CwjKWtEjcNud8j5L0SklzQ8rFmJQ4Szk
            8Hg5FsJuvlJombGawUoA9Pa8Dhhmvevf3civupQEJpwOU8IY1E/+cM0L19fDKte9pNhFnK8/hrIun64hAxvL+hiXPNvL0ahTRkAW62KYM1g
            QoaHa3yVVHyLCS23JmADnZmSyYwq0zDmwDqYD1/xj/rMt8oRny4lsMT6qEHWUUt77RYwrt8gw/z5CYuiH/nGoEriUoawlCdli0RKTf6KGe6
            eiA5HB75FRD+7ZMgqKiTg1iV05y/McIt/rUqYgSvy5aDT+rCyxvrBYLzoLkB5pzNfwGscnp6edldCkBgERivjiLrDXZib85sfJFgqMcJXks
            MuaykMk8mFw3LJnXk9p3OgjevNRSKRGNhO+bGtgy7A15gMhxMHw79EhyUDs7PvUUyOGEaAf9J5F0Qs5fae8lChXRjwCdspo9tR2YGSDo8Hg
            /Muqc42w6+VDra9CwH+NwSQihSEWrErQhPWoe4J/MH8cooCAzOYVz+dDASiGk5uWk7ZDsGuXXW0Xr1EQZSmNoQcY7pfTGyDs8mS4fvCsuAz
            2ht7jSBAu0xZ/2A7RKe2smgdpUCDguDt3BCFFYM5T5zvon4xv39c4Aq6yUAgBPc4sg1C2riBEsEBEWwSJZK1U8wwN+dzm8UkDLQONkRvj7J
            a6QMl1q5KGl7v71AQmt26smeIYX7//Ph6YzOgxok06u0wTgiDDVGWHH0QE2tXFj2zV6AgolVckRf/DBDD1eOLAW7vsBZ243Qy/I7sMCoqDY
            EzdPH9CjOgOAQGophfvl1bOHMdDL8FIs1TEHshwjBfMsBZwrp9vrp5xc0byHGG84AI5SjLZrZDbLi30H5UMxREv7nJYM8Q1vXtE/4fpHjXU
            3FgViKUoda7DaK3du3PdFytqBQNGItHzHDzc2EtIezZyko1GM4TQnA3Qgyx83GKRtD0UinSxerl8R4z/ELLAjGbZi173gTThkfXJSkapUyz
            UzQ7ou/3VQIhZ9bWgfsBjji6bL8SBtIr9UojPmsu52zP6RrHhFilTLdTFNC32XqeQIhVODKyxAB8w6S2GRPFyTFmuPuB3x7PLaqCqyioe0/
            4W7LDNa9n494NTKZ6x+FuwsRzi0XmFjy/FbUxTJJpH8eDWnRDWO+1chcE7wUhpiKbrZy0KRPOTuglxGWv5CIVWUJ5UYwI7YrSoDhi7YDL0j
            BFtbH7PnzjguT0TQk4fM8Gg8EXxHCMGZ6fLJwMrLQaItUDFa0nBERgsQFpA4PjSnyc37R4nI9DBQv5uNP4EhxMYg7vfIwk3KQLz7dohLEZl
            jrp7Qa3nC/hU8sdXE4tII4FP47naJXh+UoHO14McTyLHGACdUdr51Z7D3p+fSPADJfoXLMqUgDWCVkaKYrQriet1WkQ7Pt2FL5I2Oc7R2YB
            mMwidSO759uBY3KRQK0SIYR0Y4tlo0XGR4o/IYMFI0EZNcG7DGPNRwZIocnZVloWGpyaCXh/JAFiKuj3d6JYo8/jvC32Za8tsXJS/jM/nJW
            UepUWwQCtXln95O93eUXOVUU4TcBghcka3pfKn/4lE+1OUOiMmzrLJmG5iOb9V+E/5WTrCbU8TAQAAAAASUVORK5CYII='>
        </div>

        <!-- card body -->
        <div style="padding:20px;">
          <h2>BESS WiFi Setup</h2>

          <form action="/save" method="POST">
            <label for="ssid">WiFi SSID</label>
            <input id="ssid" name="ssid" maxlength="32" required>

            <label for="password">Password</label>
            <input id="password" name="password" type="password" maxlength="63">

            <br><br>
            <button type="submit">Save</button>
          </form>
        </div>

      </div>
    </body>
    </html>
    )rawliteral";

    server.send(200, "text/html", html);
  });

  server.on("/save", HTTP_POST, [this]() {
    String newSsid = server.arg("ssid");
    String newPass = server.arg("password");

    Serial.println();
    Serial.println("[WiFi] New credentials received");

    if (newSsid.length() == 0 || newSsid.length() > 32 || newPass.length() > 63) {
      server.send(400, "text/html", "<h2>Invalid SSID or password</h2>");
      return;
    }

    if (saveWiFiCredentials(newSsid, newPass)) {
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

// Dipanggil dari loop() saat mode AP. AP tetap menyala; jika ada credentials tersimpan,
// tiap WIFI_AP_RETRY_INTERVAL_MS dicoba sambung ke WiFi tersebut (mode AP+STA).
// Berhasil -> AP dimatikan dan kembali ke mode STA. Gagal -> tetap AP.
void WifiManager::handleApReconnect() {
  if (ssid.length() == 0) {
    return;  // belum ada credentials tersimpan, tunggu input dari halaman setup
  }

  const uint32_t now = millis();

  if (apRetrying) {
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("[WiFi] Reconnected, leaving AP mode");
      Serial.print("[WiFi] IP : ");
      Serial.println(WiFi.localIP());

      server.stop();
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);

      retryCount = 0;
      apRetrying = false;
      state = STATE_CONNECTED;
    } else if (now - apRetryStartMs >= WIFI_CONNECT_TIMEOUT_MS) {
      Serial.println("[WiFi] Reconnect from AP mode failed, staying in AP");
      WiFi.disconnect();
      apRetrying = false;
      apLastRetryMs = now;
    }
    return;
  }

  if (now - apLastRetryMs < WIFI_AP_RETRY_INTERVAL_MS) {
    return;
  }

#if WIFI_AP_RETRY_SKIP_IF_CLIENT
  // Ada yang sedang membuka halaman setup: jangan ganggu (konek STA bisa memindah channel AP)
  if (WiFi.softAPgetStationNum() > 0) {
    return;
  }
#endif

  Serial.printf("[WiFi] Trying saved network '%s' from AP mode\n", ssid.c_str());

  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(ssid.c_str(), password.c_str());

  apRetryStartMs = now;
  apRetrying = true;
}

bool WifiManager::hasCredentials() {
  // read-only akan gagal jika namespace belum pernah dibuat
  if (!prefs.begin(WIFI_PREF_NAMESPACE, true)) {
    return false;
  }

  bool exists = prefs.isKey(WIFI_PREF_KEY_SSID);
  prefs.end();
  return exists;
}

bool WifiManager::loadWiFiCredentials() {
  if (!prefs.begin(WIFI_PREF_NAMESPACE, true)) {
    return false;
  }

  ssid = prefs.getString(WIFI_PREF_KEY_SSID, "");
  password = prefs.getString(WIFI_PREF_KEY_PASS, "");
  prefs.end();

  if (ssid.length() == 0) {
    Serial.println("[WiFi] SSID is empty");
    return false;
  }

  return true;
}

bool WifiManager::saveWiFiCredentials(const String& newSsid, const String& newPass) {
  if (!prefs.begin(WIFI_PREF_NAMESPACE, false)) {
    Serial.println("[WiFi] Failed to open preferences");
    return false;
  }

  size_t a = prefs.putString(WIFI_PREF_KEY_SSID, newSsid);
  size_t b = prefs.putString(WIFI_PREF_KEY_PASS, newPass);
  prefs.end();

  // password kosong (jaringan open) mengembalikan 0, jadi hanya SSID yang dicek
  if (a == 0) {
    Serial.println("[WiFi] Failed to save credentials");
    return false;
  }

  (void)b;
  Serial.println("[WiFi] Credentials saved");
  return true;
}