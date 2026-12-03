/**
 * F-16 EPU Fuel Gauge
 *
 * Production firmware for F-16 EPU fuel gauge with single stepper needle.
 *
 * Hardware:
 * - ESP32-S3 DevKit C-1
 * - GPIO1-2: CAN bus (RX/TX) - PCB hardwired
 * - GPIO3: Backlight PWM (5 kHz, 8-bit) - PCB hardwired
 * - GPIO4-7: Stepper motor - VID29-02 4-wire coil control
 *
 * CAN Bus Integration (DBC-driven):
 * - EPU_FUEL message (0x413): 2 bytes with epu_fuel_percent signal (0-10000 = 0-100%)
 * - LIGHTING message (0x700): 1 byte backlight_mode signal (0=OFF, 1=DIM, 2=BRT)
 *
 * Calibration (MEASURED against the gauge face 2026-08-31):
 * - EPU fuel scale: 0-100% across 776 steps = 259 deg
 * - Homes counter-clockwise to the far end, which is position 0
 * - Needle re-seated by hand to read 0 there, so ZERO_OFFSET_STEPS = 0
 * - 100% mark is 776 steps clockwise of home
 *
 * Manual Control Commands (via Serial or Telnet):
 * - 'w' = +1 step   (clockwise, up-scale, away from the homed end)
 * - 'W' = +10 steps    'f' = +100    'F' = +500
 * - 's' = -1 step   (counter-clockwise, back toward the homed end)
 * - 'S' = -10 steps    'b' = -100    'B' = -500
 * - '0' = Go to the 0% position
 * - 'h' = Home counter-clockwise to the far end (position 0)
 * - 'p' = Print position (commanded steps, actual motor steps, degrees, %)
 * - 'c' = Resume CAN control (leave manual mode)
 * - '?' = Show help menu
 *
 * Any manual key latches manual mode so the collector's 5s SYNC cannot snap
 * the needle back mid-measurement.
 */

#include <Arduino.h>
#include <SwitecX25.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WiFiClient.h>
#include "PanelConfig.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"
#include "vid29_motor.h"

#define DEVICE_NAME "viper-epu-fuel"

// Telnet server on port 23
WiFiServer telnetServer(23);
WiFiClient telnetClient;

// Indicator receiver for automatic backlight handling
IndicatorReceiver indicators(false);  // No tasking needed for simple panels

// Forward declarations
int percentToSteps(float percent);
extern SwitecX25 stepper;
extern int currentPos;
extern float epuPercent;

// ========================================
// CAN Message Handlers
// ========================================

// Set by any manual positioning key. While true, incoming CAN frames are
// ignored so a needle placed by hand stays put - the collector re-broadcasts
// every message on a 5s SYNC, which would otherwise snap it back mid-measurement.
// Press 'c' to hand control back to CAN.
bool manualMode = false;

void handleEpuData(uint16_t canId, const uint8_t* data, uint8_t len) {
    if (manualMode) return;   // calibration in progress - do not move the needle

    // Use DBC-generated unpack function
    viper_epu_fuel_t epuMsg;
    viper_epu_fuel_init(&epuMsg);

    if (viper_epu_fuel_unpack(&epuMsg, data, len) == 0) {
        // Type-safe field access from DBC struct
        // DBC scales by 0.01, so divide by 100 to get percentage
        float percent = epuMsg.epu_fuel_percent / 100.0f;

        int newPos = percentToSteps(percent);
        stepper.setPosition(newPos);
        currentPos = newPos;
        epuPercent = percent;
    } else {
        Serial.println("ERROR: Failed to unpack EPU_FUEL message");
    }
}

// ========================================
// Hardware Configuration
// ========================================

// Stepper motor - VERIFIED on hardware 2026-08-31.
// Coils measured 270 ohm at the ESP32 header: coil A = 4-5, coil B = 6-7.
// SwitecX25 drives coil A across (p1,p2) and coil B across (p3,p4).
//
// Order matters for DIRECTION, and direction matters because the motor homes
// into its own internal stop. With the old 4,5,7,6 (coil B inverted) the
// needle stalled against that stop and looked completely dead.
//
// MEASURED with 4,5,6,7 on 2026-08-31:
//   increasing steps -> counter-clockwise    'h' homed CLOCKWISE into a stop
//
// That put position 0 at the clockwise extreme, which is the wrong end for
// this gauge. Swapping coil B back to 7,6 inverts rotation so that:
//   increasing steps -> CLOCKWISE, up-scale
//   'h' homes COUNTER-CLOCKWISE to the far end, which becomes position 0
//
// The needle is then re-seated by hand to read 0 at that homed position, so
// ZERO_OFFSET_STEPS stays 0 and only the 100% end needs measuring.
#define STEPPER_PIN1 4
#define STEPPER_PIN2 5
#define STEPPER_PIN3 7
#define STEPPER_PIN4 6

