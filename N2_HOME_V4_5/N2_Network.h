// ============================================================
// ACCESS POINT CONFIGURATION LOAD / SAVE
// ============================================================

// Remove obsolete V4.4 PIN credentials; dashboard access is local-network only.
void clearLegacyAuthConfig() {
  preferences.begin("N2", false);
  preferences.remove("authSalt");
  preferences.remove("authHash");
  preferences.end();
}

void loadAPConfig() {
  preferences.begin("N2", true);
  apSSID = preferences.getString("ap_ssid", DEFAULT_AP_SSID);
  apPASS = preferences.getString("ap_pass", DEFAULT_AP_PASS);
  preferences.end();

  // Recover safely if stored values are invalid.
  if (apSSID.length() == 0 || apSSID.length() > 32) apSSID = DEFAULT_AP_SSID;
  if (apPASS.length() < 8 || apPASS.length() > 63) apPASS = DEFAULT_AP_PASS;

  Serial.print("[N2] AP SSID LOADED: ");
  Serial.println(apSSID);
}

void saveAPConfig(String ssid, String pass) {
  preferences.begin("N2", false);
  preferences.putString("ap_ssid", ssid);
  preferences.putString("ap_pass", pass);
  preferences.end();

  apSSID = ssid;
  apPASS = pass;
  Serial.println("[N2] AP CONFIG SAVED TO NVS");
}

// ============================================================
// ACCESS POINT FOR MANUAL BROWSER ACCESS
// ============================================================

void startAccessPoint() {
  // Prefer a true AP-only radio when no router credentials are configured.
  // This avoids enabling an idle STA interface during standalone operation.
  // AP+STA is enabled only when a router has actually been configured.
  WiFi.mode(wifiConfigured ? WIFI_AP_STA : WIFI_AP);

  // Configure the N2 SoftAP on its fixed local subnet.
  WiFi.softAPConfig(apIP, apGateway, apSubnet);

  // Use a fixed channel while operating as a standalone AP. In AP+STA mode
  // ESP32 shares one 2.4 GHz radio, so a connected router can still dictate
  // the shared channel; reconnect attempts are therefore deferred while a
  // phone is attached to the AP (see handleWiFi()).
  static const uint8_t N2_AP_CHANNEL = 6;
  static const uint8_t N2_AP_MAX_CLIENTS = 4;
  bool started = WiFi.softAP(apSSID.c_str(), apPASS.c_str(),
                             N2_AP_CHANNEL, 0, N2_AP_MAX_CLIENTS);

  if (started) {
    Serial.println("[N2] AP STARTED - AP + STA MODE");
    Serial.print("[N2] AP SSID: ");
    Serial.println(apSSID);
    Serial.print("[N2] AP BROWSER URL: http://");
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("[N2] ERROR: SOFT AP START FAILED");
  }
}



// ============================================================
// 16. WIFI CONFIGURATION LOAD
// ============================================================

void loadWiFiConfig() {

  preferences.begin("N2", true);

  wifiSSID = preferences.getString("ssid", "");
  wifiPASS = preferences.getString("pass", "");

  preferences.end();

  wifiConfigured = wifiSSID.length() > 0;

  Serial.println("[N2] WIFI CONFIG LOADED");

  if (wifiConfigured) {

    Serial.print("[N2] SSID: ");
    Serial.println(wifiSSID);
  }
}

// ============================================================
// 17. WIFI CONFIGURATION SAVE
// ============================================================

void saveWiFiConfig(String ssid, String pass) {

  preferences.begin("N2", false);

  preferences.putString("ssid", ssid);
  preferences.putString("pass", pass);

  preferences.end();

  wifiSSID = ssid;
  wifiPASS = pass;

  wifiConfigured = true;

  // A new credential set invalidates any previous scan and retry schedule.
  if (scanRunning) {
    WiFi.scanDelete();
    scanRunning = false;
  }

  // Disconnect only STA. The N2 SoftAP and its local dashboard stay up.
  WiFi.disconnect(false, false);
  wifiRetryExponent = 0;
  wifiRetryInterval = WIFI_RETRY_BASE_MS;
  lastWiFiAttempt = millis() - WIFI_RETRY_BASE_MS; // queue an immediate attempt

  Serial.println("[N2] WIFI CONFIG SAVED");
}

