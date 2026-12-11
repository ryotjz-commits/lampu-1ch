
/*
 ============================================================
                    N2 HOME V4.5.2
                 PREMIUM SMART HOME SYSTEM
 ============================================================

 BOARD       : ESP32 DEVKIT V1
 FLASH       : 4 MB
 IDE         : ArduinoDroid
 CLOUD       : BLYNK HTTPS DEVICE API (NO MQTT / NO BLYNK PROTOCOL)
 WEB SERVER  : HTTP PORT 80
 WIFI        : AP + STA
 STORAGE     : Preferences
 RELAY       : ACTIVE LOW

 FEATURES:
 - 4 Channel Relay
 - 4 Physical Toggle Buttons
 - Blynk IoT V0-V3
 - Web Dashboard Premium
 - Hybrid Dark / Light Theme
 - Digital Clock and Date
 - Relay Statistics
 - WiFi Scanner Asynchronous
 - AP + STA
 - WiFi Auto Reconnect
 - Blynk HTTPS API polling + retry/backoff
 - WiFi Preferences
 - Runtime Blynk Auth Token configuration (NVS)
 - Per-device friendly name and MAC identity (R10)
 - Live local ESP32 diagnostics API
 - Real-time Device Status
 - Responsive Mobile Dashboard
 - All Relay OFF After Restart (ACTIVE LOW)
 - Safe relay output-latch initialization
 - Physical / Web / Blynk HTTPS state synchronization
 - Loop task watchdog recovery

 RELAY:
 CH1 = GPIO23
 CH2 = GPIO22
 CH3 = GPIO21
 CH4 = GPIO19

 BUTTON:
 CH1 = GPIO32
 CH2 = GPIO33
 CH3 = GPIO25
 CH4 = GPIO26

 BLYNK IOT DATASTREAMS (INTEGER):
 V0 = CH1 = Relay channel 1 (0=OFF, 1=ON)
 V1 = CH2 = Relay channel 2 (0=OFF, 1=ON)
 V2 = CH3 = Relay channel 3 (0=OFF, 1=ON)
 V3 = CH4 = Relay channel 4 (0=OFF, 1=ON)
 Datastream data type: Integer; recommended min=0, max=1, default=0.

 ============================================================
*/


#pragma once

// ============================================================
// 1. BLYNK CLOUD HTTPS API CONFIGURATION
// ============================================================
// Device HTTPS API region confirmed by the owner: Singapore.
static const char BLYNK_API_BASE[] = "https://sgp1.blynk.cloud/external/api";

// ============================================================
// 2. LIBRARIES
// ============================================================

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <esp_task_wdt.h>
#include <esp_idf_version.h>
#include <time.h>

// ============================================================
// 3. HARDWARE CONFIGURATION
// ============================================================

#define RELAY_ON  LOW
#define RELAY_OFF HIGH

#define RELAY_COUNT 4

const uint8_t relayPins[4] = {
  23, 22, 21, 19
};

const uint8_t buttonPins[4] = {
  32, 33, 25, 26
};

const char* channelNames[4] = {
  "Lampu Depan",
  "Lampu Tengah",
  "Lampu Kamar",
  "Kipas Angin"
};

// ============================================================
// 4. NETWORK CONFIGURATION
// ============================================================

// AP credentials are loaded from Preferences (NVS). Defaults are used
// only on first boot or after an explicit NVS/factory erase.
static const char DEFAULT_AP_SSID[] = "N2-HOME";
static const char DEFAULT_AP_PASS[] = "Noke0710"; // Change after first login
String apSSID = DEFAULT_AP_SSID;
String apPASS = DEFAULT_AP_PASS;

// Local browser dashboard uses the standard ESP32 SoftAP subnet.
IPAddress apIP(192, 168, 4, 1);
IPAddress apGateway(192, 168, 4, 1);
IPAddress apSubnet(255, 255, 255, 0);
WebServer server(80);
Preferences preferences;

// ============================================================
// 5. TIMING CONFIGURATION
// ============================================================

const unsigned long DEBOUNCE_TIME = 50;

// Retry is managed by N2 (not WiFi.setAutoReconnect) so STA attempts
// never compete with the SoftAP or the asynchronous scanner.
const unsigned long WIFI_RETRY_BASE_MS = 5000UL;
const unsigned long WIFI_RETRY_MAX_MS  = 60000UL;
const unsigned long BLYNK_INTERVAL = 5000UL;       // HTTPS cloud polling interval
const unsigned long BLYNK_RETRY_BASE_MS = 3000UL;
const unsigned long BLYNK_RETRY_MAX_MS = 60000UL;

