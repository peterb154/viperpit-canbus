/**
 * F-16 Right Console - Ice & Avionics Panel
 *
 * DBC-Driven Architecture:
 * - GPIO pins mapped directly to DBC struct fields via VIPER_FIELD() macro
 * - No intermediate bit position layer or separate _map.h file
 * - Full IntelliSense support for signal names
 *
 * Panel Hardware:
 * - ANTI_ICE (3-position: ON, AUTO, OFF)
 * - ANT_IFF (3-position: UPPER, NORM, LOWER)
 * - ANT_UHF (3-position: UPPER, NORM, LOWER)
 * - 6× Avionics toggles (MMC, ST_STA, MFD, UFC, MAP, DL)
 * - EGI rotary (7-position)
 * - MIDS rotary (3-position)
 *
 * Hardware: ESP32 DevKit C
 */

#include <Arduino.h>
#include "PanelConfig.h"
#include "SwitchInput.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"
#include "../lib/CANMessages/viper_helpers.h"

#define DEVICE_NAME "viper-cnsl-rt-ice-avionics"

// ========================================
// DBC-Driven Switch Input Class
// ========================================

class IceAvionicsSwitchInput : public SwitchInput {
private:
    viper_cnsl_rt_ice_avionics_t _msg;

public:
    IceAvionicsSwitchInput()
        : SwitchInput(VIPER_CNSL_RT_ICE_AVIONICS_FRAME_ID, VIPER_CNSL_RT_ICE_AVIONICS_LENGTH) {
        viper_cnsl_rt_ice_avionics_init(&_msg);
    }

    void setupHardware() {
        // ===== ANTI-ICE SECTION =====

        // ANTI_ICE (3-position: ON, AUTO, OFF)
        add3PositionSwitch(8, 18,
                          VIPER_FIELD(_msg, anti_ice_on),
                          VIPER_FIELD(_msg, anti_ice_auto),
                          VIPER_FIELD(_msg, anti_ice_off));

        // ===== ANTENNA SECTION =====

        // ANT_IFF (3-position: UPPER, NORM, LOWER)
        add3PositionSwitch(17, 16,
                          VIPER_FIELD(_msg, ant_iff_upper),
                          VIPER_FIELD(_msg, ant_iff_norm),
                          VIPER_FIELD(_msg, ant_iff_lower));

        // ANT_UHF (3-position: UPPER, NORM, LOWER)
        add3PositionSwitch(15, 7,
                          VIPER_FIELD(_msg, ant_uhf_upper),
                          VIPER_FIELD(_msg, ant_uhf_norm),
                          VIPER_FIELD(_msg, ant_uhf_lower));

        // ===== AVIONICS SECTION (2-position toggles) =====
        // Each toggle has ON and OFF positions mapped to separate joystick buttons

        // MMC (GPIO 46)
        addSwitch(46, VIPER_FIELD(_msg, mmc_on), true);   // Active LOW = ON
        addSwitch(46, VIPER_FIELD(_msg, mmc_off), false); // Active HIGH = OFF

        // ST_STA (GPIO 14)
        addSwitch(14, VIPER_FIELD(_msg, st_sta_on), true);
        addSwitch(14, VIPER_FIELD(_msg, st_sta_off), false);

        // MFD (GPIO 13)
        addSwitch(13, VIPER_FIELD(_msg, mfd_on), true);
        addSwitch(13, VIPER_FIELD(_msg, mfd_off), false);

        // UFC (GPIO 12)
        addSwitch(12, VIPER_FIELD(_msg, ufc_on), true);
        addSwitch(12, VIPER_FIELD(_msg, ufc_off), false);

        // MAP (GPIO 11)
        addSwitch(11, VIPER_FIELD(_msg, map_on), true);
        addSwitch(11, VIPER_FIELD(_msg, map_off), false);

        // DL (GPIO 10)
        addSwitch(10, VIPER_FIELD(_msg, dl_on), true);
        addSwitch(10, VIPER_FIELD(_msg, dl_off), false);

        // ===== EGI ROTARY (7-position) =====
        addSwitch(6, VIPER_FIELD(_msg, egi_off), true);
        addSwitch(5, VIPER_FIELD(_msg, egi_stor_hdg), true);
        addSwitch(4, VIPER_FIELD(_msg, egi_norm), true);
        addSwitch(48, VIPER_FIELD(_msg, egi_nav), true);
        addSwitch(47, VIPER_FIELD(_msg, egi_cal), true);
        addSwitch(21, VIPER_FIELD(_msg, egi_in_flt_align), true);
        addSwitch(45, VIPER_FIELD(_msg, egi_att), true);

        // ===== MIDS ROTARY (3-position) =====
        addSwitch(42, VIPER_FIELD(_msg, mids_zero), true);
        addSwitch(41, VIPER_FIELD(_msg, mids_off), true);
        addSwitch(40, VIPER_FIELD(_msg, mids_on), true);
    }

    int packMessage(uint8_t* buffer, size_t maxLength) override {
        if (maxLength < VIPER_CNSL_RT_ICE_AVIONICS_LENGTH) {
            return -1;
        }

        int result = viper_cnsl_rt_ice_avionics_pack(buffer, &_msg, maxLength);
        // Pack function returns length on success, negative on error
        return result;
    }
};

// ========================================
// Global Objects
// ========================================

IceAvionicsSwitchInput switches;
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
    PanelConfig::printStatus(DEVICE_NAME, "Ice & Avionics",
                             VIPER_CNSL_RT_ICE_AVIONICS_FRAME_ID, "CNSL_RT_ICE_AVIONICS",
                             VIPER_CNSL_RT_ICE_AVIONICS_LENGTH);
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
