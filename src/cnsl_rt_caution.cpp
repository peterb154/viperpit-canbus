#include <Arduino.h>
#include <FastLED.h>
#include "driver/twai.h"
#include "PanelConfig.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"

// ========================================
// Hardware Configuration
// ========================================

// LED Configuration - GPIO14 caution panel (159 LED strip)
#define LED_PIN 14
#define NUM_LEDS 159

// Caution light color - amber yellow
CRGB CAUTION_COLOR = CRGB(255, 140, 0);

// Brightness constants
#define CAUTION_BRIGHTNESS_BRT 255  // Full brightness
#define CAUTION_BRIGHTNESS_DIM 64   // 25% brightness

// ========================================
// Physical Panel Layout
// ========================================
// Reference for which warning appears in which position
// 8 rows × 4 columns = 32 positions (1A-8D)

// Position bit indices
#define POS_1A  0  // FLCS FAULT
#define POS_1B  1  // ENGINE FAULT
#define POS_1C  2  // AVIONICS FAULT
#define POS_1D  3  // SEAT NOT ARMED
#define POS_2A  4  // ELEC SYS
#define POS_2B  5  // SEC
#define POS_2C  6  // EQUIP HOT
#define POS_2D  7  // NWS FAIL
#define POS_3A  8  // PROBE HEAT
#define POS_3B  9  // FUEL OIL HOT
#define POS_3C 10  // RADAR ALT
#define POS_3D 11  // ANTI SKID
#define POS_4A 12  // CADC
#define POS_4B 13  // INLET ICING
#define POS_4C 14  // IFF
#define POS_4D 15  // HOOK
#define POS_5A 16  // STORES CONFIG
#define POS_5B 17  // OVERHEAT
#define POS_5C 18  // NUCLEAR (not modeled in BMS)
#define POS_5D 19  // OXY LOW - IS modelled (LightBits2 0x800000)
#define POS_6A 20  // ATF NOT ENGAGED
#define POS_6B 21  // EEC - no BMS bit; lights only in TEST MODE
#define POS_6C 22  // [blank]
#define POS_6D 23  // CABIN PRESS
#define POS_7A 24  // FWD FUEL LOW
#define POS_7B 25  // BUC
#define POS_7C 26  // [blank]
#define POS_7D 27  // [blank]
#define POS_8A 28  // AFT FUEL LOW
#define POS_8B 29  // [blank]
#define POS_8C 30  // [blank]
#define POS_8D 31  // [blank]

CRGB leds[NUM_LEDS];

// Brightness control
uint8_t currentBrightness = CAUTION_BRIGHTNESS_BRT;  // Default to bright

// Current caution panel state (32 bits = 32 positions)
uint32_t cautionState = 0;

// Physical LED mapping structure
struct CautionLight {
  int start_led;  // Highest LED index
  int end_led;    // Lowest LED index
};

// LED grid mapping (32 positions, 0-31 corresponds to 1A-8D)
CautionLight caution_lights[32];

// Indicator receiver for automatic backlight handling
IndicatorReceiver indicators(false);  // No tasking needed

// Forward declarations
void updateLEDs();

// ========================================
// CAN Message Handlers
// ========================================

void handleCautionData(uint16_t canId, const uint8_t* data, uint8_t len) {
  // Keep bitfield approach for fast LED updates (no struct unpacking overhead)
  uint32_t newCautionState = 0;
  for (int i = 0; i < len; i++) {
    newCautionState |= ((uint32_t)data[i] << (i * 8));
  }

  // Debug: Always show received value
  PanelConfig::telnetPrintln("CAN CAUTION_PANEL data: 0x" + String(newCautionState, HEX));

  // Only update if state changed
  if (newCautionState != cautionState) {
    cautionState = newCautionState;
    PanelConfig::telnetPrintln("=== Caution State Updated ===");
    PanelConfig::telnetPrintln("Value: 0x" + String(cautionState, HEX));

    // Log which lights are on
    int activeCount = 0;
    for (int bit = 0; bit < 32; bit++) {
      if (cautionState & (1 << bit)) {
        activeCount++;
      }
    }
    PanelConfig::telnetPrintln("Active lights: " + String(activeCount));

    updateLEDs();
  }
}