const unsigned long STATUS_INTERVAL = 1000;
const unsigned long STATS_SAVE_INTERVAL = 3600000UL; // Save accumulated usage hourly to limit NVS wear
const long GMT_OFFSET_SECONDS = 7L * 3600L; // WIB (Bogor/Jakarta)
const int DAYLIGHT_OFFSET_SECONDS = 0;

unsigned long lastWiFiAttempt = 0;
uint8_t wifiRetryExponent = 0;
unsigned long wifiRetryInterval = WIFI_RETRY_BASE_MS;
volatile bool blynkConnected = false;
SemaphoreHandle_t blynkConfigMutex = nullptr;
QueueHandle_t blynkUploadQueues[4] = {nullptr, nullptr, nullptr, nullptr};
QueueHandle_t blynkCommandQueues[4] = {nullptr, nullptr, nullptr, nullptr};
TaskHandle_t blynkHttpsTaskHandle = nullptr;
uint32_t blynkConfigGeneration = 0;
unsigned long lastStatusLog = 0;
unsigned long lastStatsSave = 0;
unsigned long lastTimerPersist = 0;
unsigned long timerDeadline[4] = {0,0,0,0};
uint32_t timerSavedSeconds[4] = {0,0,0,0};
uint32_t timerEpochDeadline[4] = {0,0,0,0};
bool timerEpochRecovered[4] = {false,false,false,false};
unsigned long timerEpochPendingSince[4] = {0,0,0,0};
unsigned long onStartedAt[4] = {0,0,0,0};
uint32_t totalOnSeconds[4] = {0,0,0,0};
bool scheduleEnabled[4] = {false,false,false,false};
uint16_t scheduleOnMinute[4] = {0,0,0,0};
uint16_t scheduleOffMinute[4] = {0,0,0,0};
bool autoMode = false;
int lastScheduleMinute = -1;

// Loop-task watchdog. Compatible with ESP-IDF 4.x and 5.x.
static const uint32_t LOOP_WDT_TIMEOUT_MS = 10000;
bool loopWatchdogEnabled = false;

// ============================================================
// 6. CHANNEL VARIABLES
// ============================================================

bool channelState[4] = {
  false, false, false, false
};

// ============================================================
// 7. BUTTON VARIABLES
// ============================================================

bool buttonStable[4] = {
  HIGH, HIGH, HIGH, HIGH
};

bool buttonLast[4] = {
  HIGH, HIGH, HIGH, HIGH
};

unsigned long buttonTimer[4] = {
  0, 0, 0, 0
};

// ============================================================
// 8. WIFI VARIABLES
// ============================================================

String wifiSSID = "";
String wifiPASS = "";

bool wifiConfigured = false;

// Blynk device token is editable from the local dashboard and stored in NVS.
String blynkTemplateId = "";
String blynkTemplateName = "";
String blynkAuthToken = "";
bool blynkConfigured = false;

// Per-board friendly name; every ESP32 stores its own value in NVS.
String deviceName = "N2 HOME";


// ============================================================
// 9. SCANNER VARIABLES
// ============================================================

bool scanRunning = false;

// ============================================================
// 10. FUNCTION DECLARATIONS
// ============================================================

void applyChannel(uint8_t ch, bool state,
                  bool updateBlynk = true);

void syncAllChannels();

void handleButtons();

void loadWiFiConfig();
void saveWiFiConfig(String ssid, String pass);
void loadBlynkConfig();
void loadDeviceIdentity();
void saveDeviceIdentity(const String &name);
void saveBlynkConfig(String templateId, String templateName, String token);
void loadAPConfig();
void saveAPConfig(String ssid, String pass);
void startAccessPoint();

void connectWiFi();

void handleWiFi();

void handleBlynk();

void setupWebServer();

void handleState();

void handleSetChannel();

void handleScanStart();

void handleScanStatus();

void handleSaveWiFi();
void handleBlynkConfig();

void handleRoot();
bool requireLocalClient();
void handleSaveAP();

void handleStatusLog();
void setupLoopWatchdog();
void loadAutomationConfig();
void saveAutomationConfig();
void handleAutomation();
void handleTimer();
void handleSchedule();
void handleMode();
void loadPersistentTimers();
void handlePersistentTimerRecovery();
void savePersistentTimer(uint8_t index, uint32_t seconds, uint32_t epochDeadline);
void saveUsageStats();
void startTimeSync();

String jsonEscape(const String &value);

