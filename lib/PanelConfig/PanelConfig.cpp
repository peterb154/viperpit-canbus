#include "PanelConfig.h"

// WiFi config variables are now defined via build flags
// No need to define them here - they come from platformio.ini build_flags
const int OTA_PORT = 3232;

WiFiServer* PanelConfig::telnetServer = nullptr;
WiFiClient PanelConfig::telnetClient;
uint8_t PanelConfig::currentBacklightLevel = 0;  // Default to OFF

// ---------------------------------------------------------------------------
// WiFi
//
// This used to be an unbounded `while (WiFi.status() != WL_CONNECTED)` loop
// with a single WiFi.begin(). If that one association attempt failed, the
// board sat in setup() FOREVER - no CAN, no telnet, no OTA, no main loop - and
// never retried. setAutoReconnect does not help: it governs re-connecting
// after a connection is lost, not a failed initial association.
//
// That turned a transient into a permanent outage, and it is the best
// explanation for panels that came up dark, never recovered on their own, and
// worked fine when powered in isolation. A true brownout resets the chip,
// which then retries and eventually succeeds; these never did.
//
// Worst of it: a switch panel stuck here is powered and looks alive while
// contributing nothing to the CAN bus. WiFi is only for OTA and telnet - a
// panel must do its real job without it.
// ---------------------------------------------------------------------------

static const char*   s_hostname       = nullptr;
static bool          s_wasConnected   = false;
static bool          s_otaConfigured  = false;
static bool          s_otaStarted     = false;
static unsigned long s_nextRetryMs    = 0;

#define WIFI_INITIAL_WAIT_MS 20000   // bounded; then carry on regardless
#define WIFI_RETRY_INTERVAL_MS 15000

bool PanelConfig::wifiConnected() {
    return WiFi.status() == WL_CONNECTED;
}

// ---------------------------------------------------------------------------
// Reset reason
//
// The ESP32 records WHY it last reset, and we were throwing that away. It is
// the one piece of evidence that settles the recurring "did that board brown
// out?" question: ESP_RST_BROWNOUT says so outright, and no amount of watching
// from the network can distinguish a brownout from a board that simply never
// associated.
//
// Printed at the top of setup() so it survives in the serial log even for a
// board that never reaches WiFi, and repeated over telnet for one that does.
// ---------------------------------------------------------------------------
const char* PanelConfig::resetReasonText() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:  return "POWERON (normal cold boot)";
        case ESP_RST_EXT:      return "EXT (reset pin)";
        case ESP_RST_SW:       return "SW (esp_restart)";
        case ESP_RST_PANIC:    return "PANIC (exception/crash)";
        case ESP_RST_INT_WDT:  return "INT_WDT (interrupt watchdog)";
        case ESP_RST_TASK_WDT: return "TASK_WDT (task watchdog)";
        case ESP_RST_WDT:      return "WDT (other watchdog)";
        case ESP_RST_DEEPSLEEP:return "DEEPSLEEP";
        case ESP_RST_BROWNOUT: return "BROWNOUT  <-- SUPPLY SAGGED";
        case ESP_RST_SDIO:     return "SDIO";
        default:               return "UNKNOWN";
    }
}

void PanelConfig::printResetReason(const char* deviceName) {
    Serial.printf("\n=== %s boot: reset reason = %s ===\n",
                  deviceName, resetReasonText());
}

void PanelConfig::setupWiFi(const char* hostname) {
    s_hostname = hostname;

    // Printed here rather than from each panel's setup(), so every board gets
    // it with no per-file change - the same reason handleOTA() drives
    // handleWiFi(). It lands before the association wait, so it is in the log
    // even for a board that never gets on the network.
    printResetReason(hostname);

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setHostname(hostname);

    // Stagger association. Every panel powers up at the same instant off the
    // same supply, so without this the AP sees the whole fleet trying to
    // associate simultaneously - which is a plausible reason a first attempt
    // fails. Derived from the MAC so it is deterministic per board and needs
    // no coordination.
    uint8_t mac[6];
    WiFi.macAddress(mac);
    unsigned int stagger = (mac[5] % 16) * 180;   // 0 .. 2700 ms
    Serial.printf("WiFi: staggering association by %u ms\n", stagger);
    delay(stagger);

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    Serial.print("Connecting to WiFi");
    unsigned long deadline = millis() + WIFI_INITIAL_WAIT_MS;
    while (WiFi.status() != WL_CONNECTED && millis() < deadline) {
        delay(250);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        s_wasConnected = true;
        Serial.print("Connected! IP: ");
        Serial.println(WiFi.localIP());
        Serial.print("Hostname: ");
        Serial.println(hostname);
    } else {
        Serial.println("WiFi NOT connected - continuing anyway.");
        Serial.println("The panel will keep doing its CAN work; handleWiFi()");
        Serial.println("retries in the background and starts OTA/mDNS if it");
        Serial.println("connects later.");
    }

    s_nextRetryMs = millis() + WIFI_RETRY_INTERVAL_MS;
}

