#pragma once

// ============================================================
// 21. ACCESS CONTROL: LOCAL AP + HOME ROUTER CLIENTS
// Dashboard can be opened from either N2 AP or the same LAN
// as the router connection (STA). No access from unrelated networks.
// ============================================================

bool isInSubnet(IPAddress address, IPAddress network, IPAddress mask) {
  for (uint8_t i = 0; i < 4; i++) {
    if ((address[i] & mask[i]) != (network[i] & mask[i])) return false;
  }
  return true;
}

bool requireLocalClient() {
  IPAddress remote = server.client().remoteIP();

  // Clients connected directly to N2 HOME AP.
  if (isInSubnet(remote, apIP, apSubnet)) return true;

  // Clients connected to the same router/LAN as ESP32 (STA).
  if (WiFi.status() == WL_CONNECTED) {
    IPAddress staIP = WiFi.localIP();
    IPAddress staMask = WiFi.subnetMask();
    if (isInSubnet(remote, staIP, staMask)) return true;
  }

  server.send(403, "text/plain", "ACCESS ALLOWED FROM N2 AP OR HOME LAN ONLY");
  return false;
}


// ============================================================
// 22. JSON ESCAPE
// ============================================================

String jsonEscape(const String &value) {
  String escaped;
  escaped.reserve(value.length() + 8);
  const char *hex = "0123456789abcdef";

  for (size_t i = 0; i < value.length(); ++i) {
    const uint8_t c = (uint8_t)value[i];
    switch (c) {
      case '\\': escaped += "\\\\"; break;
      case '\"':  escaped += "\\\""; break;
      case '\n':  escaped += "\\n"; break;
      case '\r':  escaped += "\\r"; break;
      case '\t':  escaped += "\\t"; break;
      case '\b':  escaped += "\\b"; break;
      case '\f':  escaped += "\\f"; break;
      default:
        if (c < 0x20) {
          escaped += "\\u00";
          escaped += hex[c >> 4];
          escaped += hex[c & 0x0F];
        } else {
          escaped += (char)c;
        }
        break;
    }
  }
  return escaped;
}

// ============================================================
// 23. DEVICE STATE API
// ============================================================

void handleState() {

  const unsigned long diagStart = millis();
  Serial.println("[DIAG] API_STATE_BEGIN");
  String json = "{";

  json += "\"wifi\":";

  json += WiFi.status() == WL_CONNECTED
          ? "true" : "false";

  json += ",\"blynk\":";

  json += blynkConnected
          ? "true" : "false";

  json += ",\"ip\":\"";

  if (WiFi.status() == WL_CONNECTED) {

    json += WiFi.localIP().toString();

  } else {

    json += WiFi.softAPIP().toString();
  }

  json += "\",\"rssi\":";

  json += WiFi.status() == WL_CONNECTED
          ? String(WiFi.RSSI()) : "0";

  json += ",\"apSSID\":\"";
  json += jsonEscape(apSSID);
  json += "\",\"apIP\":\"";
  json += WiFi.softAPIP().toString();
  json += "\"";

  uint8_t active = 0;

  for (uint8_t i = 0; i < RELAY_COUNT; i++) {

    if (channelState[i]) active++;
  }

  json += ",\"active\":";
  json += String(active);

  json += ",\"channels\":[";

  for (uint8_t i = 0; i < RELAY_COUNT; i++) {

    json += channelState[i] ? "1" : "0";

    if (i < RELAY_COUNT - 1) {
      json += ",";
    }
  }

  json += "],\"mode\":\"";
  json += autoMode ? "AUTO" : "MANUAL";
  json += "\",\"timeSynced\":";
  struct tm timeinfo;
  json += getLocalTime(&timeinfo, 5) ? "true" : "false";
  json += ",\"timers\":[";
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    uint32_t remaining = timerDeadline[i] == 0 ? 0 : (long)(timerDeadline[i] - millis()) > 0 ? (uint32_t)((timerDeadline[i] - millis()) / 1000UL) : 0;
    json += String(remaining);
    if (i < RELAY_COUNT - 1) json += ",";
  }
  json += "],\"usageSeconds\":[";
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    uint32_t used = totalOnSeconds[i];
    if (channelState[i]) used += (uint32_t)((millis() - onStartedAt[i]) / 1000UL);
    json += String(used);
    if (i < RELAY_COUNT - 1) json += ",";
  }
  json += "],\"scheduleEnabled\":[";
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    json += scheduleEnabled[i] ? "true" : "false";
    if (i < RELAY_COUNT - 1) json += ",";
  }
  json += "],\"scheduleOn\":[";
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    json += String(scheduleOnMinute[i]);
    if (i < RELAY_COUNT - 1) json += ",";
  }
  json += "],\"scheduleOff\":[";
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    json += String(scheduleOffMinute[i]);
    if (i < RELAY_COUNT - 1) json += ",";
  }
  json += "]}";

  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.send(
    200,
    "application/json",
    json
  );
  Serial.printf("[DIAG] API_STATE_END duration=%lu ms\n", millis() - diagStart);
}

