/**
 * F-16 Fuel Totalizer
 *
 * Production firmware for F-16 fuel totalizer gauge with dual stepper needles
 * and OLED digital display.
 *
 * Hardware:
 * - ESP32-S3 DevKit C-1
 * - GPIO1-2: CAN bus (RX/TX) - PCB hardwired
 * - GPIO3: Backlight PWM (25 kHz, 8-bit, 50% brightness) - PCB hardwired
 * - GPIO4-5: I2C (SDA/SCL) for SSD1306 OLED (0.91", 128x32)
 * - GPIO35-38: Stepper 1 (forward fuel) - VID29-02 4-wire coil control
 * - GPIO39-42: Stepper 2 (aft fuel) - VID29-02 4-wire coil control
 *
 * CAN Bus Integration (DBC-driven):
 * - FUEL_QTY message (0x415): 6 bytes with fuel_fwd, fuel_aft, fuel_total signals
 * - LIGHTING message (0x700): 1 byte backlight_mode signal (0=OFF, 1=DIM, 2=BRT)
 *
 * Display Format:
 * - 5 digits with leading zeros (e.g., "05100")
 * - Rounded to nearest hundred (e.g., 5130 → 05100)
 * - FreeMonoBold 18pt TrueType font for smooth rendering
 * - Right-justified with 4px margin
 *
 * Calibration:
 * - Fuel scale: 0-4100 lbs across 269.71° rotation (708 steps)
 * - Hardware stop at position 0 (absolute reference)
 * - Zero mark at 92 steps from stop
 * - Full scale (4100 lbs) at 800 steps from stop
 *
 * Manual Control Commands (via Serial or Telnet):
 * - 'w' = FWD needle +1 step (clockwise)
 * - 's' = FWD needle -1 step (counter-clockwise)
 * - 'a' = AFT needle +1 step (clockwise)
 * - 'd' = AFT needle -1 step (counter-clockwise)
 * - 'p' = Print current positions (steps, degrees, fuel)
 * - '?' = Show help menu
 */

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Fonts/FreeMonoBold18pt7b.h>  // Smoother monospace font
#include <SwitecX25.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WiFiClient.h>
#include "PanelConfig.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"

// Telnet server on port 23
WiFiServer telnetServer(23);
WiFiClient telnetClient;

// Indicator receiver for automatic backlight handling
IndicatorReceiver indicators(false);  // No tasking needed for simple panels

// Forward declarations
int fuelToSteps(float fuel);
void updateDisplay();
extern SwitecX25 stepperFwd;
extern SwitecX25 stepperAft;
extern int fwdPos;
extern int aftPos;
extern float fuelFwd;
extern float fuelAft;
extern float fuelTotal;

// ========================================
// CAN Message Handlers
// ========================================

void handleFuelData(uint16_t canId, const uint8_t* data, uint8_t len) {
    // Use DBC-generated unpack function
    viper_fuel_qty_t fuelMsg;
    viper_fuel_qty_init(&fuelMsg);

    if (viper_fuel_qty_unpack(&fuelMsg, data, len) == 0) {
        // Type-safe field access from DBC struct
        int newFwdPos = fuelToSteps((float)fuelMsg.fuel_fwd);
        stepperFwd.setPosition(newFwdPos);
        fwdPos = newFwdPos;
        fuelFwd = (float)fuelMsg.fuel_fwd;

        int newAftPos = fuelToSteps((float)fuelMsg.fuel_aft);
        stepperAft.setPosition(newAftPos);
        aftPos = newAftPos;
        fuelAft = (float)fuelMsg.fuel_aft;

        fuelTotal = (float)fuelMsg.fuel_total;
        updateDisplay();
    } else {
        Serial.println("ERROR: Failed to unpack FUEL_QTY message");
    }
}

// ========================================
// Hardware Configuration
// ========================================

// I2C pins for OLED
#define OLED_SDA 4
#define OLED_SCL 5
#define OLED_RESET -1  // No reset pin
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32  // 0.91" display
#define OLED_ADDRESS 0x3C

// Stepper 1 (Forward Fuel) - GPIO35-38 (reversed for correct direction)
#define STEPPER1_PIN1 37
#define STEPPER1_PIN2 38
#define STEPPER1_PIN3 35
#define STEPPER1_PIN4 36