// ============================================================
// 18-19. WIFI CONNECTION + NON-BLOCKING RECONNECT MANAGER
// ============================================================

void connectWiFi() {
  if (!wifiConfigured || scanRunning) return;

  // Never switch to STA-only: local relay control must remain available
  // through the N2 SoftAP even when the router/internet is unavailable.
  if (WiFi.getMode() != WIFI_AP_STA) WiFi.mode(WIFI_AP_STA);

  Serial.println("[N2] STARTING ROUTER WIFI (N2 AP REMAINS ACTIVE)");
  WiFi.begin(wifiSSID.c_str(), wifiPASS.c_str()); // asynchronous STA connect
  lastWiFiAttempt = millis();
}

void handleWiFi() {
  static bool staConnectedLogged = false;
  static unsigned long lastAPCheck = 0;
  const unsigned long now = millis();

  // AP health check is deliberately infrequent; do not restart a healthy AP.
  // Expected mode follows configuration: AP-only without router credentials,
  // AP+STA only when a router is configured.
  if ((unsigned long)(now - lastAPCheck) >= 10000UL) {
    lastAPCheck = now;
    const wifi_mode_t expectedMode = wifiConfigured ? WIFI_AP_STA : WIFI_AP;
    if (WiFi.getMode() != expectedMode || WiFi.softAPIP() != apIP) {
      Serial.println("[N2] SOFTAP NOT READY - RESTORING CONFIGURED AP MODE");
      startAccessPoint();
    }
  }

  if (!wifiConfigured) return;

  if (WiFi.status() == WL_CONNECTED) {
    if (!staConnectedLogged) {
      Serial.println("[N2] ROUTER WIFI CONNECTED");
      Serial.print("[N2] ROUTER IP / BROWSER URL: http://");
      Serial.println(WiFi.localIP());
      Serial.print("[N2] N2 AP URL: http://");
      Serial.println(WiFi.softAPIP());
      Serial.print("[N2] GATEWAY: ");
      Serial.println(WiFi.gatewayIP());
      staConnectedLogged = true;
    }
    wifiRetryExponent = 0;
    wifiRetryInterval = WIFI_RETRY_BASE_MS;
    return;
  }

  if (staConnectedLogged) {
    Serial.println("[N2] ROUTER WIFI DISCONNECTED - LOCAL AP CONTROL STILL ACTIVE");
    staConnectedLogged = false;
    wifiRetryExponent = 0;
    wifiRetryInterval = WIFI_RETRY_BASE_MS;
    lastWiFiAttempt = now;
  }

  // Do not compete with the radio while the scanner is using it.
  if (scanRunning) return;

  // ESP32 has one 2.4 GHz radio for AP and STA. Repeated STA association
  // attempts can force channel scans and make connected AP clients appear
  // to disconnect/reconnect. Local-control availability has priority: while
  // any phone/controller is attached to N2-HOME, pause new STA attempts.
  // An already-connected STA remains connected and cloud traffic continues.
  static unsigned long lastAPClientSeen = 0;
  if (WiFi.softAPgetStationNum() > 0) {
    lastAPClientSeen = now;
    return;
  }
  // Add a quiet window after the last phone disconnects. This prevents a
  // brief Android Wi-Fi roam/reassociation gap from immediately triggering
  // a router scan on the shared radio.
  if (lastAPClientSeen == 0) lastAPClientSeen = now;
  if ((unsigned long)(now - lastAPClientSeen) < 30000UL) return;

  if ((unsigned long)(now - lastWiFiAttempt) >= wifiRetryInterval) {
    Serial.printf("[N2] WIFI RETRY (next interval %lu ms)\n", wifiRetryInterval);
    connectWiFi();
    if (wifiRetryExponent < 4) ++wifiRetryExponent;
    wifiRetryInterval = WIFI_RETRY_BASE_MS << wifiRetryExponent;
    if (wifiRetryInterval > WIFI_RETRY_MAX_MS) wifiRetryInterval = WIFI_RETRY_MAX_MS;
  }
}
// ============================================================