// ============================================================
// 24. CHANNEL CONTROL API
// ============================================================

void handleSetChannel() {

  if (!server.hasArg("ch") ||
      !server.hasArg("state")) {

    server.send(
      400,
      "application/json",
      "{\"ok\":false,\"error\":\"INVALID REQUEST\"}"
    );

    return;
  }

  String chArg = server.arg("ch");
  String stateArg = server.arg("state");

  if (chArg.length() != 1 ||
      stateArg.length() != 1) {

    server.send(
      400,
      "application/json",
      "{\"ok\":false,\"error\":\"INVALID VALUE\"}"
    );

    return;
  }

  if ((chArg != "1" && chArg != "2" && chArg != "3" && chArg != "4") ||
      (stateArg != "0" && stateArg != "1")) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"INVALID VALUE\"}");
    return;
  }

  int ch = chArg.toInt();
  int state = stateArg.toInt();

  if (ch < 1 || ch > RELAY_COUNT ||
      (state != 0 && state != 1)) {

    server.send(
      400,
      "application/json",
      "{\"ok\":false,\"error\":\"OUT OF RANGE\"}"
    );

    return;
  }

  applyChannel(ch - 1, state == 1, true);

  server.send(
    200,
    "application/json",
    "{\"ok\":true}"
  );
}

// ============================================================
// SYSTEM HEALTH SNAPSHOT
// ============================================================
void handleSystemHealth() {
  const bool wifiUp = WiFi.status() == WL_CONNECTED;
  String json = "{\"wifiConnected\":";
  json += wifiUp ? "true" : "false";
  json += ",\"blynkConnected\":";
  json += blynkConnected ? "true" : "false";
  json += ",\"blynkConfigured\":";
  json += blynkConfigured ? "true" : "false";
  json += ",\"ip\":\"" + (wifiUp ? WiFi.localIP().toString() : WiFi.softAPIP().toString()) + "\"";
  json += ",\"rssi\":" + String(wifiUp ? WiFi.RSSI() : 0);
  json += ",\"wifiChannel\":" + String(wifiUp ? WiFi.channel() : 0);
  json += ",\"apClients\":" + String(WiFi.softAPgetStationNum());
  json += ",\"freeHeap\":" + String(ESP.getFreeHeap());
  json += ",\"uptimeSeconds\":" + String(millis() / 1000UL);
  json += ",\"chipModel\":\"" + jsonEscape(ESP.getChipModel()) + "\"";
  json += ",\"deviceName\":\"" + jsonEscape(deviceName) + "\"";
  json += ",\"mac\":\"" + WiFi.macAddress() + "\"";
  json += "}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

// ============================================================
// 25. ASYNCHRONOUS WIFI SCAN
// ============================================================

static unsigned long scanStartedAt = 0;
static const unsigned long WIFI_SCAN_TIMEOUT_MS = 30000UL;
static bool scanResultReady = false;
static String scanResultJson = "";

// Called from loop() as well as the HTTP status handler. The scan therefore
// completes/caches even if the phone briefly disconnects while the shared
// AP+STA radio visits other 2.4 GHz channels.
void serviceWiFiScan() {
  if (!scanRunning) return;

  const int result = WiFi.scanComplete();
  if (result == WIFI_SCAN_RUNNING) {
    if ((unsigned long)(millis() - scanStartedAt) < WIFI_SCAN_TIMEOUT_MS) return;
    Serial.println("[WIFI SCAN] timeout - cleaning scan state");
    scanResultJson = "{\"scanning\":false,\"error\":\"SCAN TIMEOUT\",\"networks\":[]}";
    scanResultReady = true;
    WiFi.scanDelete();
    scanRunning = false;
    return;
  }

  if (result < 0) {
    Serial.printf("[WIFI SCAN] failed, code=%d\n", result);
    scanResultJson = "{\"scanning\":false,\"error\":\"SCAN FAILED\",\"networks\":[]}";
    scanResultReady = true;
    WiFi.scanDelete();
    scanRunning = false;
    return;
  }

  String json;
  json.reserve(128 + (size_t)result * 112);
  json = "{\"scanning\":false,\"count\":";
  json += String(result);
  json += ",\"networks\":[";

  for (int i = 0; i < result; ++i) {
    if (i) json += ",";
    const String ssid = WiFi.SSID(i);
    json += "{\"ssid\":\"";
    json += jsonEscape(ssid);
    json += "\",\"hidden\":";
    json += ssid.length() == 0 ? "true" : "false";
    json += ",\"rssi\":";
    json += String(WiFi.RSSI(i));
    json += ",\"channel\":";
    json += String(WiFi.channel(i));
    json += ",\"secure\":";
    json += WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true";
    json += "}";
  }
  json += "]}";

  Serial.printf("[WIFI SCAN] completed: %d network(s)\n", result);
  for (int i = 0; i < result; ++i) {
    Serial.printf("[WIFI SCAN] %02d: %s | RSSI %d dBm | CH %u\n",
                  i + 1, WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i));
  }

  // Cache before deleting the ESP-IDF scan records.
  scanResultJson = json;
  scanResultReady = true;
  WiFi.scanDelete();
  scanRunning = false;
}