// Stepper 2 (Aft Fuel) - GPIO39-42
#define STEPPER2_PIN1 39
#define STEPPER2_PIN2 40
#define STEPPER2_PIN3 41
#define STEPPER2_PIN4 42

// Backlight brightness (PWM config defined in BMSConfig.h)
uint8_t backlightBrightness = BACKLIGHT_DEFAULT_BRIGHTNESS;

// ========================================
// Fuel Gauge Configuration
// ========================================

// VID29-02: 1/3 degree per step (datasheet). 945 steps is the motor's full
// 315-degree sweep - NOT one revolution, which would be 1080 steps. The old
// name said "per revolution" and inflated every reported angle by 360/315.
#define DEGREES_PER_STEP (1.0f / 3.0f)
#define STEPS_FULL_SWEEP 945          // 315 degrees, stop to stop

// Fuel scale: 0-4100 lbs (CALIBRATED VALUES)
#define MAX_FUEL_LBS 4100.0f

// Hardware stop calibration (MEASURED VALUES)
#define BACKSTOP_STEPS 1000          // Roll back this many steps to ensure hitting stop
#define ZERO_OFFSET_STEPS 92         // Steps from stop to zero mark (CALIBRATED)
#define FULL_SCALE_OFFSET_STEPS 800  // Steps from stop to 4100 lbs mark (CALIBRATED)

// Calculate actual full scale steps (4100 lbs - 0 lbs)
#define STEPS_FULL_SCALE (FULL_SCALE_OFFSET_STEPS - ZERO_OFFSET_STEPS)  // 708 steps

// Calculate actual rotation degrees from measured steps
#define MAX_ROTATION_DEGREES ((STEPS_FULL_SCALE * DEGREES_PER_STEP))  // 269.71°

// Extended range for manual control (allow movement beyond normal range)
#define EXTENDED_STEPS (STEPS_FULL_SCALE + BACKSTOP_STEPS)

// ========================================
// Global Objects
// ========================================

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// SwitecX25 steppers with extended range for manual control
SwitecX25 stepperFwd(EXTENDED_STEPS, STEPPER1_PIN1, STEPPER1_PIN2, STEPPER1_PIN3, STEPPER1_PIN4);
SwitecX25 stepperAft(EXTENDED_STEPS, STEPPER2_PIN1, STEPPER2_PIN2, STEPPER2_PIN3, STEPPER2_PIN4);

// Current positions (in steps from arbitrary start point)
int fwdPos = 0;
int aftPos = 0;

// Current fuel values (calculated from positions)
float fuelFwd = 0.0f;
float fuelAft = 0.0f;
float fuelTotal = 0.0f;

// ========================================
// Forward Declarations
// ========================================
void updateDisplay();
int fuelToSteps(float fuelLbs);

// ========================================
// Telnet Helper
// ========================================

void handleTelnetClient() {
    // Check for new telnet connections
    if (telnetServer.hasClient()) {
        if (!telnetClient || !telnetClient.connected()) {
            if (telnetClient) telnetClient.stop();
            telnetClient = telnetServer.available();
            Serial.println("Telnet client connected");
            telnetClient.println("=== F-16 Fuel Totalizer ===");
            telnetClient.println("w/s=FWD +/-, a/d=AFT +/-, p=print, ?=help");
            telnetClient.println("Last reset: " + String(PanelConfig::resetReasonText()));
            telnetClient.println("Uptime: " + String(millis() / 1000) + "s");
        } else {
            // Already have a client, reject new one
            telnetServer.available().stop();
        }
    }
}

// ========================================
// Helper Functions
// ========================================

/**
 * Initialize steppers by driving to hardware stop, then to zero position
 * Step 1: Roll backwards to hit hardware stop
 * Step 2: Roll forward to zero mark (0 lbs fuel)
 */