void PanelConfig::handleWiFi() {
    bool connected = (WiFi.status() == WL_CONNECTED);

    if (connected) {
        if (!s_wasConnected) {
            // Late connection. OTA and mDNS could not have registered without
            // an interface, so start them now rather than leaving the board
            // permanently un-flashable.
            s_wasConnected = true;
            Serial.print("WiFi connected (late). IP: ");
            Serial.println(WiFi.localIP());

            if (s_otaConfigured && !s_otaStarted) {
                ArduinoOTA.begin();
                s_otaStarted = true;
                Serial.println("OTA started");
            }
            if (telnetServer) telnetServer->begin();
        }
        return;
    }

    // Disconnected - re-issue begin() periodically. A bare WiFi.begin() after
    // a failed association is what was missing before.
    s_wasConnected = false;
    if (millis() < s_nextRetryMs) return;
    s_nextRetryMs = millis() + WIFI_RETRY_INTERVAL_MS;

    Serial.println("WiFi: retrying association...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void PanelConfig::setupOTA(const char* hostname) {
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.setHostname(hostname);
    
    ArduinoOTA.onStart([]() {
        Serial.println("Starting OTA update...");
    });
    
    ArduinoOTA.onEnd([]() {
        Serial.println("\nOTA Update complete!");
    });
    
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        Serial.printf("Progress: %u%%\r", (progress / (total / 100)));
    });
    
    ArduinoOTA.onError([](ota_error_t error) {
        Serial.printf("Error[%u]: ", error);
        if (error == OTA_AUTH_ERROR) Serial.println("Auth Failed");
        else if (error == OTA_BEGIN_ERROR) Serial.println("Begin Failed");
        else if (error == OTA_CONNECT_ERROR) Serial.println("Connect Failed");
        else if (error == OTA_RECEIVE_ERROR) Serial.println("Receive Failed");
        else if (error == OTA_END_ERROR) Serial.println("End Failed");
    });
    
    s_otaConfigured = true;

    // ArduinoOTA.begin() needs a live interface to bind its listener and
    // register mDNS. Starting it while disconnected leaves the board
    // permanently un-flashable, so defer to handleWiFi() if WiFi is not up.
    if (WiFi.status() == WL_CONNECTED) {
        ArduinoOTA.begin();
        s_otaStarted = true;
        Serial.println("OTA Ready");
    } else {
        Serial.println("OTA configured but deferred - no WiFi yet");
    }
}

void PanelConfig::handleOTA() {
    // Also drives WiFi retry, so panels that already call handleOTA() in their
    // loop get the reconnect behaviour without each one needing an edit.
    handleWiFi();

    if (s_otaStarted) ArduinoOTA.handle();
}

void PanelConfig::setupTelnet(int port) {
    telnetServer = new WiFiServer(port);
    telnetServer->begin();
    Serial.printf("Telnet server started on port %d\n", port);
}

void PanelConfig::handleTelnet() {
    if (telnetServer && telnetServer->hasClient()) {
        if (!telnetClient || !telnetClient.connected()) {
            telnetClient = telnetServer->available();
            telnetPrintln("BMS Console connected!");
            // Reported on connect, not just at boot. printResetReason() writes
            // to Serial, and none of these boards are on USB - so without this
            // the one piece of evidence that distinguishes a brownout from a
            // failed association is unreachable on exactly the boards where it
            // matters.
            telnetPrintln("Last reset: " + String(resetReasonText()));
            telnetPrintln("Uptime: " + String(millis() / 1000) + "s");
        } else {
            telnetServer->available().stop();
        }
    }
}

void PanelConfig::telnetPrintln(const String& message) {
    Serial.println(message);
    if (telnetClient && telnetClient.connected()) {
        telnetClient.println(message);
    }
}