void handleScanStart() {
  // A full 2.4 GHz scan makes the single ESP32 radio hop across channels.
  // Refuse to scan while a phone is using the SoftAP dashboard, otherwise
  // the browser may lose its local connection during the scan.
  if (WiFi.softAPgetStationNum() > 0) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(409, "application/json",
      "{\"ok\":false,\"message\":\"Pemindaian ditunda: putuskan HP dari N2-HOME terlebih dahulu agar koneksi lokal tidak terputus.\"}");
    return;
  }

  if (scanRunning) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(409, "application/json", "{\"ok\":false,\"message\":\"Pemindaian sedang berjalan\"}");
    return;
  }

  WiFi.scanDelete();
  scanResultReady = false;
  scanResultJson = "";

  // Asynchronous active scan. AP remains configured in AP+STA mode; because
  // ESP32 has one 2.4 GHz radio, connected phones may pause briefly while
  // the radio scans. The dashboard retries status requests during that pause.
  const int result = WiFi.scanNetworks(true, true, false, 120, 0);
  Serial.printf("[WIFI SCAN] start requested, return=%d, mode=%d\n",
                result, (int)WiFi.getMode());

  if (result == WIFI_SCAN_FAILED || (result < 0 && result != WIFI_SCAN_RUNNING)) {
    scanRunning = false;
    WiFi.scanDelete();
    server.sendHeader("Cache-Control", "no-store");
    server.send(503, "application/json", "{\"ok\":false,\"message\":\"ESP32 gagal memulai pemindaian WiFi\"}");
    return;
  }

  scanStartedAt = millis();
  scanRunning = true;
  server.sendHeader("Cache-Control", "no-store");
  server.send(202, "application/json", "{\"ok\":true,\"scanning\":true}");
}

void handleScanStatus() {
  serviceWiFiScan();
  server.sendHeader("Cache-Control", "no-store");

  if (scanRunning) {
    server.send(200, "application/json", "{\"scanning\":true}");
  } else if (scanResultReady && scanResultJson.length()) {
    server.send(200, "application/json", scanResultJson);
  } else {
    server.send(200, "application/json",
      "{\"scanning\":false,\"count\":0,\"networks\":[],\"message\":\"Belum ada hasil scan. Tekan scan terlebih dahulu.\"}");
  }
}
// ============================================================
// 27. WIFI SAVE HANDLER
// ============================================================

void handleSaveWiFi() {

  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  ssid.trim();

  if (ssid.length() == 0 || ssid.length() > 32 ||
      pass.length() > 63 || (pass.length() > 0 && pass.length() < 8)) {
    server.send(400, "application/json",
      "{\"ok\":false,\"error\":\"SSID wajib 1-32 karakter; password kosong untuk jaringan terbuka atau 8-63 karakter\"}");
    return;
  }

  saveWiFiConfig(ssid, pass);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json",
    "{\"ok\":true,\"message\":\"Konfigurasi tersimpan. ESP32 sedang menghubungkan WiFi.\"}");
}


