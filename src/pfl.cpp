/**
 * F-16 PFL (Pilot Fault List) Display
 *
 * Production firmware for F-16 PFL display panel using 3.12" 8-bit parallel OLED.
 * Displays BMS fault messages and system status in standard F-16 format.
 *
 * Hardware:
 * - ESP32-S3 DevKit C-1 (COM28)
 * - GPIO1-2: CAN bus (RX/TX) - PCB hardwired
 * - GPIO3: Backlight PWM (unused for OLED, PCB hardwired)
 * - GPIO4-7,15-18: 8-bit parallel data bus (D0-D7)
 * - GPIO8: WR (Write strobe)
 * - GPIO9: DC (Data/Command)
 * - GPIO10: RESET
 * - GPIO11: CS (Chip Select)
 * - 3.12" OLED display (256×64 grayscale, 8080 parallel interface)
 *
 * CAN Bus Integration:
 * - DBC-driven message reception (see viper-pit-canbus.dbc for message definitions)
 *
 * Display Format:
 * - 5 lines × 24 characters (BMS PFL format)
 * - Monospace font for proper alignment
 * - Character inversion (highlight) support
 * - High contrast white-on-black text
 *
 * Network:
 * - Hostname: viper-pfl.local
 * - OTA updates supported
 * - Telnet debug console on port 23
 */

#include <Arduino.h>
#include <U8g2lib.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WiFiClient.h>
#include "PanelConfig.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"

// ========================================
// Panel Configuration
// ========================================

#define PANEL_NAME "PFL Display"
#define DEVICE_NAME "viper-pfl"

// 8080 Parallel Display Configuration (SSD1322 OLED 256x64)
// PIN 1 - GND - Connected
// PIN 2 - 3.3V - Connected
// PIN 3 - No connect
#define PFL_D0_PIN      4   // WHITE - Data bit 0 - PIN 4
#define PFL_D1_PIN      5   // BLACK - Data bit 1 - PIN 5
#define PFL_D2_PIN      6   // BROWN - Data bit 2 - PIN 6
#define PFL_D3_PIN      7   // RED - Data bit 3 - PIN 7
#define PFL_D4_PIN      15  // ORANGE - Data bit 4 - PIN 8
#define PFL_D5_PIN      16  // YELLOW - Data bit 5 - PIN 9
#define PFL_D6_PIN      17  // GREEN - Data bit 6 - PIN 10
#define PFL_D7_PIN      18  // BLUE - Data bit 7 - PIN 11
// PIN 12 - RD (Read Enable) - YELLOW to 3.3V (write-only mode)
#define PFL_WR_PIN      8   // PURPLE - Write strobe - PIN 13
#define PFL_DC_PIN      9  // GREY - Data/Command - PIN 14 (moved from GPIO46 - strapping pin issue)
#define PFL_RESET_PIN   10   // WHITE - Reset - PIN 15
#define PFL_CS_PIN      11  // BLACK - Chip Select - PIN 16

// Display specifications
#define PFL_WIDTH       256
#define PFL_HEIGHT      64
#define PFL_LINES       5
#define PFL_CHARS_PER_LINE  24

// Text buffer for complete display (5 lines × 24 chars + null terminators)
struct PFLDisplayData {
    char lines[PFL_LINES][PFL_CHARS_PER_LINE + 1];  // +1 for null terminator
    bool invert[PFL_LINES][PFL_CHARS_PER_LINE];     // Character inversion flags
    bool updated[PFL_LINES];                         // Per-line update flags
};

// Telnet server on port 23
WiFiServer telnetServer(23);
WiFiClient telnetClient;

// ========================================
// Hardware Configuration
// ========================================

// Using 8-bit parallel 8080 interface
// Constructor: (rotation, d0, d1, d2, d3, d4, d5, d6, d7, enable/wr, cs, dc, reset)
// Note: For ESP32, WR is the enable pin (active low write strobe)
U8G2_SSD1322_NHD_256X64_F_8080 display(
    U8G2_R0,
    PFL_D0_PIN, PFL_D1_PIN, PFL_D2_PIN, PFL_D3_PIN,
    PFL_D4_PIN, PFL_D5_PIN, PFL_D6_PIN, PFL_D7_PIN,
    /*enable=wr=*/ PFL_WR_PIN,
    /*cs=*/ PFL_CS_PIN,
    /*dc=*/ PFL_DC_PIN,
    /*reset=*/ PFL_RESET_PIN
);

// ========================================
// PFL Data Storage
// ========================================