// ========================================
// EPU Gauge Configuration
// ========================================

// Motor geometry and speed limits live in include/vid29_motor.h so the other
// gauges start from measured values instead of copied guesses.
#define DEGREES_PER_STEP VID29_DEGREES_PER_STEP
#define STEPS_FULL_SWEEP VID29_STEPS_FULL_SWEEP

// EPU fuel scale: 0-100% (CALIBRATION VALUES - TO BE DETERMINED)
#define MAX_EPU_PERCENT 100.0f

// CALIBRATED on hardware 2026-08-31, measured against the gauge face.
//
// The needle is re-seated by hand to read 0 at the homed (full CCW) position,
// so the zero offset is genuinely 0 rather than an unmeasured placeholder.
// 776 steps = 259 deg at 1/3 deg per step, well inside the motor's 315 deg
// sweep. The original 840 was a guess and read 91.4% at the true 100% mark.
#define HOMING_DELAY_US VID29_HOMING_DELAY_US   // extra margin; homing drives into a stop
#define BACKSTOP_STEPS 1000          // Roll back this many steps to ensure hitting stop
#define ZERO_OFFSET_STEPS 0          // Needle set by hand to 0 at the homed position
#define FULL_SCALE_OFFSET_STEPS 776  // MEASURED: steps from home to the 100% mark

// Calculate actual full scale steps (100% - 0%)
#define STEPS_FULL_SCALE (FULL_SCALE_OFFSET_STEPS - ZERO_OFFSET_STEPS)

// Calculate actual rotation degrees from measured steps
#define MAX_ROTATION_DEGREES ((STEPS_FULL_SCALE * DEGREES_PER_STEP))

// Extended range for manual control (allow movement beyond normal range)
#define EXTENDED_STEPS (STEPS_FULL_SCALE + BACKSTOP_STEPS)

// ========================================
// Global Objects
// ========================================

// SwitecX25 stepper with extended range for manual control
SwitecX25 stepper(EXTENDED_STEPS, STEPPER_PIN1, STEPPER_PIN2, STEPPER_PIN3, STEPPER_PIN4);

// Acceleration curve: {cumulative steps since rest, delay in microseconds}.
// The last row's delay sets maximum velocity.
//
// Top speed comes from VID29_STEP_DELAY_US (1200us, ~278 deg/sec), which is
// 20% under the MEASURED limit of ~1000 steps/sec - see include/vid29_motor.h.
//
// History worth keeping: this table was originally added at 8000us/step on
// the theory that the motor was stalling past its pull-in rate and that this
// was why homing never reached the stop. That theory was wrong. The real
// fault was pin order driving the needle INTO the internal stop, where a
// stepper stalls silently while the counter keeps counting.
//
// Measuring afterwards showed the motor tracks fine at 1000us/step, so the
// 8000us "fix" was about 7x more conservative than necessary and slowed the
// gauge for no reason.
//
// The lesson for the next gauge: a stall and a hard stop look identical from
// the firmware side, so always test speed by driving AWAY from the stop, and
// verify against a printed mark rather than a step counter.
static unsigned short epuAccelTable[][2] = {
    {  10, 3000},
    {  30, 2280},
    {  80, 1500},
    { 200, 1200},
};
#define EPU_ACCEL_ROWS (sizeof(epuAccelTable) / sizeof(*epuAccelTable))

// Top speed, in microseconds per step, at the end of the ramp. Adjustable at
// runtime via telnet so the real pull-in limit can be measured instead of
// guessed - see the '[' and ']' commands.
//
// Library default is 600us. Lower = faster. The whole curve is rescaled from
// this so the ramp keeps its shape and the delays stay monotonically
// decreasing, which the library's lookup requires.
static unsigned int topDelayUs = VID29_STEP_DELAY_US;

void reportSpeed();

