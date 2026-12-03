/**
 * F-16 Right Console - Lighting & Air Conditioning Panel
 *
 * DBC-Driven Architecture:
 * - GPIO pins mapped directly to DBC struct fields via VIPER_FIELD() macro
 * - No intermediate bit position layer or separate _map.h file
 * - Full IntelliSense support for signal names
 *
 * Panel Hardware:
 * - 6 encoders with push buttons (lighting controls + air temp)
 * - MAL & IND LTS toggle (2-position: BRT, DIM)
 * - AIR SOURCE rotary (4-position: OFF, NORM, DUMP, RAM)
 *
 * Hardware: ESP32-S3 DevKit C-1
 */

#include <Arduino.h>
#include "PanelConfig.h"
#include "SwitchInput.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"
#include "../lib/CANMessages/viper_helpers.h"

#define DEVICE_NAME "viper-cnsl-rt-light-air"

// ========================================
// DBC-Driven Switch Input Class
// ========================================

class LightingAirSwitchInput : public SwitchInput {
private:
    viper_cnsl_rt_lighting_t _msg;

public:
    LightingAirSwitchInput()
        : SwitchInput(VIPER_CNSL_RT_LIGHTING_FRAME_ID, VIPER_CNSL_RT_LIGHTING_LENGTH) {
        viper_cnsl_rt_lighting_init(&_msg);
    }

    /**
     * Configure all hardware-to-signal mappings.
     * Called from setup() after WiFi/CAN initialization.
     */
    void setupHardware() {
        // ===== 6 Encoders (lighting controls + air temp) =====

        // Primary Consoles Lighting (GPIO 7, 16, 15)
        addEncoder(7, 16, 15,
                   VIPER_FIELD(_msg, lt_pri_consoles_cw),
                   VIPER_FIELD(_msg, lt_pri_consoles_ccw),
                   VIPER_FIELD(_msg, lt_pri_consoles_sw));

        // Primary Instrument Panel Lighting (GPIO 4, 5, 6)
        addEncoder(4, 5, 6,
                   VIPER_FIELD(_msg, lt_pri_ins_pnl_cw),
                   VIPER_FIELD(_msg, lt_pri_ins_pnl_ccw),
                   VIPER_FIELD(_msg, lt_pri_ins_pnl_sw));

        // Primary DED Lighting (GPIO 39, 40, 41) - CORRECTED from old map
        addEncoder(39, 40, 41,
                   VIPER_FIELD(_msg, lt_pri_ded_cw),
                   VIPER_FIELD(_msg, lt_pri_ded_ccw),
                   VIPER_FIELD(_msg, lt_pri_ded_sw));

        // Flood Consoles Lighting (GPIO 46, 9, 10) - CORRECTED from old map
        addEncoder(46, 9, 10,
                   VIPER_FIELD(_msg, lt_flood_consoles_cw),
                   VIPER_FIELD(_msg, lt_flood_consoles_ccw),
                   VIPER_FIELD(_msg, lt_flood_consoles_sw));

        // Flood Instrument Panel Lighting (GPIO 17, 18, 8) - CORRECTED from old map
        addEncoder(17, 18, 8,
                   VIPER_FIELD(_msg, lt_flood_inst_pnl_cw),
                   VIPER_FIELD(_msg, lt_flood_inst_pnl_ccw),
                   VIPER_FIELD(_msg, lt_flood_inst_pnl_sw));

        // Air Temperature Control (GPIO 12, 13, 11) - CORRECTED from old map
        addEncoder(12, 13, 11,
                   VIPER_FIELD(_msg, air_temp_cw),
                   VIPER_FIELD(_msg, air_temp_ccw),
                   VIPER_FIELD(_msg, air_temp_sw));

        // ===== MAL & IND LTS Toggle (2-position: BRT/DIM) =====
        // GPIO 14 - shared pin with both positions
        addSwitch(14, VIPER_FIELD(_msg, mal_ind_lts_brt), true);   // Active LOW (bit 18)
        addSwitch(14, VIPER_FIELD(_msg, mal_ind_lts_dim), false);  // Active HIGH (bit 19)

        // ===== AIR SOURCE Rotary (4-position) =====
        // CORRECTED GPIO pins from old map
        addSwitch(21, VIPER_FIELD(_msg, air_source_off), true);    // GPIO 21 - OFF
        addSwitch(47, VIPER_FIELD(_msg, air_source_norm), true);   // GPIO 47 - NORM
        addSwitch(48, VIPER_FIELD(_msg, air_source_dump), true);   // GPIO 48 - DUMP
        addSwitch(45, VIPER_FIELD(_msg, air_source_ram), true);    // GPIO 45 - RAM
    }

    /**
     * Pack DBC struct into CAN message buffer.
     * Called automatically by SwitchInput library for change detection and transmission.
     */
    int packMessage(uint8_t* buffer, size_t maxLength) override {
        if (maxLength < VIPER_CNSL_RT_LIGHTING_LENGTH) {
            return -1;  // Buffer too small
        }

        int result = viper_cnsl_rt_lighting_pack(buffer, &_msg, maxLength);
        // Pack function returns length on success (3), negative on error
        return result;
    }
};

// ========================================
// Global Objects
// ========================================

LightingAirSwitchInput switches;
IndicatorReceiver indicators(true);  // true = use Core 0 tasking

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

    // Initialize indicator receiver (backlight support, no custom handlers)
    indicators.begin();

    // Print panel status
    PanelConfig::printStatus(DEVICE_NAME, "Lighting & Air Conditioning",
                             VIPER_CNSL_RT_LIGHTING_FRAME_ID, "CNSL_RT_LIGHTING",
                             VIPER_CNSL_RT_LIGHTING_LENGTH);
}

// ========================================
// Arduino Loop (runs on Core 1)
// ========================================

void loop() {
    // Handle WiFi/OTA/Telnet (Core 1)
    PanelConfig::handleOTA();
    PanelConfig::handleTelnet();

    // Read switches and send CAN updates (Core 1)
    switches.update();

    // Note: Indicator processing happens automatically on Core 0 via FreeRTOS task

    delay(1);  // Small delay to prevent watchdog issues
}