// ============================================================
// PER-DEVICE IDENTITY API (local clients only)
// ============================================================
void handleDeviceConfig() {
  if (server.method() == HTTP_GET) {
    String json = "{\"name\":\"" + jsonEscape(deviceName) + "\",\"mac\":\"" + WiFi.macAddress() + "\",\"templateId\":\"" + jsonEscape(blynkTemplateId) + "\",\"templateName\":\"" + jsonEscape(blynkTemplateName) + "\"}";
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
    return;
  }
  String name = server.arg("name");
  name.trim();
  if (name.length() == 0 || name.length() > 24) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"Nama perangkat wajib 1-24 karakter\"}");
    return;
  }
  for (size_t i = 0; i < name.length(); ++i) {
    const char c = name[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_')) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"Gunakan huruf, angka, spasi, - atau _ saja\"}");
      return;
    }
  }
  saveDeviceIdentity(name);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", "{\"ok\":true,\"message\":\"Nama perangkat disimpan di NVS.\"}");
}

// ============================================================
// BLYNK TOKEN CONFIGURATION API (local clients only)
// ============================================================
void handleForgetWiFi() {
  preferences.begin("N2", false);
  preferences.remove("ssid");
  preferences.remove("pass");
  preferences.end();
  wifiSSID = "";
  wifiPASS = "";
  wifiConfigured = false;
  WiFi.disconnect(false, false); // Keep N2 SoftAP available.
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json",
    "{\"ok\":true,\"message\":\"Kredensial router dihapus. Hotspot N2 tetap aktif.\"}");
  Serial.println("[N2] ROUTER WIFI CREDENTIALS CLEARED FROM NVS");
}

void handleClearBlynkConfig() {
  clearBlynkConfig();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json",
    "{\"ok\":true,\"message\":\"Metadata Template dan Auth Token Blynk dihapus dari NVS.\"}");
}

void handleBlynkConfig() {
  if (server.method() == HTTP_GET) {
    String json = "{\"configured\":";
    json += blynkConfigured ? "true" : "false";
    json += ",\"connected\":";
    json += blynkConnected ? "true" : "false";
    json += ",\"templateId\":\"";
    json += jsonEscape(blynkTemplateId);
    json += "\",\"templateName\":\"";
    json += jsonEscape(blynkTemplateName);
    json += "\",\"tokenStored\":";
    json += blynkAuthToken.length() >= 16 ? "true" : "false";
    json += "}";
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
    return;
  }

  String templateId = server.arg("templateId");
  String templateName = server.arg("templateName");
  String token = server.arg("token");
  templateId.trim();
  templateName.trim();
  token.trim();

  bool templateIdCharsValid = true;
  for (size_t i = 0; i < templateId.length(); ++i) {
    const char c = templateId[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '-')) {
      templateIdCharsValid = false;
      break;
    }
  }
  if (templateId.length() < 8 || templateId.length() >= 40 ||
      !templateId.startsWith("TMPL") || !templateIdCharsValid) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"Template ID harus diawali TMPL, 8-39 karakter, dan hanya memakai huruf/angka/_/-.\"}");
    return;
  }
  if (templateName.length() == 0 || templateName.length() >= 64) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"Template Name wajib diisi (maksimal 63 karakter).\"}");
    return;
  }
  if (token.length() < 16 || token.length() > 64) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"Device Auth Token wajib 16-64 karakter.\"}");
    return;
  }

  saveBlynkConfig(templateId, templateName, token);
  if (!blynkConfigured) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"Konfigurasi Blynk tidak valid.\"}");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json",
    "{\"ok\":true,\"message\":\"Template ID, Template Name, dan Auth Token tersimpan. ESP32 mencoba mengakses Blynk Cloud melalui HTTPS API.\"}");
}

// ============================================================
// 28. ACCESS POINT CONFIGURATION SAVE
// New credentials are stored in Preferences, then ESP32 restarts.
// ============================================================

void handleSaveAP() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  ssid.trim();

  if (ssid.length() == 0 || ssid.length() > 32 ||
      pass.length() < 8 || pass.length() > 63) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"SSID 1-32 karakter; password 8-63 karakter\"}");
    return;
  }

  saveAPConfig(ssid, pass);
  server.send(200, "application/json",
              "{\"ok\":true,\"message\":\"AP credentials saved; restarting\"}");
  delay(1200);
  ESP.restart();
}