void setTopSpeed(unsigned int us) {
    if (us < 600)   us = 600;      // library default; below VID29_MIN_STEP_DELAY_US it loses steps
    if (us > 30000) us = 30000;
    topDelayUs = us;

    // Rows are unsigned short. us*2.5 overflows 65535 above ~26200us and
    // wraps, which would make the START of the ramp faster than the end and
    // silently corrupt the curve. Clamp each row instead.
    unsigned long r0 = (unsigned long)(us * 2.5f);
    unsigned long r1 = (unsigned long)(us * 1.9f);
    unsigned long r2 = (unsigned long)(us * 1.25f);
    if (r0 > 65535) r0 = 65535;
    if (r1 > 65535) r1 = 65535;
    if (r2 > 65535) r2 = 65535;

    epuAccelTable[0][1] = (unsigned short)r0;
    epuAccelTable[1][1] = (unsigned short)r1;
    epuAccelTable[2][1] = (unsigned short)r2;
    epuAccelTable[3][1] = (unsigned short)us;
}

void reportSpeed() {
    // 1/3 deg per step, so deg/sec = (1e6 / us) / 3
    float degPerSec = (1000000.0f / topDelayUs) / 3.0f;
    float sweepSecs = (FULL_SCALE_OFFSET_STEPS * topDelayUs) / 1000000.0f;
    String m = "top speed: " + String(topDelayUs) + " us/step  (~" +
               String(degPerSec, 1) + " deg/sec, full sweep ~" +
               String(sweepSecs, 1) + "s)";
    Serial.println(m);
    if (telnetClient && telnetClient.connected()) telnetClient.println(m);
}

// Point a stepper at the slow table. Must be applied to every SwitecX25
// instance that drives this motor, including the temporary one in
// initializeToStop().
void applySlowAccel(SwitecX25& s) {
    s.accelTable = epuAccelTable;
    s.maxVel = epuAccelTable[EPU_ACCEL_ROWS - 1][0];
}

// Current position (in steps from arbitrary start point)
int currentPos = 0;

// Current EPU fuel percentage
float epuPercent = 0.0f;

// ========================================
// Forward Declarations
// ========================================
int percentToSteps(float percent);
void moveBy(int delta);
void setTopSpeed(unsigned int us);
void speedTest();
void initializeToStop();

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
            telnetClient.println("=== F-16 EPU Fuel Gauge ===");
            telnetClient.println("w/W=+1/+10  f/F=+100/+500  s/S=-1/-10  b/B=-100/-500");
            telnetClient.println("0=Go to 0%, h=Home, p=print, ?=help");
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
 * Initialize stepper by driving to hardware stop, then to zero position
 * Step 1: Roll backwards to hit hardware stop
 * Step 2: Set this as zero position (0% EPU fuel)
 */
void initializeToStop() {
    Serial.println("\n=== INITIALIZING TO HARDWARE STOP ===");
    Serial.println("Step 1: Rolling backwards to hit physical stop...");

    // Homing must never run at an unproven speed - a stall here silently
    // yields a wrong absolute reference, and everything downstream inherits
    // it. Force a known-good rate for the duration, then restore whatever
    // the user was testing with.
    unsigned int savedTopDelay = topDelayUs;
    setTopSpeed(HOMING_DELAY_US);

    // Create temporary stepper with extended range for initialization
    SwitecX25 initStepper(EXTENDED_STEPS, STEPPER_PIN1, STEPPER_PIN2, STEPPER_PIN3, STEPPER_PIN4);
    applySlowAccel(initStepper);

    // Start from middle of range (unknown actual position)
    initStepper.currentStep = BACKSTOP_STEPS;
    initStepper.targetStep = BACKSTOP_STEPS;

    // Command backwards movement to hit stop (position 0 = against stop)
    initStepper.setPosition(0);

    // Wait for movement to complete (needle hits stop).
    // BACKSTOP_STEPS deliberately overshoots the sweep so the needle is
    // driven hard against the stop and skips the remainder - that is what
    // makes the stop an absolute reference. At 8000us/step, 1000 steps takes
    // ~8s, so the timeout must comfortably exceed that or homing gets cut
    // short and reports a position the needle never reached.
    unsigned long timeout = millis() + 30000;
    while (initStepper.currentStep != initStepper.targetStep && millis() < timeout) {
        initStepper.update();
        delay(1);
    }
    if (initStepper.currentStep != initStepper.targetStep) {
        Serial.println("WARNING: homing timed out before reaching the stop!");
    }

    Serial.println("Hardware stop reached!");
    Serial.println("Step 2: Setting zero position (0% EPU fuel)...");

    // Move to zero offset if needed (currently zero offset = hardware stop)
    if (ZERO_OFFSET_STEPS > 0) {
        initStepper.setPosition(ZERO_OFFSET_STEPS);
        timeout = millis() + 10000;
        while (initStepper.currentStep != initStepper.targetStep && millis() < timeout) {
            initStepper.update();
            delay(1);
        }
    }

    Serial.println("Zero position reached!");
    Serial.println("Needle now at 0% EPU fuel");
    Serial.println("Waiting for CAN fuel data from sim...");
    Serial.println("=====================================\n");

    // Transfer positions to main stepper
    stepper.currentStep = ZERO_OFFSET_STEPS;
    stepper.targetStep = ZERO_OFFSET_STEPS;
    currentPos = ZERO_OFFSET_STEPS;
    epuPercent = 0.0f;

    setTopSpeed(savedTopDelay);   // restore the speed under test
}

