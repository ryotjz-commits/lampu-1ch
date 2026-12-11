/*
  N2 HOME V4.5.4 - HTTPS CLOUD EDITION
  Refactor of the user-provided V4.3 source.
  Board: ESP32 DevKit V1
  Relay logic: ACTIVE LOW
  Web access: AP password + manual browser URL (no captive redirect)
*/
#include "N2_Config.h"
#include "N2_Core.h"
#include "N2_Automation.h"
#include "N2_Network.h"
#include "N2_Dashboard.h"
#include "N2_Web.h"

// ============================================================
// 31. SETUP
// ============================================================

void setup() {

  Serial.begin(115200);

  delay(300);

  Serial.println();

  Serial.println("==================================");
  Serial.println("       N2 HOME V4.5.2");
  Serial.println("     PREMIUM SMART HOME SYSTEM");
  Serial.println("==================================");

  // ------------------------------------------
  // INITIALIZE RELAY
  // ------------------------------------------

  for (uint8_t i = 0; i < RELAY_COUNT; i++) {

    // ACTIVE LOW relay: preload OFF (HIGH) before enabling OUTPUT.
    // This reduces software-induced ON pulses during initialization.
    digitalWrite(relayPins[i], RELAY_OFF);
    pinMode(relayPins[i], OUTPUT);
    digitalWrite(relayPins[i], RELAY_OFF);

    channelState[i] = false;
  }

  Serial.println("[N2] RELAYS INITIALIZED OFF");

  // ------------------------------------------
  // INITIALIZE BUTTON
  // ------------------------------------------

  for(uint8_t i=0;i<RELAY_COUNT;i++) {

    pinMode(
      buttonPins[i],
      INPUT_PULLUP
    );

    buttonStable[i] = digitalRead(buttonPins[i]);

    buttonLast[i] = buttonStable[i];

    buttonTimer[i] = millis();
  }

  Serial.println("[N2] BUTTONS INITIALIZED");

  // ------------------------------------------
  // LOAD WIFI CONFIGURATION
  // ------------------------------------------

  clearLegacyAuthConfig();
  loadDeviceIdentity();
  loadWiFiConfig();
  loadBlynkConfig();
  loadAPConfig();
  loadAutomationConfig();
  loadPersistentTimers();

  // ------------------------------------------
  // WIFI MODE: AP-only unless router credentials exist
  // ------------------------------------------

  WiFi.mode(wifiConfigured ? WIFI_AP_STA : WIFI_AP);
  // Favor predictable low-latency local control. STA retries are managed
  // manually and are paused while a phone is attached to the SoftAP.
  WiFi.setAutoReconnect(false);
  WiFi.setSleep(false);
  startTimeSync();

  startAccessPoint();

  // ------------------------------------------
  // START WEB SERVER
  // ------------------------------------------

  setupWebServer();

  // ------------------------------------------
  // BLYNK CLOUD HTTPS API CONFIGURATION
  // ------------------------------------------
  if (blynkConfigured) {
    Serial.println("[N2] BLYNK HTTPS API READY; WAITING FOR WIFI + NTP");
  } else {
    Serial.println("[N2] BLYNK HTTPS NOT CONFIGURED - SET DEVICE TOKEN FROM SYSTEM TAB");
  }

  // ------------------------------------------
  // CONNECT WIFI
  // ------------------------------------------

  if (wifiConfigured) {
    // Do not start an immediate STA scan/association at boot. The AP gets
    // priority; handleWiFi() starts STA only after the AP has been idle for
    // its quiet window (and no phone is connected).
    lastWiFiAttempt = millis();
    Serial.println("[N2] ROUTER WIFI CONFIGURED - STA CONNECT DEFERRED FOR AP STABILITY");
  } else {
    Serial.println("[N2] STANDALONE AP-ONLY MODE - ROUTER WIFI NOT CONFIGURED");
    Serial.println("[N2] USE AP TO CONFIGURE WIFI");
  }

  Serial.println("==================================");
  Serial.println("       N2 HOME V4.5.5 READY");
  Serial.println("==================================");

  // Cloud HTTPS runs on a dedicated worker task so TLS/network waits do not
  // delay physical buttons, local dashboard, timers, or schedules.
  startBlynkHttpsWorker();

  // Enable last so setup/network initialization cannot starve the WDT.
  setupLoopWatchdog();
}

// ============================================================
// 32. MAIN LOOP
// ============================================================

void loop() {

  // Feed only while the main loop is responsive.
  if (loopWatchdogEnabled) {
    esp_task_wdt_reset();
  }

  // Finish/caches asynchronous scans even if the phone temporarily leaves AP.
  serviceWiFiScan();

  // Browser-only local dashboard (no captive DNS or automatic redirect).
  server.handleClient();

  // Physical buttons

  handleButtons();

  // WiFi manager

  handleWiFi();

  // Blynk HTTPS API manager

  handleBlynk();

  // Timers, daily schedules, and persistent usage statistics
  handleAutomation();

  // Status serial monitoring

  if(millis()-lastStatusLog >= STATUS_INTERVAL) {

    lastStatusLog = millis();

    // Keep loop responsive.
  }

  yield();
}

