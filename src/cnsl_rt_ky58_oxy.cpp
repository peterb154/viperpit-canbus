/**
 * F-16 Right Console - KY58 + Oxygen Panel
 *
 * DBC-Driven Architecture:
 * - GPIO pins mapped directly to DBC struct fields via VIPER_FIELD() macro
 * - No intermediate bit position layer or separate _map.h file
 * - Full IntelliSense support for signal names
 *
 * Panel Hardware:
 * - KY58 Volume encoder (with push button)
 * - KY58 Mode rotary (4-position: P, C, LD, RV)
 * - KY58 Fill rotary (6-position: Z, 1, 2, 3, 4, 5)
 * - KY58 Power rotary (3-position: OFF, ON, TD)
 * - Oxygen controls (future - separate panel)
 *
 * Hardware: ESP32-S3 DevKit C-1
 */

#include <Arduino.h>
#include "PanelConfig.h"
#include "SwitchInput.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"
#include "../lib/CANMessages/viper_helpers.h"

#define DEVICE_NAME "viper-cnsl-rt-ky58-oxy"

// ========================================
// DBC-Driven Switch Input Class
// ========================================

class Ky58OxySwitchInput : public SwitchInput {
private:
    viper_cnsl_rt_ky58_oxy_t _msg;

public:
    Ky58OxySwitchInput()
        : SwitchInput(VIPER_CNSL_RT_KY58_OXY_FRAME_ID, VIPER_CNSL_RT_KY58_OXY_LENGTH) {
        viper_cnsl_rt_ky58_oxy_init(&_msg);
    }

    void setupHardware() {
        // ===== KY58 VOLUME ENCODER =====
        addEncoder(16, 17, 15,
                   VIPER_FIELD(_msg, ky58_vol_cw),
                   VIPER_FIELD(_msg, ky58_vol_ccw),
                   VIPER_FIELD(_msg, ky58_vol_sw));

        // ===== KY58 MODE ROTARY (4-position: P, C, LD, RV) =====
        addSwitch(6, VIPER_FIELD(_msg, ky58_mode_p), true);
        addSwitch(7, VIPER_FIELD(_msg, ky58_mode_c), true);
        addSwitch(5, VIPER_FIELD(_msg, ky58_mode_ld), true);
        addSwitch(4, VIPER_FIELD(_msg, ky58_mode_rv), true);

        // ===== KY58 FILL ROTARY (6-position: Z, 1, 2, 3, 4, 5) =====
        addSwitch(48, VIPER_FIELD(_msg, ky58_fill_z), true);
        addSwitch(45, VIPER_FIELD(_msg, ky58_fill_1), true);
        addSwitch(35, VIPER_FIELD(_msg, ky58_fill_2), true);
        addSwitch(36, VIPER_FIELD(_msg, ky58_fill_3), true);
        addSwitch(37, VIPER_FIELD(_msg, ky58_fill_4), true);
        addSwitch(38, VIPER_FIELD(_msg, ky58_fill_5), true);

        // ===== KY58 POWER ROTARY (3-position: OFF, ON, TD) =====
        addSwitch(47, VIPER_FIELD(_msg, ky58_pwr_off), true);
        addSwitch(21, VIPER_FIELD(_msg, ky58_pwr_on), true);
        addSwitch(20, VIPER_FIELD(_msg, ky58_pwr_td), true);
    }

    int packMessage(uint8_t* buffer, size_t maxLength) override {
        if (maxLength < VIPER_CNSL_RT_KY58_OXY_LENGTH) {
            return -1;
        }

        int result = viper_cnsl_rt_ky58_oxy_pack(buffer, &_msg, maxLength);
        // Pack function returns length on success, negative on error
        return result;
    }
};

// ========================================
// Global Objects
// ========================================

Ky58OxySwitchInput switches;
IndicatorReceiver indicators(true);

// ========================================
// Arduino Setup
// ========================================

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println(DEVICE_NAME " Starting...");

    // Initialize panel infrastructure
    PanelConfig::setupWiFi(DEVICE_NAME);
    PanelConfig::setupOTA(DEVICE_NAME);
    PanelConfig::setupTelnet(23);
    PanelConfig::setupTWAI();
    PanelConfig::setupBacklight();

    // Configure hardware-to-signal mappings
    switches.setupHardware();
    switches.begin();

    // Initialize indicator receiver
    indicators.begin();

    // Print panel status
    PanelConfig::printStatus(DEVICE_NAME, "KY58 Crypto + Oxygen",
                             VIPER_CNSL_RT_KY58_OXY_FRAME_ID, "CNSL_RT_KY58_OXY",
                             VIPER_CNSL_RT_KY58_OXY_LENGTH);
}

// ========================================
// Arduino Loop (runs on Core 1)
// ========================================

void loop() {
    PanelConfig::handleOTA();
    PanelConfig::handleTelnet();
    switches.update();
    delay(1);
}
