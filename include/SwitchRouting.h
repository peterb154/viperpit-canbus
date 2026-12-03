// SwitchRouting.h - Master switch routing configuration
// Maps CAN addresses/bits from panels to Pico joystick buttons
#ifndef SWITCH_ROUTING_H
#define SWITCH_ROUTING_H

#include <stdint.h>
#include "../lib/CANMessages/viper.h"

// ============================================================================
// Switch Mapping Structure
// ============================================================================
// Defines how switch data flows from CAN bus to Pico buttons
// Each mapping routes a contiguous range of CAN bits to Pico buttons

struct SwitchMapping {
    uint16_t canAddr;        // CAN address (e.g., 0x010) - from DBC file
    uint8_t  startBit;       // First bit in CAN frame (0-127)
    uint8_t  bitCount;       // Number of consecutive bits to map
    uint8_t  picoNum;        // Target Pico (1-4)
    uint8_t  startButton;    // First button on target Pico (0-127)
    const char* description; // Human-readable description for debugging
};

// Master routing table - run `make validate-routing` after any changes
// Using DBC-generated frame IDs (single source of truth)
const SwitchMapping SWITCH_MAPPINGS[] = {
    {VIPER_CNSL_RT_SNSR_HUD_FRAME_ID, 0, 33, 1, 0, "cnsl_rt_snsr_hud: All switches"},
    {VIPER_CNSL_RT_LIGHTING_FRAME_ID, 0, 24, 1, 33, "cnsl_rt_light_air: All switches"},
    {VIPER_CNSL_RT_ICE_AVIONICS_FRAME_ID, 0, 31, 1, 57, "cnsl_rt_ice_avionics: All switches"},
    {VIPER_CNSL_RT_KY58_OXY_FRAME_ID, 0, 16, 1, 88, "cnsl_rt_ky58_oxy: All switches"}
};

const int NUM_SWITCH_MAPPINGS = sizeof(SWITCH_MAPPINGS) / sizeof(SWITCH_MAPPINGS[0]);

// ============================================================================
// Helper Functions
// ============================================================================

// Get Pico number from mapping (1-4)
inline uint8_t getPicoFromMapping(const SwitchMapping* mapping) {
    return mapping->picoNum;
}

// Get MUX channel (0-3) from Pico number (1-4)
inline uint8_t getMuxChannelFromPico(uint8_t picoNum) {
    return picoNum - 1;  // Pico 1 → channel 0, Pico 2 → channel 1, etc.
}

// Check if CAN address is valid for switch data
inline bool isValidSwitchAddress(uint16_t canAddr) {
    return (canAddr >= 0x001 && canAddr <= 0x0FF);
}

#endif // SWITCH_ROUTING_H