PFLDisplayData pflData;
unsigned long lastUpdateTime = 0;  // Timestamp of last CAN message
const unsigned long UPDATE_DELAY_MS = 150;  // Wait 150ms after last message before updating display
bool firstMessageReceived = false;  // Track if we've received any CAN messages yet

// ========================================
// Display Functions
// ========================================

void initDisplay() {
    Serial.println("Initializing SSD1322 OLED display (8-bit parallel 8080 mode)...");

    // Initialize U8g2 for 8080 parallel interface
    display.begin();
    display.setFont(u8g2_font_9x15_m_symbols);  // 9x15 monospace font (same as DED)
    display.setFontMode(1);  // Transparent font mode
    display.setDrawColor(1);  // White text
    display.setContrast(255);  // Max contrast for OLED

    // Initialize data buffer with spaces FIRST
    // This ensures clean state before any display operations
    for (int line = 0; line < PFL_LINES; line++) {
        memset(pflData.lines[line], ' ', PFL_CHARS_PER_LINE);
        pflData.lines[line][PFL_CHARS_PER_LINE] = '\0';
        memset(pflData.invert[line], false, PFL_CHARS_PER_LINE);
        pflData.updated[line] = false;
    }

    // Draw splash screen
    // Row heights: 12, 24, 36, 48, 60 (matching DED project)
    display.clearBuffer();
    display.drawStr(0, 12, "Sockeye's Viper Pit");
    display.drawStr(0, 24, "  CAN Bus System");
    display.drawStr(0, 36, "");
    display.drawStr(0, 48, " PFL Display Ready");
    display.drawStr(0, 60, "viper-pfl.local");
    display.sendBuffer();

    delay(2000);

    Serial.println("Display initialized (256x64 SSD1322 OLED)");
}

void displayTestPattern() {
    // Reinitialize display to recover from any power/interference issues
    display.begin();
    display.setFont(u8g2_font_9x15_m_symbols);
    display.setFontMode(1);
    display.setDrawColor(1);
    display.setContrast(255);

    display.clearBuffer();

    // Display test text - Sockeye's branding
    const char* testLines[] = {
        "Sockeye's Viper Pit",
        "  CAN Bus System",
        "",
        " PFL Display Ready",
        "viper-pfl.local"
    };

    int lineHeight = 12;  // Spacing between lines (matching DED project)
    int startY = 12;      // First row baseline at Y=12 (matching DED project)

    for (int i = 0; i < PFL_LINES; i++) {
        display.drawStr(0, startY + (i * lineHeight), testLines[i]);
        // Note: Don't copy to pflData.lines[] - test pattern is display-only
        // Buffer already contains spaces from initDisplay()
    }

    display.sendBuffer();
    Serial.println("Test pattern displayed");
}

void updateDisplay() {
    // Check if any line needs updating
    bool needsUpdate = false;
    for (int i = 0; i < PFL_LINES; i++) {
        if (pflData.updated[i]) {
            needsUpdate = true;
            break;
        }
    }

    if (!needsUpdate) return;

    // On first message, update immediately to clear test pattern
    // Otherwise, debounce to allow all message parts to arrive
    bool isFirstMessage = !firstMessageReceived;
    if (!isFirstMessage && (millis() - lastUpdateTime < UPDATE_DELAY_MS)) {
        return;  // Too soon - wait for more messages
    }

    // Redraw entire display (U8g2 uses buffer mode)
    display.clearBuffer();
    display.setFont(u8g2_font_9x15_m_symbols);  // 9x15 monospace font (matching DED)
    display.setDrawColor(1);

    int lineHeight = 12;  // Spacing between lines (matching DED project)
    int startY = 12;      // First row baseline at Y=12 (rows at 12,24,36,48,60)

    for (int line = 0; line < PFL_LINES; line++) {
        display.drawStr(0, startY + (line * lineHeight), pflData.lines[line]);
        pflData.updated[line] = false;
    }

    display.sendBuffer();

    // Mark that we've received and displayed at least one message
    firstMessageReceived = true;
}

// ========================================
// CAN Message Handlers
// ========================================