// ============================================================
// PER-DEVICE IDENTITY LOAD / SAVE (NVS)
// Each ESP32 stores its own friendly name in the existing
// "N2" Preferences namespace. MAC address remains hardware-derived.
// ============================================================
void loadDeviceIdentity() {
  preferences.begin("N2", true);
  deviceName = preferences.getString("device_name", "N2 HOME");
  preferences.end();

  deviceName.trim();
  if (deviceName.length() == 0 || deviceName.length() > 24) {
    deviceName = "N2 HOME";
  }

  Serial.print("[N2] DEVICE NAME LOADED: ");
  Serial.println(deviceName);
  Serial.print("[N2] DEVICE MAC: ");
  Serial.println(WiFi.macAddress());
}

void saveDeviceIdentity(const String &name) {
  String cleanName = name;
  cleanName.trim();
  if (cleanName.length() == 0 || cleanName.length() > 24) return;

  // Match the dashboard validation: letters, digits, spaces, dash, underscore.
  for (size_t i = 0; i < cleanName.length(); ++i) {
    const char c = cleanName[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_')) {
      return;
    }
  }

  preferences.begin("N2", false);
  preferences.putString("device_name", cleanName);
  preferences.end();

  deviceName = cleanName;
  Serial.print("[N2] DEVICE NAME SAVED: ");
  Serial.println(deviceName);
}

// ============================================================
// BLYNK CLOUD HTTPS API CREDENTIALS + SYNCHRONIZATION
// ============================================================
// Template ID/Name are retained as device metadata for compatibility with
// existing local dashboard/NVS records. HTTPS Device API authentication uses
// only the per-device Auth Token.
void loadBlynkConfig() {
  preferences.begin("N2", true);
  blynkTemplateId = preferences.getString("blynk_tid", "");
  blynkTemplateName = preferences.getString("blynk_tname", "");
  blynkAuthToken = preferences.getString("blynk_token", "");
  preferences.end();

  blynkTemplateId.trim();
  blynkTemplateName.trim();
  blynkAuthToken.trim();

  blynkConfigured = blynkTemplateId.startsWith("TMPL") &&
                    blynkTemplateId.length() >= 8 &&
                    blynkTemplateId.length() <= 39 &&
                    blynkTemplateName.length() > 0 &&
                    blynkTemplateName.length() <= 63 &&
                    blynkAuthToken.length() >= 16 &&
                    blynkAuthToken.length() <= 64;
  blynkConnected = false;
  Serial.printf("[N2] BLYNK HTTPS CONFIG: %s\n", blynkConfigured ? "READY" : "NEEDS SETUP FROM SYSTEM TAB");
}

bool validBlynkConfig(const String &templateId, const String &templateName, const String &token) {
  return templateId.startsWith("TMPL") && templateId.length() >= 8 && templateId.length() <= 39 &&
         templateName.length() > 0 && templateName.length() <= 63 &&
         token.length() >= 16 && token.length() <= 64;
}

void saveBlynkConfig(String templateId, String templateName, String token) {
  templateId.trim(); templateName.trim(); token.trim();
  if (!validBlynkConfig(templateId, templateName, token)) return;

  preferences.begin("N2", false);
  preferences.putString("blynk_tid", templateId);
  preferences.putString("blynk_tname", templateName);
  preferences.putString("blynk_token", token);
  preferences.end();

  if (blynkConfigMutex) xSemaphoreTake(blynkConfigMutex, portMAX_DELAY);
  blynkTemplateId = templateId;
  blynkTemplateName = templateName;
  blynkAuthToken = token;
  blynkConfigured = true;
  ++blynkConfigGeneration;
  if (blynkConfigMutex) xSemaphoreGive(blynkConfigMutex);
  blynkConnected = false;
  Serial.println("[N2] BLYNK HTTPS API CREDENTIALS SAVED TO NVS");
}