void initializeToStop() {
    Serial.println("\n=== INITIALIZING TO HARDWARE STOP ===");
    Serial.println("Step 1: Rolling backwards to hit physical stop...");

    // Create temporary steppers with extended range for initialization
    SwitecX25 initFwd(EXTENDED_STEPS, STEPPER1_PIN1, STEPPER1_PIN2, STEPPER1_PIN3, STEPPER1_PIN4);
    SwitecX25 initAft(EXTENDED_STEPS, STEPPER2_PIN1, STEPPER2_PIN2, STEPPER2_PIN3, STEPPER2_PIN4);

    // Start from middle of range (unknown actual position)
    initFwd.currentStep = BACKSTOP_STEPS;
    initFwd.targetStep = BACKSTOP_STEPS;
    initAft.currentStep = BACKSTOP_STEPS;
    initAft.targetStep = BACKSTOP_STEPS;

    // Command backwards movement to hit stop (position 0 = against stop)
    initFwd.setPosition(0);
    initAft.setPosition(0);

    // Wait for movement to complete (needles hit stop)
    unsigned long timeout = millis() + 15000;  // 15 second timeout
    while ((initFwd.currentStep != initFwd.targetStep ||
            initAft.currentStep != initAft.targetStep) &&
           millis() < timeout) {
        initFwd.update();
        initAft.update();
        delay(1);
    }

    Serial.println("Hardware stop reached!");

    // Step 2: Move to zero position (0 lbs fuel)
    Serial.println("Step 2: Rolling forward to zero mark (0 lbs)...");
    initFwd.setPosition(ZERO_OFFSET_STEPS);
    initAft.setPosition(ZERO_OFFSET_STEPS);

    timeout = millis() + 10000;  // 10 second timeout
    while ((initFwd.currentStep != initFwd.targetStep ||
            initAft.currentStep != initAft.targetStep) &&
           millis() < timeout) {
        initFwd.update();
        initAft.update();
        delay(1);
    }

    Serial.println("Zero position reached!");
    Serial.println("Both needles now at 0 lbs");
    Serial.println("Waiting for CAN fuel data from sim...");
    Serial.println("=====================================\n");

    // Transfer positions to main steppers
    // Set current position to zero offset (0 lbs fuel)
    stepperFwd.currentStep = ZERO_OFFSET_STEPS;
    stepperFwd.targetStep = ZERO_OFFSET_STEPS;
    stepperAft.currentStep = ZERO_OFFSET_STEPS;
    stepperAft.targetStep = ZERO_OFFSET_STEPS;

    // Set position counters to zero offset
    fwdPos = ZERO_OFFSET_STEPS;
    aftPos = ZERO_OFFSET_STEPS;
    fuelFwd = 0.0f;
    fuelAft = 0.0f;
    fuelTotal = 0.0f;

    // Update display to show zero
    updateDisplay();
}

/**
 * Map stepper position to fuel pounds
 * Position 0 = hardware stop
 * Position ZERO_OFFSET_STEPS (92) = 0 lbs fuel
 * Position FULL_SCALE_OFFSET_STEPS (800) = 4100 lbs fuel
 */
float stepsToFuel(int steps) {
    // Offset from hardware stop to zero mark
    int stepsFromZero = steps - ZERO_OFFSET_STEPS;

    // Linear mapping: 0 steps from zero = 0 lbs, STEPS_FULL_SCALE from zero = 4100 lbs
    return (stepsFromZero / (float)STEPS_FULL_SCALE) * MAX_FUEL_LBS;
}

/**
 * Map fuel pounds to stepper position
 * 0 lbs = ZERO_OFFSET_STEPS (92)
 * 4100 lbs = FULL_SCALE_OFFSET_STEPS (800)
 */
int fuelToSteps(float fuelLbs) {
    // Clamp fuel to valid range
    if (fuelLbs < 0.0f) fuelLbs = 0.0f;
    if (fuelLbs > MAX_FUEL_LBS) fuelLbs = MAX_FUEL_LBS;

    // Linear mapping: 0 lbs = ZERO_OFFSET_STEPS, 4100 lbs = FULL_SCALE_OFFSET_STEPS
    int stepsFromZero = (int)((fuelLbs / MAX_FUEL_LBS) * STEPS_FULL_SCALE);
    return ZERO_OFFSET_STEPS + stepsFromZero;
}

/**
 * Update OLED display with current fuel total
 * Layout for 128x32 display:
 * Right-justified TOTAL fuel as 5 digits with leading zeros (e.g., "08400")
 * Rounded to nearest hundred (e.g., 8430 → 08400, 8470 → 08500)
 */
