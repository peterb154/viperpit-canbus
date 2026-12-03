/**
 * F-16 Right Console - Sensor Power & HUD Panel
 *
 * DBC-Driven Architecture:
 * - GPIO pins mapped directly to DBC struct fields via VIPER_FIELD() macro
 * - No intermediate bit position layer or separate _map.h file
 * - Full IntelliSense support for signal names
 *
 * Panel Hardware:
 * - Sensor power switches: LEFT HDPT, RIGHT HDPT, FCR (2-position toggles)
 * - RDR ALT (3-position switch)
 * - HUD controls: 8× 3-position switches
 *
 * Hardware: ESP32-S3 DevKit C-1
 */

#include <Arduino.h>
#include "PanelConfig.h"
#include "SwitchInput.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"
#include "../lib/CANMessages/viper_helpers.h"

#define DEVICE_NAME "viper-cnsl-rt-snsr-hud"

// ========================================
// DBC-Driven Switch Input Class
// ========================================

class SnsrHudSwitchInput : public SwitchInput {
private:
    viper_cnsl_rt_snsr_hud_t _msg;

public:
    SnsrHudSwitchInput()
        : SwitchInput(VIPER_CNSL_RT_SNSR_HUD_FRAME_ID, VIPER_CNSL_RT_SNSR_HUD_LENGTH) {
        viper_cnsl_rt_snsr_hud_init(&_msg);
    }

    void setupHardware() {
        // ===== SENSOR PANEL =====

        // LEFT HDPT (2-position toggle: ON/OFF)
        addSwitch(39, VIPER_FIELD(_msg, left_hdpt_on), true);
        addSwitch(39, VIPER_FIELD(_msg, left_hdpt_off), false);

        // RIGHT HDPT (2-position toggle: ON/OFF)
        addSwitch(40, VIPER_FIELD(_msg, right_hdpt_on), true);
        addSwitch(40, VIPER_FIELD(_msg, right_hdpt_off), false);

        // FCR (2-position toggle: ON/OFF)
        addSwitch(41, VIPER_FIELD(_msg, fcr_on), true);
        addSwitch(41, VIPER_FIELD(_msg, fcr_off), false);

        // RDR ALT (3-position: ON, STBY, OFF)
        add3PositionSwitch(42, 18,
                          VIPER_FIELD(_msg, rdr_alt_on),
                          VIPER_FIELD(_msg, rdr_alt_stby),
                          VIPER_FIELD(_msg, rdr_alt_off));

        // ===== HUD PANEL (8× 3-position switches) =====

        // VV/VAH, VAH, OFF
        add3PositionSwitch(36, 37,
                          VIPER_FIELD(_msg, hud_vv_vah),
                          VIPER_FIELD(_msg, hud_vah),
                          VIPER_FIELD(_msg, hud_vv_vah_off));

        // ATT/FPM, FPM, OFF
        add3PositionSwitch(17, 35,
                          VIPER_FIELD(_msg, hud_att_fpm),
                          VIPER_FIELD(_msg, hud_fpm),
                          VIPER_FIELD(_msg, hud_att_fpm_off));

        // DED DATA, PFL, OFF
        add3PositionSwitch(48, 45,
                          VIPER_FIELD(_msg, hud_ded_data),
                          VIPER_FIELD(_msg, hud_pfl),
                          VIPER_FIELD(_msg, hud_ded_pfl_off));

        // DEPR RET: STBY, PRI, OFF
        add3PositionSwitch(21, 47,
                          VIPER_FIELD(_msg, hud_depr_ret_stby),
                          VIPER_FIELD(_msg, hud_depr_ret_pri),
                          VIPER_FIELD(_msg, hud_depr_ret_off));

        // Speed: CAS, TAS, GND SPD
        add3PositionSwitch(13, 12,
                          VIPER_FIELD(_msg, hud_spd_cas),
                          VIPER_FIELD(_msg, hud_spd_tas),
                          VIPER_FIELD(_msg, hud_spd_gnd));

        // ALT: RADAR, BARO, OFF
        add3PositionSwitch(11, 10,
                          VIPER_FIELD(_msg, hud_alt_radar),
                          VIPER_FIELD(_msg, hud_alt_baro),
                          VIPER_FIELD(_msg, hud_alt_off));

        // Brightness: DAY, AUTO BRT, NIGHT
        add3PositionSwitch(9, 46,
                          VIPER_FIELD(_msg, hud_brt_day),
                          VIPER_FIELD(_msg, hud_brt_auto),
                          VIPER_FIELD(_msg, hud_brt_night));

        // Test: TEST STEP, ON, OFF
        add3PositionSwitch(8, 20,
                          VIPER_FIELD(_msg, hud_test_step),
                          VIPER_FIELD(_msg, hud_test_on),
                          VIPER_FIELD(_msg, hud_test_off));
    }

    int packMessage(uint8_t* buffer, size_t maxLength) override {
        if (maxLength < VIPER_CNSL_RT_SNSR_HUD_LENGTH) {
            return -1;
        }

        int result = viper_cnsl_rt_snsr_hud_pack(buffer, &_msg, maxLength);
        // Pack function returns length on success, negative on error
        return result;
    }
};

// ========================================
// Global Objects
// ========================================

SnsrHudSwitchInput switches;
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
    PanelConfig::printStatus(DEVICE_NAME, "Sensor Power & HUD",
                             VIPER_CNSL_RT_SNSR_HUD_FRAME_ID, "CNSL_RT_SNSR_HUD",
                             VIPER_CNSL_RT_SNSR_HUD_LENGTH);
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
