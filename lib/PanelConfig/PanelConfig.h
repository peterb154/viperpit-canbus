#ifndef PANEL_CONFIG_H
#define PANEL_CONFIG_H

#include <WiFi.h>
#include <ArduinoOTA.h>
#include "driver/twai.h"
#include "esp_system.h"
#include "../wifi_config.h"

class PanelConfig {
public:
    // Why the board last reset. ESP_RST_BROWNOUT is the only direct evidence
    // of a supply sag - from the network, a brownout and a failed association
    // look identical. setupWiFi() prints this automatically, so no panel needs
    // to call it.
    static const char* resetReasonText();
    static void printResetReason(const char* deviceName);

    // setupWiFi no longer blocks forever. It waits a bounded time and then
    // returns whether or not the association succeeded, so a panel always
    // reaches its main loop and keeps doing its CAN job. handleWiFi() must be
    // called from loop() to retry and to bring up OTA/mDNS on a late connect.
    static void setupWiFi(const char* hostname);
    static void handleWiFi();
    static bool wifiConnected();

    static void setupOTA(const char* hostname);
    static void handleOTA();
    static void setupTelnet(int port = 23);
    static void handleTelnet();
    static void telnetPrintln(const String& message);
    static void setupTWAI();
    static bool sendTWAI(uint32_t id, uint8_t* data, uint8_t length);

    // Backlight control functions
    static void setupBacklight();
    static void setBacklightBrightness(uint8_t level);  // 0=OFF, 1=DIM, 2=BRT
    static void setBacklightPWM(uint8_t dutyCycle);     // Raw PWM 0-255

    // Panel status reporting
    static void printStatus(const char* deviceName, const char* panelDescription,
                           uint32_t canAddress, const char* dbcMessageName, uint8_t messageLength);

private:
    static WiFiServer* telnetServer;
    static WiFiClient telnetClient;
    static uint8_t currentBacklightLevel;
};

// TWAI (CAN) bus pin definitions (SN65HVD230) - PCB Hardwired
// GPIO1 → CAN-R (Receiver), GPIO2 → CAN-D (Driver/TX)
#define TWAI_TX_PIN GPIO_NUM_2
#define TWAI_RX_PIN GPIO_NUM_1

// Backlight PWM configuration (PCB hardwired to GPIO3)
// GPIO3 drives gate of transistor that switches ground for panel LEDs
#define BACKLIGHT_PIN 3
#define BACKLIGHT_PWM_CHANNEL 0
#define BACKLIGHT_PWM_FREQ 25000     // 25 kHz - above audible range to prevent whine
#define BACKLIGHT_PWM_RESOLUTION 8   // 8-bit (0-255)
#define BACKLIGHT_DEFAULT_BRIGHTNESS 0  // OFF to save power

// Debug mode for testing
// #define TWAI_DEBUG_LISTEN_ONLY  // Uncomment to enable listen-only mode

// Common CAN IDs
#define CAN_ID_LIGHTBITS_BASE 0x100
#define CAN_ID_FLIGHT_DATA    0x200
#define CAN_ID_ENGINE_DATA    0x300

#endif