// ============================================================
// 29. WEB ROOT HANDLER
// ============================================================

void handleRoot() {

  const unsigned long diagStart = millis();
  Serial.printf("[DIAG] ROOT_BEGIN html_bytes=%u free_heap=%u\n",
                (unsigned)strlen_P(INDEX_HTML), (unsigned)ESP.getFreeHeap());
  server.send_P(
    200,
    "text/html",
    INDEX_HTML
  );
  Serial.printf("[DIAG] ROOT_END duration=%lu ms free_heap=%u\n",
                millis() - diagStart, (unsigned)ESP.getFreeHeap());
}

// ============================================================
// 30. WEB SERVER ROUTES
// ============================================================

void setupWebServer() {

  server.on("/", HTTP_GET, []() {
    if (requireLocalClient()) handleRoot();
  });

  server.on("/api/state", HTTP_GET, []() {
    if (requireLocalClient()) handleState();
  });

  server.on("/api/set", HTTP_POST, []() {
    if (requireLocalClient()) handleSetChannel();
  });
  server.on("/api/timer", HTTP_POST, []() {
    if (requireLocalClient()) handleTimer();
  });
  server.on("/api/schedule", HTTP_POST, []() {
    if (requireLocalClient()) handleSchedule();
  });
  server.on("/api/mode", HTTP_POST, []() {
    if (requireLocalClient()) handleMode();
  });

  server.on("/api/system/health", HTTP_GET, []() {
    if (requireLocalClient()) handleSystemHealth();
  });

  server.on("/api/wifi/config", HTTP_GET, []() {
    if (!requireLocalClient()) return;
    String json = "{\"configured\":";
    json += wifiConfigured ? "true" : "false";
    json += ",\"ssid\":\"" + jsonEscape(wifiSSID) + "\",\"connected\":";
    json += WiFi.status() == WL_CONNECTED ? "true" : "false";
    json += ",\"ip\":\"";
    json += WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("");
    json += "\",\"rssi\":";
    json += WiFi.status() == WL_CONNECTED ? String(WiFi.RSSI()) : String("0");
    json += "}";
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
  });

  server.on("/api/device/config", HTTP_GET, []() {
    if (requireLocalClient()) handleDeviceConfig();
  });
  server.on("/api/device/config", HTTP_POST, []() {
    if (requireLocalClient()) handleDeviceConfig();
  });

  server.on("/api/blynk/config", HTTP_GET, []() {
    if (requireLocalClient()) handleBlynkConfig();
  });
  server.on("/api/blynk/config", HTTP_POST, []() {
    if (requireLocalClient()) handleBlynkConfig();
  });
  server.on("/api/blynk/clear", HTTP_POST, []() {
    if (requireLocalClient()) handleClearBlynkConfig();
  });
  server.on("/api/wifi/forget", HTTP_POST, []() {
    if (requireLocalClient()) handleForgetWiFi();
  });

  server.on("/api/scan", HTTP_GET, []() {
    if (requireLocalClient()) handleScanStart();
  });
  server.on("/api/scan/status", HTTP_GET, []() {
    if (requireLocalClient()) handleScanStatus();
  });
  server.on("/savewifi", HTTP_POST, []() {
    if (requireLocalClient()) handleSaveWiFi();
  });
  server.on("/saveap", HTTP_POST, []() {
    if (requireLocalClient()) handleSaveAP();
  });

  // Browser-only mode: do not intercept OS connectivity probes and do not
  // redirect unknown URLs. Open the AP IP or the ESP32 STA IP from the router LAN.
  server.onNotFound([]() {
    if (requireLocalClient()) {
      server.send(404, "text/plain", "N2 HOME: PAGE NOT FOUND. OPEN http://192.168.4.1/");
    }
  });

  server.begin();
  Serial.println("[N2] WEB SERVER STARTED - BROWSER MODE - LOCAL ACCESS");
  Serial.println("[N2] AP URL: http://192.168.4.1/");
  Serial.println("[N2] When connected to router, use the ESP32 STA IP shown below.");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("[N2] ROUTER URL: http://");
    Serial.println(WiFi.localIP());
  }
}