void handlePFLMessage(uint16_t canId, const uint8_t* data, uint8_t len) {
    // Determine which line and message part this is (DBC-driven address calculation)
    // Frame IDs: LINE1_TEXT1-TEXT4 (0x620-0x623), LINE2_TEXT1-TEXT4 (0x624-0x627), etc.
    int lineNum = (canId - VIPER_PFL_LINE1_TEXT1_FRAME_ID) / 4;
    int messagePart = (canId - VIPER_PFL_LINE1_TEXT1_FRAME_ID) % 4;

    if (lineNum < 0 || lineNum >= PFL_LINES) return;

    // Keep memcpy approach (text data is already correct format, no struct unpacking needed)
    switch (messagePart) {
        case 0:  // Chars 0-7
            memcpy(&pflData.lines[lineNum][0], data, (len < 8) ? len : 8);
            break;
        case 1:  // Chars 8-15
            memcpy(&pflData.lines[lineNum][8], data, (len < 8) ? len : 8);
            break;
        case 2:  // Chars 16-23
            memcpy(&pflData.lines[lineNum][16], data, (len < 8) ? len : 8);
            break;
        case 3:  // Chars 24-25 + invert flags (future use)
            if (len >= 2) {
                // Note: PFL only uses 24 chars, so bytes 0-1 would be chars 24-25
                // but we're only using 24 chars so this is reserved/unused
            }
            break;
    }

    // Mark line as updated after receiving ANY message part
    // This allows progressive display updates as messages arrive
    pflData.updated[lineNum] = true;

    // Update timestamp - display will refresh after UPDATE_DELAY_MS
    lastUpdateTime = millis();
}

// ========================================
// Setup and Main Loop
// ========================================

IndicatorReceiver indicators(false);  // No tasking needed for display-only panel

void setup() {
    Serial.begin(115200);
    delay(100);

    Serial.println("\n===========================================");
    Serial.println("F-16 PFL Display Panel");
    Serial.println("===========================================");
    Serial.println("Hardware: ESP32-S3 + SSD1322 OLED (256x64)");
    Serial.println("CAN Bus: 0x620-0x633 (PFL Lines 1-5)");
    Serial.println("===========================================\n");

    // Initialize display first
    initDisplay();
    // initDisplay() shows splash screen and initializes buffer to spaces
    // Buffer is ready for CAN messages - first SYNC will populate all lines

    // Initialize backlight PWM
    PanelConfig::setupBacklight();

    // Initialize CAN bus
    Serial.println("Initializing CAN bus...");
    PanelConfig::setupTWAI();

    // Initialize WiFi
    Serial.println("Connecting to WiFi...");
    PanelConfig::setupWiFi(DEVICE_NAME);

    // Initialize OTA
    PanelConfig::setupOTA(DEVICE_NAME);

    // Register CAN handlers for all 5 PFL lines (4 messages each = 20 handlers)
    // All messages use the same handler - it calculates line number from CAN ID
    // Using DBC-generated frame IDs (single source of truth)
    for (int line = 0; line < PFL_LINES; line++) {
        uint32_t baseAddr = VIPER_PFL_LINE1_TEXT1_FRAME_ID + (line * 4);
        for (int msg = 0; msg < 4; msg++) {
            indicators.addHandler(baseAddr + msg, handlePFLMessage);
        }
    }

    // Start indicator receiver
    indicators.begin();

    // Start telnet server
    telnetServer.begin();
    Serial.printf("Telnet server started on port 23\n");
    Serial.printf("Connect: telnet %s.local\n\n", DEVICE_NAME);

    Serial.println("PFL Display ready - showing test pattern");
    Serial.println("Waiting for CAN messages...\n");
}

void loop() {
    // Handle OTA updates
    PanelConfig::handleOTA();

    // Handle telnet connections
    if (telnetServer.hasClient()) {
        if (!telnetClient || !telnetClient.connected()) {
            if (telnetClient) telnetClient.stop();
            telnetClient = telnetServer.available();
            telnetClient.println("\n=== F-16 PFL Display ===");
            telnetClient.println("Commands: 't' = test pattern, 's' = status\n");
            telnetClient.println("Last reset: " + String(PanelConfig::resetReasonText()));
            telnetClient.println("Uptime: " + String(millis() / 1000) + "s");
        } else {
            WiFiClient newClient = telnetServer.available();
            newClient.stop();
        }
    }

    // Handle telnet input
    if (telnetClient && telnetClient.connected() && telnetClient.available()) {
        char cmd = telnetClient.read();
        switch (cmd) {
            case 't':
            case 'T':
                displayTestPattern();
                telnetClient.println("Test pattern displayed");
                break;
            case 's':
            case 'S':
                telnetClient.println("\n=== PFL Status ===");
                for (int i = 0; i < PFL_LINES; i++) {
                    telnetClient.printf("Line %d: [%s]\n", i+1, pflData.lines[i]);
                }
                telnetClient.println();
                break;
        }
    }

    // Process incoming CAN messages (tasking is disabled, so we must poll manually)
    indicators.processMessages(1);  // 1ms timeout

    // Update display if data changed
    updateDisplay();

    // Small delay to prevent watchdog issues
    delay(10);
}