void clearBlynkConfig() {
  preferences.begin("N2", false);
  preferences.remove("blynk_tid");
  preferences.remove("blynk_tname");
  preferences.remove("blynk_token");
  preferences.end();

  if (blynkConfigMutex) xSemaphoreTake(blynkConfigMutex, portMAX_DELAY);
  blynkTemplateId = "";
  blynkTemplateName = "";
  blynkAuthToken = "";
  blynkConfigured = false;
  ++blynkConfigGeneration;
  if (blynkConfigMutex) xSemaphoreGive(blynkConfigMutex);
  blynkConnected = false;
  Serial.println("[N2] BLYNK HTTPS CONFIGURATION CLEARED");
}

// Extract one integer member from the small JSON object returned by
// /external/api/get. Missing or non-integer values are ignored safely.
bool readJsonPinInt(const String &json, const char *pin, int &value) {
  String key = String("\"") + pin + "\"";
  int keyAt = json.indexOf(key);
  if (keyAt < 0) return false;
  int colonAt = json.indexOf(':', keyAt + key.length());
  if (colonAt < 0) return false;
  int pos = colonAt + 1;
  while (pos < (int)json.length() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
  int start = pos;
  if (pos < (int)json.length() && json[pos] == '-') ++pos;
  while (pos < (int)json.length() && json[pos] >= '0' && json[pos] <= '9') ++pos;
  if (pos == start || (pos == start + 1 && json[start] == '-')) return false;
  if (pos < (int)json.length() && json[pos] != ',' && json[pos] != '}' && json[pos] != ' ' && json[pos] != '\r' && json[pos] != '\n') return false;
  value = json.substring(start, pos).toInt();
  return true;
}

String urlEncodeToken(const String &token) {
  String encoded;
  encoded.reserve(token.length() * 3);
  const char *hex = "0123456789ABCDEF";
  for (size_t i = 0; i < token.length(); ++i) {
    uint8_t c = (uint8_t)token[i];
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded += (char)c;
    } else {
      encoded += '%'; encoded += hex[c >> 4]; encoded += hex[c & 0x0F];
    }
  }
  return encoded;
}

bool blynkHttpsRequest(const String &url, String *responseBody = nullptr) {
  if (WiFi.status() != WL_CONNECTED) return false;
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 10) || timeinfo.tm_year < (2024 - 1900)) {
    Serial.println("[N2 HTTPS] WAITING FOR VALID NTP TIME; TLS NOT STARTED");
    return false;
  }

  WiFiClientSecure tlsClient;
  tlsClient.setHandshakeTimeout(3);
  // Arduino-ESP32 3.3.x: full Mozilla root bundle, chain + hostname validation.
  // Never downgrade to setInsecure() if certificate verification fails.
  tlsClient.useBuiltinCACertBundle();

  HTTPClient https;
  https.setConnectTimeout(1200);
  https.setTimeout(1200);
  https.setReuse(false);
  if (!https.begin(tlsClient, url)) return false;
  const int status = https.GET();
  const bool ok = status >= 200 && status < 300;
  if (ok && responseBody) *responseBody = https.getString();
  if (!ok) Serial.printf("[N2 HTTPS] REQUEST FAILED, HTTP=%d\n", status);
  https.end();
  tlsClient.stop();
  return ok;
}

bool pollBlynkRelayDatastreams(const String &token, String &body) {
  String url = String(BLYNK_API_BASE) + "/get?token=" + urlEncodeToken(token) + "&v0&v1&v2&v3";
  return blynkHttpsRequest(url, &body);
}