void handleLightingBrightness(uint16_t canId, const uint8_t* data, uint8_t len) {
  // Use DBC-generated unpack function for MAL & IND LTS brightness control
  viper_cnsl_rt_lighting_t lightingMsg;
  viper_cnsl_rt_lighting_init(&lightingMsg);

  if (viper_cnsl_rt_lighting_unpack(&lightingMsg, data, len) == 0) {
    uint8_t newBrightness = currentBrightness;
    if (lightingMsg.mal_ind_lts_brt) {
      newBrightness = CAUTION_BRIGHTNESS_BRT;
    } else if (lightingMsg.mal_ind_lts_dim) {
      newBrightness = CAUTION_BRIGHTNESS_DIM;
    }

    if (newBrightness != currentBrightness) {
      currentBrightness = newBrightness;
      FastLED.setBrightness(currentBrightness);
      PanelConfig::telnetPrintln("Brightness: " + String(currentBrightness));
      updateLEDs();
    }
  }
}

// ========================================
// LED Grid Setup
// ========================================

void setupCautionGrid() {
  // Row 1 (positions 0-3: 1A, 1B, 1C, 1D)
  caution_lights[0] = {5, 1};      // 1A: FLCS FAULT
  caution_lights[1] = {9, 6};      // 1B: ENGINE FAULT
  caution_lights[2] = {13, 10};    // 1C: AVIONICS FAULT
  caution_lights[3] = {18, 15};    // 1D: SEAT NOT ARMED

  // Row 2 (positions 4-7: 2A, 2B, 2C, 2D)
  caution_lights[4] = {37, 33};    // 2A: ELEC SYS
  caution_lights[5] = {32, 29};    // 2B: SEC
  caution_lights[6] = {27, 24};    // 2C: EQUIP HOT
  caution_lights[7] = {23, 20};    // 2D: NWS FAIL

  // Row 3 (positions 8-11: 3A, 3B, 3C, 3D)
  caution_lights[8] = {42, 39};    // 3A: PROBE HEAT
  caution_lights[9] = {47, 44};    // 3B: FUEL OIL HOT
  caution_lights[10] = {51, 48};   // 3C: RADAR ALT
  caution_lights[11] = {56, 53};   // 3D: ANTI SKID

  // Row 4 (positions 12-15: 4A, 4B, 4C, 4D)
  caution_lights[12] = {76, 72};   // 4A: CADC
  caution_lights[13] = {71, 68};   // 4B: INLET ICING
  caution_lights[14] = {66, 63};   // 4C: IFF
  caution_lights[15] = {62, 58};   // 4D: HOOK

  // Row 5 (positions 16-19: 5A, 5B, 5C, 5D)
  caution_lights[16] = {81, 77};   // 5A: STORES CONFIG
  caution_lights[17] = {85, 82};   // 5B: OVERHEAT
  caution_lights[18] = {89, 86};   // 5C: NUCLEAR
  caution_lights[19] = {94, 91};   // 5D: OXY LOW

  // Row 6 (positions 20-23: 6A, 6B, 6C, 6D)
  caution_lights[20] = {113, 109}; // 6A: ATF NOT ENGAGED
  caution_lights[21] = {108, 105}; // 6B: EEC
  caution_lights[22] = {104, 101}; // 6C: [blank]
  caution_lights[23] = {99, 96};   // 6D: CABIN PRESS

  // Row 7 (positions 24-27: 7A, 7B, 7C, 7D)
  caution_lights[24] = {118, 115}; // 7A: FWD FUEL LOW
  caution_lights[25] = {123, 120}; // 7B: BUC
  caution_lights[26] = {127, 124}; // 7C: [blank]
  caution_lights[27] = {131, 128}; // 7D: [blank]

  // Row 8 (positions 28-31: 8A, 8B, 8C, 8D)
  caution_lights[28] = {150, 147}; // 8A: AFT FUEL LOW
  caution_lights[29] = {145, 142}; // 8B: [blank]
  caution_lights[30] = {141, 138}; // 8C: [blank]
  caution_lights[31] = {137, 134}; // 8D: [blank]
}