/**
 * Speed test: home at a known-good rate, then dash to the 100% mark at the
 * current top speed.
 *
 * There is no position feedback anywhere in this system, so the only way to
 * detect lost steps is against a physical reference. The needle either lands
 * exactly on the 100% mark or it falls short - and falling short IS the
 * stall. Counters cannot show this: currentStep reaches the target either
 * way, which is what made the original fault so hard to see.
 */
void speedTest() {
    String msg = "\n=== SPEED TEST ===\ntop speed: " + String(topDelayUs) +
                 " us/step  (~" + String((1000000.0f / topDelayUs) / 3.0f, 1) +
                 " deg/sec)\nhoming first at " + String(HOMING_DELAY_US) + " us...";
    Serial.println(msg);
    if (telnetClient && telnetClient.connected()) telnetClient.println(msg);

    initializeToStop();

    manualMode = true;
    currentPos = FULL_SCALE_OFFSET_STEPS;

    // Time the dash. Elapsed time is objective: if it does not change when
    // the setting changes, the accel table is not taking effect and no amount
    // of squinting at the needle will tell you that.
    //
    // update() is polled, so do NOT delay(1) here - that quantises every step
    // to a 1ms boundary and caps the rate near 1000 steps/sec, flattening out
    // exactly the differences we are trying to measure at the fast end.
    unsigned long t0 = millis();
    stepper.setPosition(currentPos);
    unsigned long deadline = millis() + 40000;
    while (stepper.currentStep != stepper.targetStep && millis() < deadline) {
        stepper.update();
    }
    unsigned long elapsed = millis() - t0;

    float expected = (FULL_SCALE_OFFSET_STEPS * topDelayUs) / 1000.0f;
    String r = "dashed 0 -> " + String(FULL_SCALE_OFFSET_STEPS) + " steps in " +
               String(elapsed) + " ms  (ramp-free estimate ~" +
               String((int)expected) + " ms)\n"
               "If elapsed does not change when you press [ or ], the accel\n"
               "table is not taking effect.\n"
               "Is the needle EXACTLY on the 100% mark?\n"
               "  yes -> this speed is good, try faster with ]\n"
               "  short -> steps were lost, back off with [\n";
    Serial.print(r);
    if (telnetClient && telnetClient.connected()) telnetClient.print(r);
}

/**
 * Map stepper position to EPU fuel percentage
 * Position 0 = hardware stop
 * Position ZERO_OFFSET_STEPS = 0% EPU fuel
 * Position FULL_SCALE_OFFSET_STEPS = 100% EPU fuel
 */
float stepsToPercent(int steps) {
    // Offset from hardware stop to zero mark
    int stepsFromZero = steps - ZERO_OFFSET_STEPS;

    // Linear mapping: 0 steps from zero = 0%, STEPS_FULL_SCALE from zero = 100%
    return (stepsFromZero / (float)STEPS_FULL_SCALE) * MAX_EPU_PERCENT;
}

/**
 * Map EPU fuel percentage to stepper position
 * 0% = ZERO_OFFSET_STEPS
 * 100% = FULL_SCALE_OFFSET_STEPS
 */