void updateDisplay() {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    // Round fuel total to nearest hundred
    int fuel = (int)fuelTotal;
    int roundedFuel = ((fuel + 50) / 100) * 100;  // Round to nearest 100

    // Clamp to 5-digit max (99900)
    if (roundedFuel > 99900) roundedFuel = 99900;
    if (roundedFuel < 0) roundedFuel = 0;

    // Format as 5 digits with leading zeros
    char fuelStr[7];
    snprintf(fuelStr, sizeof(fuelStr), "%05d", roundedFuel);

    // Use custom TrueType font (18pt FreeMonoBold)
    display.setFont(&FreeMonoBold18pt7b);

    // Right-justify with small margin from right edge
    int16_t x1, y1;
    uint16_t w, h;
    display.getTextBounds(fuelStr, 0, 0, &x1, &y1, &w, &h);
    int16_t x = SCREEN_WIDTH - w - 4;  // 4 pixel margin from right
    int16_t y = SCREEN_HEIGHT - 4;     // Align to baseline (4px from bottom)

    display.setCursor(x, y);
    display.print(fuelStr);

    display.display();
}

// ========================================
// Manual Control Functions
// ========================================

/**
 * Print current positions to serial and telnet
 */
void printPositions() {
    float fwdDegrees = (fwdPos * DEGREES_PER_STEP);
    float aftDegrees = (aftPos * DEGREES_PER_STEP);

    String output = "\n--- Current Positions ---\n";
    output += "FWD: " + String(fwdPos) + " steps = " + String(fwdDegrees, 2) + "° = " + String((int)fuelFwd) + " lbs\n";
    output += "AFT: " + String(aftPos) + " steps = " + String(aftDegrees, 2) + "° = " + String((int)fuelAft) + " lbs\n";
    output += "TOTAL: " + String((int)fuelTotal) + " lbs\n";
    output += "------------------------\n";

    Serial.print(output);
    if (telnetClient && telnetClient.connected()) {
        telnetClient.print(output);
    }
}

/**
 * Show help menu
 */
void showHelp() {
    String help = "\n========================================\n";
    help += "F-16 FUEL TOTALIZER - MANUAL CONTROL\n";
    help += "========================================\n";
    help += "w - FWD needle +1 step (clockwise)\n";
    help += "s - FWD needle -1 step (counter-clockwise)\n";
    help += "a - AFT needle +1 step (clockwise)\n";
    help += "d - AFT needle -1 step (counter-clockwise)\n";
    help += "p - Print current positions (steps + degrees)\n";
    help += "? - Show this help\n";
    help += "========================================\n\n";

    Serial.print(help);
    if (telnetClient && telnetClient.connected()) {
        telnetClient.print(help);
    }
}

// ========================================
// Arduino Setup
// ========================================

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n========================================");
    Serial.println("F-16 Fuel Gauge - Manual Control Mode");
    Serial.println("========================================");

    // Initialize I2C with custom pins
    Wire.begin(OLED_SDA, OLED_SCL);

    // Initialize OLED
    Serial.print("Initializing OLED display... ");
    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
        Serial.println("FAILED!");
        Serial.println("Check I2C connections (GPIO4=SDA, GPIO5=SCL)");
        while (1) delay(1000);
    }

    // Flip display 180 degrees
    display.setRotation(2);

    Serial.println("OK");

    // Initialize backlight PWM (via BMSConfig shared library)
    PanelConfig::setupBacklight();

    // Show splash screen
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("Sockeye's");
    display.setTextSize(2);
    display.setCursor(0, 10);
    display.println("ViperPit");
    display.setTextSize(1);
    display.setCursor(0, 26);
    display.println("CANbus");
    display.display();
    delay(2000);

    // Initialize steppers
    Serial.println("Initializing steppers...");
    Serial.printf("  FWD stepper: GPIO%d, %d, %d, %d\n",
                  STEPPER1_PIN1, STEPPER1_PIN2, STEPPER1_PIN3, STEPPER1_PIN4);
    Serial.printf("  AFT stepper: GPIO%d, %d, %d, %d\n",
                  STEPPER2_PIN1, STEPPER2_PIN2, STEPPER2_PIN3, STEPPER2_PIN4);

    Serial.printf("\nConfiguration:\n");
    Serial.printf("  Fuel scale: 0-%d lbs\n", (int)MAX_FUEL_LBS);
    Serial.printf("  Rotation: %.2f degrees\n", MAX_ROTATION_DEGREES);
    Serial.printf("  Steps: %d (of %d per revolution)\n", (int)STEPS_FULL_SCALE, STEPS_FULL_SWEEP);
    Serial.printf("  Extended range: %d steps for manual control\n", EXTENDED_STEPS);
    Serial.println();

    // Drive needles to hardware stop (sets position 0)
    initializeToStop();

    // Initialize CAN bus (TWAI)
    Serial.println("Initializing CAN bus...");
    PanelConfig::setupTWAI();

    // Initialize indicator receiver (automatic backlight handling + fuel data)
    indicators.addHandler(VIPER_FUEL_QTY_FRAME_ID, handleFuelData);
    indicators.begin();

    // Initialize WiFi
    Serial.println("Connecting to WiFi...");
    PanelConfig::setupWiFi(DEVICE_NAME);

    // Initialize OTA
    PanelConfig::setupOTA(DEVICE_NAME);

    // Initialize Telnet
    telnetServer.begin();
    Serial.println("Telnet server started on port 23");
    Serial.printf("Connect via: telnet %s.local\n", DEVICE_NAME);

    // Initial display update
    updateDisplay();

    showHelp();
}