void updateLEDs() {
  // Clear all LEDs first - explicitly set to black
  for (int i = 0; i < NUM_LEDS; i++) {
    leds[i] = CRGB::Black;
  }

  int ledsLit = 0;

  // Check for TEST MODE (bit 31)
  if (cautionState & (1 << 31)) {
    PanelConfig::telnetPrintln("=== TEST MODE ACTIVE ===");
    PanelConfig::telnetPrintln("Lighting all 32 positions");

    // Light ALL 32 positions including blanks
    for (int pos = 0; pos < 32; pos++) {
      for (int led = caution_lights[pos].end_led; led <= caution_lights[pos].start_led; led++) {
        if (led >= 0 && led < NUM_LEDS) {
          leds[led] = CAUTION_COLOR;
          ledsLit++;
        }
      }
    }
  } else {
    // Normal operation: only light positions with bits 0-30 set
    for (int pos = 0; pos < 31; pos++) {  // Only check bits 0-30
      // Check if this bit is set in cautionState
      if (cautionState & (1 << pos)) {
        PanelConfig::telnetPrintln("Lighting position " + String(pos) +
                                " LEDs " + String(caution_lights[pos].end_led) +
                                "-" + String(caution_lights[pos].start_led));

        // Light up the LEDs for this position
        for (int led = caution_lights[pos].end_led; led <= caution_lights[pos].start_led; led++) {
          if (led >= 0 && led < NUM_LEDS) {
            leds[led] = CAUTION_COLOR;
            ledsLit++;
            PanelConfig::telnetPrintln("  LED " + String(led) + " = AMBER");
          }
        }
      }
    }
  }

  PanelConfig::telnetPrintln("Total LEDs lit: " + String(ledsLit));
  FastLED.show();
}

// ========================================
// Arduino Setup and Loop
// ========================================

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println(DEVICE_NAME " Starting...");

  // Initialize FastLED
  FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(currentBrightness);
  FastLED.clear();
  FastLED.show();

  // Setup WiFi, OTA, Telnet, CAN, and Backlight
  PanelConfig::setupWiFi(DEVICE_NAME);
  PanelConfig::setupOTA(DEVICE_NAME);
  PanelConfig::setupTelnet(23);
  PanelConfig::setupTWAI();
  PanelConfig::setupBacklight();

  // Initialize caution grid LED mapping
  setupCautionGrid();

  // Register CAN handlers (caution data + LED brightness + automatic panel backlight)
  indicators.addHandler(VIPER_CAUTION_PANEL_FRAME_ID, handleCautionData);
  indicators.addHandler(VIPER_CNSL_RT_LIGHTING_FRAME_ID, handleLightingBrightness);
  indicators.begin();

  PanelConfig::telnetPrintln("=== " DEVICE_NAME " Ready ===");
  PanelConfig::telnetPrintln("Panel: Caution Panel (32 positions)");
  PanelConfig::telnetPrintln("CAN Address: 0x" + String(VIPER_CAUTION_PANEL_FRAME_ID, HEX) + " (DBC-driven)");
  PanelConfig::telnetPrintln("LED Strip: " + String(NUM_LEDS) + " LEDs on GPIO" + String(LED_PIN));
  PanelConfig::telnetPrintln("Brightness: " + String(currentBrightness) + "/255");
  PanelConfig::telnetPrintln("Waiting for CAN data...");
}

void loop() {
  PanelConfig::handleOTA();
  PanelConfig::handleTelnet();

  // Process CAN messages (caution data + LED brightness + automatic panel backlight)
  indicators.processMessages(10);

  delay(10);
}