int percentToSteps(float percent) {
    // Clamp percentage to valid range
    if (percent < 0.0f) percent = 0.0f;
    if (percent > MAX_EPU_PERCENT) percent = MAX_EPU_PERCENT;

    // Linear mapping: 0% = ZERO_OFFSET_STEPS, 100% = FULL_SCALE_OFFSET_STEPS
    int stepsFromZero = (int)((percent / MAX_EPU_PERCENT) * STEPS_FULL_SCALE);
    return ZERO_OFFSET_STEPS + stepsFromZero;
}

// ========================================
// Manual Control Functions
// ========================================

/**
 * Move the needle by a signed step delta, clamped to the usable range.
 *
 * SwitecX25::setPosition() takes an UNSIGNED int and clamps high. Passing it
 * a negative currentPos converted to ~4.29 billion and clamped to the TOP of
 * the range, so pressing 's' at position 0 slammed the needle to full scale
 * instead of refusing to move. Clamp before the call, not after.
 */
void moveBy(int delta) {
    int target = currentPos + delta;
    bool clamped = false;

    if (target < 0) { target = 0; clamped = true; }

    // Upper limit is the motor's PHYSICAL sweep, not EXTENDED_STEPS.
    //
    // EXTENDED_STEPS is full scale + BACKSTOP_STEPS = 1776, but that number is
    // only headroom for the homing counter - it was never a real position.
    // Using it as the manual limit let the needle be driven to step 1775
    // (591 deg on a 315 deg motor), which means hundreds of steps grinding
    // against the CW stop while the counter happily kept counting.
    if (target > (int)STEPS_FULL_SWEEP) { target = STEPS_FULL_SWEEP; clamped = true; }

    if (clamped) {
        String w = "  (clamped to " + String(target) + " - limit is 0.." +
                   String(STEPS_FULL_SWEEP) + ", the motor's 315 deg sweep)";
        Serial.println(w);
        if (telnetClient && telnetClient.connected()) telnetClient.println(w);
    }

    currentPos = target;
    stepper.setPosition((unsigned int)currentPos);
    epuPercent = stepsToPercent(currentPos);

    String msg = "Position: " + String(currentPos) + " steps (" +
                 String(currentPos * DEGREES_PER_STEP, 2) + " deg, " +
                 String(epuPercent, 1) + "%)";
    Serial.println(msg);
    if (telnetClient && telnetClient.connected()) telnetClient.println(msg);
}

/**
 * Print current position to serial and telnet
 */
void printPosition() {
    float degrees = (currentPos * DEGREES_PER_STEP);
    float percent = stepsToPercent(currentPos);

    String output = "\n--- Current Position ---\n";
    output += "Steps: " + String(currentPos) + "\n";
    // Actual library position. If this lags 'Steps' the motor stalled and the
    // commanded count is a lie - which is exactly what hid the direction bug.
    output += "Motor: " + String(stepper.currentStep) + "\n";
    output += "Degrees: " + String(degrees, 2) + " deg\n";
    output += "EPU Fuel: " + String(percent, 1) + "%\n";
    output += "Mode: " + String(manualMode ? "MANUAL (CAN ignored)" : "CAN") + "\n";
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
    help += "F-16 EPU FUEL GAUGE - MANUAL CONTROL\n";
    help += "========================================\n";
    help += "w - Needle +1 step (clockwise)\n";
    help += "W - Needle +10 steps (fast clockwise)\n";
    help += "s - Needle -1 step (counter-clockwise)\n";
    help += "S - Needle -10 steps (fast counter-clockwise)\n";
    help += "0 - Go to 0% position\n";
    help += "h - Home to hardware stop (re-initialize)\n";
    help += "p - Print current position (steps + degrees + %)\n";
    help += "f - Needle +100 steps    F - +500 steps\n";
    help += "b - Needle -100 steps    B - -500 steps\n";
    help += "y - SPEED TEST: home, then dash to the 100% mark\n";
    help += "] - faster (-500us/step)   [ - slower (+500us/step)\n";
    help += "c - Resume CAN control (exit manual mode)\n";
    help += "? - Show this help\n";
    help += "\nAny manual key latches MANUAL mode, so the collector cannot\n";
    help += "snap the needle back mid-measurement. Press c to hand control\n";
    help += "back to CAN when calibration is done.\n";
    help += "\nCALIBRATION PROCEDURE:\n";
    help += "1. Firmware auto-homes to 0% at startup\n";
    help += "2. Use 'w' or 'W' to step to 100% mark\n";
    help += "3. Note step count with 'p' command\n";
    help += "4. Update FULL_SCALE_OFFSET_STEPS in firmware\n";
    help += "5. Reflash and test with live BMS data\n";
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
    Serial.println("F-16 EPU Fuel Gauge - Manual Control Mode");
    Serial.println("========================================");

    Serial.println("Initializing stepper motor...");
    Serial.printf("  GPIO pins: %d, %d, %d, %d\n",
                  STEPPER_PIN1, STEPPER_PIN2, STEPPER_PIN3, STEPPER_PIN4);

    Serial.printf("\nConfiguration:\n");
    Serial.printf("  EPU fuel scale: 0-%.0f%%\n", MAX_EPU_PERCENT);
    Serial.printf("  Rotation: %.2f degrees\n", MAX_ROTATION_DEGREES);
    Serial.printf("  Steps: %d (of %d per revolution)\n", STEPS_FULL_SCALE, STEPS_FULL_SWEEP);
    Serial.printf("  Extended range: %d steps for manual control\n", EXTENDED_STEPS);
    Serial.printf("  ⚠️  CALIBRATION REQUIRED - FULL_SCALE_OFFSET_STEPS is placeholder!\n");
    Serial.println();

    // Drive needle to hardware stop (sets position 0)
    setTopSpeed(topDelayUs);   // populate the table from topDelayUs
    applySlowAccel(stepper);   // must match initializeToStop()
    initializeToStop();

    // Initialize backlight PWM (via PanelConfig shared library)
    PanelConfig::setupBacklight();

    // Initialize CAN bus (TWAI)
    Serial.println("Initializing CAN bus...");
    PanelConfig::setupTWAI();

    // Initialize indicator receiver (automatic backlight handling + EPU data)
    indicators.addHandler(VIPER_EPU_FUEL_FRAME_ID, handleEpuData);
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

    showHelp();
}