void PanelConfig::setupTWAI() {
    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(TWAI_TX_PIN, TWAI_RX_PIN, TWAI_MODE_NORMAL);
    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    if (twai_driver_install(&g_config, &t_config, &f_config) != ESP_OK) {
        telnetPrintln("TWAI driver install failed!");
        while (1);
    }

    if (twai_start() != ESP_OK) {
        telnetPrintln("TWAI start failed!");
        while (1);
    }

    telnetPrintln("TWAI initialized at 500kbps");
    telnetPrintln("Pins - TX: GPIO" + String(TWAI_TX_PIN) + " (CAN-D), RX: GPIO" + String(TWAI_RX_PIN) + " (CAN-R)");

    // Dump initial CAN status
    delay(100); // Let bus settle
    twai_status_info_t status;
    twai_get_status_info(&status);
    telnetPrintln("CAN Status after init:");
    telnetPrintln("  State: " + String(status.state) + " (0=Running, 1=Recovering, 2=RecoveringBusOff, 3=Stopped)");
    telnetPrintln("  TX Error Counter: " + String(status.tx_error_counter));
    telnetPrintln("  RX Error Counter: " + String(status.rx_error_counter));
    telnetPrintln("  Msgs to TX: " + String(status.msgs_to_tx));
    telnetPrintln("  Msgs to RX: " + String(status.msgs_to_rx));
    telnetPrintln("  TX Failed: " + String(status.tx_failed_count));
    telnetPrintln("  RX Missed: " + String(status.rx_missed_count));
    telnetPrintln("  RX Overrun: " + String(status.rx_overrun_count));
}

bool PanelConfig::sendTWAI(uint32_t id, uint8_t* data, uint8_t length) {
    twai_message_t message;
    message.identifier = id;
    // Use extended ID format (29-bit) for addresses > 0x7FF
    message.flags = (id > 0x7FF) ? TWAI_MSG_FLAG_EXTD : TWAI_MSG_FLAG_NONE;
    message.data_length_code = min((int)length, 8);

    for (int i = 0; i < message.data_length_code; i++) {
        message.data[i] = data[i];
    }

    esp_err_t result = twai_transmit(&message, pdMS_TO_TICKS(10)); // 10ms timeout

    if (result != ESP_OK) {
        // Check TWAI status for better error reporting
        twai_status_info_t status;
        twai_get_status_info(&status);

        telnetPrintln("CAN TX Error: " + String(result));
        telnetPrintln("  State: " + String(status.state));
        telnetPrintln("  TX Error: " + String(status.tx_error_counter));
        telnetPrintln("  RX Error: " + String(status.rx_error_counter));
        telnetPrintln("  TX Failed: " + String(status.tx_failed_count));

        // If bus is off, try to recover
        if (status.state == TWAI_STATE_BUS_OFF) {
            telnetPrintln("Bus is OFF! Attempting recovery...");
            twai_initiate_recovery();
            delay(100);
        }

        return false;
    }

    return true;
}

void PanelConfig::setupBacklight() {
    // Configure PWM for backlight control on GPIO3
    ledcSetup(BACKLIGHT_PWM_CHANNEL, BACKLIGHT_PWM_FREQ, BACKLIGHT_PWM_RESOLUTION);
    ledcAttachPin(BACKLIGHT_PIN, BACKLIGHT_PWM_CHANNEL);

    // Set initial brightness to OFF
    setBacklightBrightness(0);

    telnetPrintln("Backlight PWM configured:");
    telnetPrintln("  Pin: GPIO" + String(BACKLIGHT_PIN));
    telnetPrintln("  Frequency: " + String(BACKLIGHT_PWM_FREQ) + " Hz");
    telnetPrintln("  Resolution: " + String(BACKLIGHT_PWM_RESOLUTION) + " bit");
    telnetPrintln("  Initial level: OFF (0)");
}

void PanelConfig::setBacklightBrightness(uint8_t level) {
    // Map BMS instrLight values to PWM duty cycle
    // 0=OFF (0%), 1=DIM (25%), 2=BRT (100%)
    uint8_t pwm;
    switch (level) {
        case 0:  // OFF
            pwm = 0;
            break;
        case 1:  // DIM
            pwm = 64;  // 25% of 255
            break;
        case 2:  // BRT
        default:
            pwm = 255;  // 100%
            break;
    }

    setBacklightPWM(pwm);

    // Only log if level changed
    if (level != currentBacklightLevel) {
        currentBacklightLevel = level;
        const char* levelNames[] = {"OFF", "DIM", "BRT"};
        telnetPrintln("Backlight: " + String(levelNames[min(level, (uint8_t)2)]) +
                     " (PWM=" + String(pwm) + ")");
    }
}

void PanelConfig::setBacklightPWM(uint8_t dutyCycle) {
    ledcWrite(BACKLIGHT_PWM_CHANNEL, dutyCycle);
}

void PanelConfig::printStatus(const char* deviceName, const char* panelDescription,
                              uint32_t canAddress, const char* dbcMessageName, uint8_t messageLength) {
    telnetPrintln("=== " + String(deviceName) + " Ready ===");
    telnetPrintln("Last reset: " + String(resetReasonText()));
    telnetPrintln("Panel: " + String(panelDescription));
    telnetPrintln("CAN Address: 0x" + String(canAddress, HEX));
    telnetPrintln("DBC Message: " + String(dbcMessageName) + " (" + String(messageLength) + " bytes)");
    telnetPrintln("Architecture: DBC-driven (field pointers)");
}