// ========================================
// Arduino Loop
// ========================================

void loop() {
    // Update steppers (must be called continuously)
    stepperFwd.update();
    stepperAft.update();

    // Handle OTA updates
    PanelConfig::handleOTA();

    // Handle telnet connections
    handleTelnetClient();

    // Process CAN messages (fuel data + automatic backlight handling)
    indicators.processMessages(1);

    // Check for commands from Serial OR Telnet
    char cmd = 0;
    if (Serial.available() > 0) {
        cmd = Serial.read();
    } else if (telnetClient && telnetClient.connected() && telnetClient.available() > 0) {
        cmd = telnetClient.read();
    }

    if (cmd != 0) {
        switch (cmd) {
            case 'w':
            case 'W':
                // FWD needle +1 step (clockwise)
                fwdPos++;
                stepperFwd.setPosition(fwdPos);
                fuelFwd = stepsToFuel(fwdPos);
                fuelAft = stepsToFuel(aftPos);
                fuelTotal = fuelFwd + fuelAft;
                Serial.printf("FWD: %d steps (%.2f°, %.0f lbs)\n",
                              fwdPos, (fwdPos * DEGREES_PER_STEP), fuelFwd);
                updateDisplay();
                break;

            case 's':
            case 'S':
                // FWD needle -1 step (counter-clockwise)
                fwdPos--;
                stepperFwd.setPosition(fwdPos);
                fuelFwd = stepsToFuel(fwdPos);
                fuelAft = stepsToFuel(aftPos);
                fuelTotal = fuelFwd + fuelAft;
                Serial.printf("FWD: %d steps (%.2f°, %.0f lbs)\n",
                              fwdPos, (fwdPos * DEGREES_PER_STEP), fuelFwd);
                updateDisplay();
                break;

            case 'a':
            case 'A':
                // AFT needle +1 step (clockwise)
                aftPos++;
                stepperAft.setPosition(aftPos);
                fuelFwd = stepsToFuel(fwdPos);
                fuelAft = stepsToFuel(aftPos);
                fuelTotal = fuelFwd + fuelAft;
                Serial.printf("AFT: %d steps (%.2f°, %.0f lbs)\n",
                              aftPos, (aftPos * DEGREES_PER_STEP), fuelAft);
                updateDisplay();
                break;

            case 'd':
            case 'D':
                // AFT needle -1 step (counter-clockwise)
                aftPos--;
                stepperAft.setPosition(aftPos);
                fuelFwd = stepsToFuel(fwdPos);
                fuelAft = stepsToFuel(aftPos);
                fuelTotal = fuelFwd + fuelAft;
                Serial.printf("AFT: %d steps (%.2f°, %.0f lbs)\n",
                              aftPos, (aftPos * DEGREES_PER_STEP), fuelAft);
                updateDisplay();
                break;

            case 'p':
            case 'P':
                // Print positions
                printPositions();
                break;

            case '?':
                // Show help
                showHelp();
                break;

            default:
                // Ignore other characters
                break;
        }
    }

    delay(1);
}