// ========================================
// Arduino Loop
// ========================================

void loop() {
    // Update stepper (must be called continuously)
    stepper.update();

    // Handle OTA updates
    PanelConfig::handleOTA();

    // Handle telnet connections
    handleTelnetClient();

    // Process CAN messages (EPU data + automatic backlight handling)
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
            // With pins 4,5,7,6: increasing steps drives the needle
            // CLOCKWISE and up-scale; decreasing drives counter-clockwise
            // back toward the homed (0) end.
            case 'w': manualMode = true; moveBy(1);    break;
            case 'W': manualMode = true; moveBy(10);   break;
            case 's': manualMode = true; moveBy(-1);   break;
            case 'S': manualMode = true; moveBy(-10);  break;

            // Coarse jumps - 840 steps is nominal full scale, so stepping
            // there 10 at a time is ~84 keypresses. Get close with f/F, then
            // fine-tune with w/s.
            case 'f': manualMode = true; moveBy(100);  break;
            case 'F': manualMode = true; moveBy(500);  break;
            case 'b': manualMode = true; moveBy(-100); break;
            case 'B': manualMode = true; moveBy(-500); break;

            case '0':
                manualMode = true;
                // Go to 0% position
                currentPos = ZERO_OFFSET_STEPS;
                stepper.setPosition(currentPos);
                epuPercent = 0.0f;
                Serial.println("Moving to 0% position...");
                break;

            case 'h':
            case 'H':
                // Home to hardware stop (re-initialize)
                Serial.println("Re-homing to hardware stop...");
                initializeToStop();
                Serial.println("Homing complete!");
                break;

            case 'c':
            case 'C':
                // hand the needle back to CAN after calibration
                manualMode = false;
                Serial.println("CAN control resumed");
                if (telnetClient && telnetClient.connected())
                    telnetClient.println("CAN control resumed");
                break;

            // Step size adapts: coarse while far out, 50us once inside 2000us
            // where the pull-in limit lives. Measured 2026-08-31: 1100us
            // tracks, 600us loses steps.
            case ']': {
                unsigned int st = (topDelayUs <= 2000) ? 50 : 500;
                setTopSpeed(topDelayUs > (600 + st) ? topDelayUs - st : 600);
                reportSpeed();
                break;
            }

            case '[': {
                unsigned int st = (topDelayUs < 2000) ? 50 : 500;
                setTopSpeed(topDelayUs + st);
                reportSpeed();
                break;
            }

            case 'y':
            case 'Y':
                speedTest();
                break;

            case 'p':
            case 'P':
                // Print position
                printPosition();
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