bool pushBlynkRelayDatastreams(const String &token, const bool desiredStates[4], uint8_t mask) {
  if (!mask) return true;
  String url = String(BLYNK_API_BASE) + "/batch/update?token=" + urlEncodeToken(token);
  for (uint8_t ch = 0; ch < RELAY_COUNT; ++ch) {
    if (!(mask & (1U << ch))) continue;
    url += "&v"; url += String(ch); url += "="; url += desiredStates[ch] ? "1" : "0";
  }
  return blynkHttpsRequest(url, nullptr);
}

void blynkHttpsWorker(void *parameter) {
  bool desiredStates[4] = {false, false, false, false};
  uint8_t pendingMask = 0;
  bool connected = false;
  uint32_t seenGeneration = blynkConfigGeneration;
  String token;
  bool tokenLoaded = false;
  uint8_t retryExponent = 0;
  unsigned long retryInterval = BLYNK_RETRY_BASE_MS;
  unsigned long lastAttempt = 0;
  unsigned long lastPoll = 0;

  for (;;) {
    // Coalesce relay updates in one-slot queues, so a rapid series of toggles
    // cannot grow memory or block the real-time local control loop.
    for (uint8_t ch = 0; ch < RELAY_COUNT; ++ch) {
      uint8_t state = 0;
      if (blynkUploadQueues[ch] && xQueueReceive(blynkUploadQueues[ch], &state, 0) == pdTRUE) {
        desiredStates[ch] = state == 1;
        pendingMask |= (uint8_t)(1U << ch);
      }
    }

    bool configured = false;
    uint32_t generation = seenGeneration;
    if (blynkConfigMutex) xSemaphoreTake(blynkConfigMutex, portMAX_DELAY);
    configured = blynkConfigured;
    generation = blynkConfigGeneration;
    if (!tokenLoaded || generation != seenGeneration) token = blynkAuthToken;
    if (blynkConfigMutex) xSemaphoreGive(blynkConfigMutex);

    if (!tokenLoaded || generation != seenGeneration) {
      seenGeneration = generation;
      tokenLoaded = true;
      connected = false;
      blynkConnected = false;
      retryExponent = 0;
      retryInterval = 1000UL;
      lastAttempt = 0;
    }

    if (!configured || token.length() < 16 || WiFi.status() != WL_CONNECTED) {
      connected = false;
      blynkConnected = false;
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

    const unsigned long now = millis();
    if (!connected) {
      if ((unsigned long)(now - lastAttempt) < retryInterval) {
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      lastAttempt = now;
      String initialBody;
      if (!pollBlynkRelayDatastreams(token, initialBody)) {
        blynkConnected = false;
        if (retryExponent < 5) ++retryExponent;
        retryInterval = BLYNK_RETRY_BASE_MS << retryExponent;
        if (retryInterval > BLYNK_RETRY_MAX_MS) retryInterval = BLYNK_RETRY_MAX_MS;
        Serial.printf("[N2 HTTPS] CLOUD OFFLINE; RETRY IN %lu ms\n", retryInterval);
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      connected = true;
      blynkConnected = true;
      retryExponent = 0;
      retryInterval = BLYNK_RETRY_BASE_MS;

      // Snapshot the current physical/local state before publishing it.
      // Without this, desiredStates[] remains initialized to all-false and a
      // cloud reconnect can incorrectly switch every relay OFF.
      for (uint8_t ch = 0; ch < RELAY_COUNT; ++ch) {
        desiredStates[ch] = channelState[ch];
      }
      pendingMask = (uint8_t)((1U << RELAY_COUNT) - 1U);
      lastPoll = millis();
      Serial.println("[N2 HTTPS] BLYNK CLOUD HTTPS CONNECTED");
      continue;
    }

    if (pendingMask) {
      if (pushBlynkRelayDatastreams(token, desiredStates, pendingMask)) {
        pendingMask = 0;
      } else {
        connected = false;
        blynkConnected = false;
        lastAttempt = millis();
        if (retryExponent < 5) ++retryExponent;
        retryInterval = BLYNK_RETRY_BASE_MS << retryExponent;
        if (retryInterval > BLYNK_RETRY_MAX_MS) retryInterval = BLYNK_RETRY_MAX_MS;
      }
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    if ((unsigned long)(now - lastPoll) >= BLYNK_INTERVAL) {
      String body;
      if (pollBlynkRelayDatastreams(token, body)) {
        const char *pins[4] = {"v0", "v1", "v2", "v3"};
        for (uint8_t ch = 0; ch < RELAY_COUNT; ++ch) {
          int value = 0;
          if (readJsonPinInt(body, pins[ch], value) && (value == 0 || value == 1)) {
            uint8_t command = (uint8_t)value;
            if (blynkCommandQueues[ch]) xQueueOverwrite(blynkCommandQueues[ch], &command);
          }
        }
        lastPoll = millis();
      } else {
        connected = false;
        blynkConnected = false;
        lastAttempt = millis();
        if (retryExponent < 5) ++retryExponent;
        retryInterval = BLYNK_RETRY_BASE_MS << retryExponent;
        if (retryInterval > BLYNK_RETRY_MAX_MS) retryInterval = BLYNK_RETRY_MAX_MS;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

void startBlynkHttpsWorker() {
  if (blynkHttpsTaskHandle) return;
  blynkConfigMutex = xSemaphoreCreateMutex();
  if (!blynkConfigMutex) {
    Serial.println("[N2 HTTPS] ERROR: CONFIG MUTEX ALLOCATION FAILED");
    return;
  }
  for (uint8_t ch = 0; ch < RELAY_COUNT; ++ch) {
    blynkUploadQueues[ch] = xQueueCreate(1, sizeof(uint8_t));
    blynkCommandQueues[ch] = xQueueCreate(1, sizeof(uint8_t));
    if (!blynkUploadQueues[ch] || !blynkCommandQueues[ch]) {
      Serial.println("[N2 HTTPS] ERROR: RELAY QUEUE ALLOCATION FAILED");
      for (uint8_t i = 0; i < RELAY_COUNT; ++i) {
        if (blynkUploadQueues[i]) { vQueueDelete(blynkUploadQueues[i]); blynkUploadQueues[i] = nullptr; }
        if (blynkCommandQueues[i]) { vQueueDelete(blynkCommandQueues[i]); blynkCommandQueues[i] = nullptr; }
      }
      vSemaphoreDelete(blynkConfigMutex);
      blynkConfigMutex = nullptr;
      return;
    }
  }
  const BaseType_t created = xTaskCreatePinnedToCore(
    blynkHttpsWorker, "N2_BlynkHTTPS", 8192, nullptr, 1,
    &blynkHttpsTaskHandle, 0);
  if (created != pdPASS) {
    blynkHttpsTaskHandle = nullptr;
    Serial.println("[N2 HTTPS] ERROR: WORKER TASK CREATION FAILED");
    for (uint8_t i = 0; i < RELAY_COUNT; ++i) {
      if (blynkUploadQueues[i]) { vQueueDelete(blynkUploadQueues[i]); blynkUploadQueues[i] = nullptr; }
      if (blynkCommandQueues[i]) { vQueueDelete(blynkCommandQueues[i]); blynkCommandQueues[i] = nullptr; }
    }
    if (blynkConfigMutex) {
      vSemaphoreDelete(blynkConfigMutex);
      blynkConfigMutex = nullptr;
    }
    return;
  }
  Serial.println("[N2 HTTPS] BACKGROUND HTTPS WORKER STARTED (LOCAL LOOP NON-BLOCKING)");
}

// Main loop only applies cloud commands. All HTTPS I/O runs in the worker task,
// keeping buttons, local dashboard, timer and schedules responsive.
void handleBlynk() {
  for (uint8_t ch = 0; ch < RELAY_COUNT; ++ch) {
    uint8_t command = 0;
    if (blynkCommandQueues[ch] && xQueueReceive(blynkCommandQueues[ch], &command, 0) == pdTRUE) {
      if (command == 0 || command == 1) applyChannel(ch, command == 1, false);
    }
  }
}
