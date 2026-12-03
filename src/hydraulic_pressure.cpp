/**
 * F-16 Hydraulic Pressure Gauges
 *
 * Production firmware for the dual-needle hydraulic pressure gauge.
 *
 * Hardware:
 * - ESP32-S3 DevKit C-1
 * - GPIO1-2: CAN bus (RX/TX) - PCB hardwired
 * - GPIO3: Backlight PWM (5 kHz, 8-bit) - PCB hardwired
 * - GPIO4-7:  Stepper A (system A) - VID29-05, coils (4,5) and (6,7)
 * - GPIO15-18: Stepper B (system B) - VID29-05, coils (15,16) and (17,18)
 *
 * CAN Bus Integration (DBC-driven):
 * - HYDRAULIC_PRESSURE (0x414): 4 bytes, hyd_pressure_a / hyd_pressure_b
 * - LIGHTING (0x700): 1 byte backlight_mode (0=OFF, 1=DIM, 2=BRT)
 *
 * CALIBRATION STATUS: both needles MEASURED and verified 2026-08-31.
 *   Needle A - 0 PSI at home, 4000 PSI at 901 steps.
 *   Needle B - identical, confirmed against the simulator across full range.
 * Direction verified on both: increasing steps drives up-scale, away from the
 * homed end.
 *
 * Every value here has been checked on hardware. Nothing is inferred. On the
 * EPU gauge, comments reading "CALIBRATED" and "reversed for correct
 * direction" described firmware that had never once run, and cost two days -
 * so if any of this is ever changed without re-testing, say so here.
 *
 * Manual Control (Serial or Telnet) - see showHelp():
 *   1 / 2   select needle A or B
 *   w/W/f/F  +1 / +10 / +100 / +500 steps on the selected needle
 *   s/S/b/B  -1 / -10 / -100 / -500
 *   h  home both needles      p  print positions
 *   y  speed test             ] / [  faster / slower
 *   c  resume CAN control     ?  help
 *
 * Any manual key latches manual mode so the collector's 5s SYNC cannot snap a
 * needle back mid-measurement. Press 'c' to hand control back to CAN.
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

#define DEVICE_NAME "viper-hydraulic"

WiFiServer telnetServer(23);
WiFiClient telnetClient;

IndicatorReceiver indicators(false);   // no tasking needed for simple panels

// ========================================
// Hardware Configuration
// ========================================
//
// Coils measured in adjacent pairs: A = (4,5)+(6,7), B = (15,16)+(17,18).
// SwitecX25 drives coil 1 across (p1,p2) and coil 2 across (p3,p4), so both
// of these groupings are electrically valid.
//
// DIRECTION VERIFIED on both needles 2026-08-31: increasing steps drives
// up-scale, away from the homed end, and both track the simulator across the
// full range.
//
// Swapping the last two pins of a stepper inverts its rotation. Getting that
// backwards parks the needle against an internal stop, where a stepper stalls
// silently while the step counter keeps counting - which looks exactly like
// dead hardware, and is what made the EPU gauge appear broken for two days.
#define STEPPER_A_PIN1 4
#define STEPPER_A_PIN2 5
#define STEPPER_A_PIN3 6
#define STEPPER_A_PIN4 7

#define STEPPER_B_PIN1 18
#define STEPPER_B_PIN2 17
#define STEPPER_B_PIN3 15
#define STEPPER_B_PIN4 16

// ========================================
// Gauge Configuration
// ========================================

#define DEGREES_PER_STEP  VID29_DEGREES_PER_STEP
#define STEPS_FULL_SWEEP  VID29_STEPS_FULL_SWEEP
#define HOMING_DELAY_US   VID29_HOMING_DELAY_US

#define MAX_PRESSURE_PSI 4500.0f
#define BACKSTOP_STEPS   1000    // deliberately exceeds the 945-step sweep

// Per-needle calibration. The two needles have independent mechanical stops
// and are pressed onto their shafts separately, so they do NOT necessarily
// share an offset - the previous firmware applied one pair of constants to
// both, which cannot be right unless the stops happen to align exactly.
//
// Calibration is stored as an explicit reference POINT, not as "steps to full
// scale". The gauge face does not necessarily carry a mark at
// MAX_PRESSURE_PSI - this one tops out at 4000 - and assuming it does silently
// rescales the whole gauge.
//
// zeroOffset: steps from the homed position to the 0 PSI mark
// refSteps:   steps from the homed position to the refPsi mark
// refPsi:     the pressure that refSteps actually corresponds to
struct NeedleCal {
    int   zeroOffset;
    int   refSteps;
    float refPsi;
};

// Needle A: MEASURED 2026-08-31 against the gauge face. Re-seated by hand to
// read 0 at the homed position, so zeroOffset is genuinely 0, and the 4000 PSI
// mark sits 901 steps up (300 deg).
//
// NOTE the gauge cannot display MAX_PRESSURE_PSI, and that is fine. At 901
// steps per 4000 PSI, 4500 PSI would need 1014 steps against a 945-step
// mechanical sweep, so the needle pegs around 4195 PSI.
//
// This never comes up in practice: the real F-16 hydraulic system runs ~3000
// PSI nominal (676 steps here), and the face itself only marks to 4000. The
// 4500 in MAX_PRESSURE_PSI is just the DBC signal range, not anything the
// aircraft or the gauge is expected to reach.
//
// pressureToSteps() still clamps to the sweep rather than commanding past it -
// a needle parked against a hard stop grinds, which is the most likely way the
// EPU gauge's press-fit needle worked loose.
static NeedleCal calA = { 0, 901, 4000.0f };

// Needle B: VERIFIED 2026-08-31 after fitting the replacement needle. Tracks
// the simulator across the full range and matches A exactly.
//
// The values are identical to A, but that is now a measured result rather
// than the copied placeholder it started as. Keep them as separate structs:
// the needles have independent stops and are pressed on separately, so they
// agree here by good fitting, not by construction, and a future re-seat can
// move one without the other.
static NeedleCal calB = { 0, 901, 4000.0f };

#define EXTENDED_STEPS (STEPS_FULL_SWEEP + BACKSTOP_STEPS)

// ========================================
// Global Objects
// ========================================

SwitecX25 stepperA(EXTENDED_STEPS, STEPPER_A_PIN1, STEPPER_A_PIN2, STEPPER_A_PIN3, STEPPER_A_PIN4);
SwitecX25 stepperB(EXTENDED_STEPS, STEPPER_B_PIN1, STEPPER_B_PIN2, STEPPER_B_PIN3, STEPPER_B_PIN4);

int   pressureAPos = 0, pressureBPos = 0;
float pressureA = 0.0f, pressureB = 0.0f;

bool manualMode  = false;   // set by any manual key; blocks CAN updates
char activeNeedle = 'A';    // which needle the movement keys drive

// Acceleration curve: {cumulative steps since rest, delay in microseconds}.
// Populated from topDelayUs by setTopSpeed(); see include/vid29_motor.h for
// the measured speed limit and how it was established.
static unsigned short hydAccelTable[][2] = {
    {  10, 3000},
    {  30, 2280},
    {  80, 1500},
    { 200, 1200},
};
#define HYD_ACCEL_ROWS (sizeof(hydAccelTable) / sizeof(*hydAccelTable))

static unsigned int topDelayUs = VID29_STEP_DELAY_US;

// Forward declarations
float stepsToPressure(const NeedleCal& c, int steps);
int   pressureToSteps(const NeedleCal& c, float psi);
void  initializeToStop();
void  reportSpeed();
void  printPositions();
void  showHelp();

// ========================================
// I/O helpers
// ========================================

static void out(const String& s) {
    Serial.println(s);
    if (telnetClient && telnetClient.connected()) telnetClient.println(s);
}

void setTopSpeed(unsigned int us) {
    if (us < 600)   us = 600;
    if (us > 30000) us = 30000;
    topDelayUs = us;

    // Rows are unsigned short; us*2.5 overflows above ~26200us and would make
    // the start of the ramp faster than the end.
    unsigned long r0 = (unsigned long)(us * 2.5f);
    unsigned long r1 = (unsigned long)(us * 1.9f);
    unsigned long r2 = (unsigned long)(us * 1.25f);
    if (r0 > 65535) r0 = 65535;
    if (r1 > 65535) r1 = 65535;
    if (r2 > 65535) r2 = 65535;

    hydAccelTable[0][1] = (unsigned short)r0;
    hydAccelTable[1][1] = (unsigned short)r1;
    hydAccelTable[2][1] = (unsigned short)r2;
    hydAccelTable[3][1] = (unsigned short)us;
}

void applyAccel(SwitecX25& s) {
    s.accelTable = hydAccelTable;
    s.maxVel = hydAccelTable[HYD_ACCEL_ROWS - 1][0];
}

void reportSpeed() {
    float degPerSec = (1000000.0f / topDelayUs) / 3.0f;
    out("top speed: " + String(topDelayUs) + " us/step  (~" +
        String(degPerSec, 1) + " deg/sec)   measured floor is " +
        String(VID29_MIN_STEP_DELAY_US) + " us");
}

// ========================================
// CAN Message Handler
// ========================================

void handleHydraulicData(uint16_t canId, const uint8_t* data, uint8_t len) {
    if (manualMode) return;   // calibration in progress - do not move the needles

    viper_hydraulic_pressure_t hydMsg;
    viper_hydraulic_pressure_init(&hydMsg);

    if (viper_hydraulic_pressure_unpack(&hydMsg, data, len) != 0) {
        Serial.println("ERROR: Failed to unpack HYDRAULIC_PRESSURE message");
        return;
    }

    float newA = (float)hydMsg.hyd_pressure_a;
    float newB = (float)hydMsg.hyd_pressure_b;

    // Only log on change - the collector re-broadcasts every 5s and this
    // otherwise floods the console, which is what made the master's I2C
    // retry spam unreadable.
    bool changed = ((int)newA != (int)pressureA) || ((int)newB != (int)pressureB);

    pressureAPos = pressureToSteps(calA, newA);
    stepperA.setPosition(pressureAPos);
    pressureA = newA;

    pressureBPos = pressureToSteps(calB, newB);
    stepperB.setPosition(pressureBPos);
    pressureB = newB;

    if (changed) {
        Serial.printf("HYD_A: %d PSI (steps=%d)  HYD_B: %d PSI (steps=%d)\n",
                      (int)pressureA, pressureAPos, (int)pressureB, pressureBPos);
    }
}

// ========================================
// Scale mapping
// ========================================

float stepsToPressure(const NeedleCal& c, int steps) {
    int span = c.refSteps - c.zeroOffset;
    if (span <= 0) return 0.0f;
    return ((steps - c.zeroOffset) / (float)span) * c.refPsi;
}

int pressureToSteps(const NeedleCal& c, float psi) {
    if (psi < 0.0f) psi = 0.0f;
    if (psi > MAX_PRESSURE_PSI) psi = MAX_PRESSURE_PSI;

    int span = c.refSteps - c.zeroOffset;
    int steps = c.zeroOffset + (int)((psi / c.refPsi) * span);

    // The face may not extend to MAX_PRESSURE_PSI, and the motor certainly
    // does not. Clamp to the mechanical sweep rather than commanding the
    // needle into the far stop, where it grinds while the counter counts on.
    if (steps > (int)STEPS_FULL_SWEEP) steps = STEPS_FULL_SWEEP;
    if (steps < 0) steps = 0;
    return steps;
}

// ========================================
// Homing
// ========================================

/**
 * Drive both needles into their stops and call that position 0.
 *
 * BACKSTOP_STEPS deliberately exceeds the motor's 945-step sweep so the
 * needles are driven hard against their stops and skip the remainder - that
 * overshoot is what makes the stop an absolute reference, and it works from
 * any starting position no matter how far the counters have drifted.
 *
 * Homing always runs at HOMING_DELAY_US rather than whatever speed is being
 * tested. A stall here silently yields a wrong reference that everything
 * downstream inherits.
 */
void initializeToStop() {
    out("\n=== HOMING BOTH NEEDLES ===");

    unsigned int savedTopDelay = topDelayUs;
    setTopSpeed(HOMING_DELAY_US);

    SwitecX25 initA(EXTENDED_STEPS, STEPPER_A_PIN1, STEPPER_A_PIN2, STEPPER_A_PIN3, STEPPER_A_PIN4);
    SwitecX25 initB(EXTENDED_STEPS, STEPPER_B_PIN1, STEPPER_B_PIN2, STEPPER_B_PIN3, STEPPER_B_PIN4);
    applyAccel(initA);
    applyAccel(initB);

    initA.currentStep = initA.targetStep = BACKSTOP_STEPS;
    initB.currentStep = initB.targetStep = BACKSTOP_STEPS;
    initA.setPosition(0);
    initB.setPosition(0);

    unsigned long timeout = millis() + 30000;
    while ((initA.currentStep != initA.targetStep ||
            initB.currentStep != initB.targetStep) && millis() < timeout) {
        initA.update();
        initB.update();
    }
    if (initA.currentStep != initA.targetStep || initB.currentStep != initB.targetStep) {
        out("WARNING: homing timed out before reaching the stops!");
    }

    // Startup sweep, restored now that both needles are calibrated. It runs
    // each needle to its OWN reference mark rather than a shared constant -
    // driving to an unmeasured full-scale is what previously ran them into
    // the far stop and ground against it.
    //
    // Worth keeping: it confirms on every power-up that both needles move
    // freely over the full range and return to zero. A needle that has worked
    // loose on its shaft shows up here rather than mid-flight.
    initA.setPosition(calA.refSteps);
    initB.setPosition(calB.refSteps);
    timeout = millis() + 30000;
    while ((initA.currentStep != initA.targetStep ||
            initB.currentStep != initB.targetStep) && millis() < timeout) {
        initA.update();
        initB.update();
    }

    initA.setPosition(calA.zeroOffset);
    initB.setPosition(calB.zeroOffset);
    timeout = millis() + 30000;
    while ((initA.currentStep != initA.targetStep ||
            initB.currentStep != initB.targetStep) && millis() < timeout) {
        initA.update();
        initB.update();
    }

    stepperA.currentStep = stepperA.targetStep = calA.zeroOffset;
    stepperB.currentStep = stepperB.targetStep = calB.zeroOffset;
    pressureAPos = calA.zeroOffset;
    pressureBPos = calB.zeroOffset;
    pressureA = pressureB = 0.0f;

    setTopSpeed(savedTopDelay);
    out("Homed. Both needles at position 0.");
}

// ========================================
// Manual control
// ========================================

/**
 * Move the selected needle by a signed delta, clamped to the motor's PHYSICAL
 * sweep.
 *
 * Two traps this avoids, both found on the EPU gauge:
 *  - SwitecX25::setPosition() takes an UNSIGNED int and clamps high, so a
 *    negative position converts to ~4.29 billion and slams the needle to full
 *    scale instead of refusing to move.
 *  - Clamping to EXTENDED_STEPS rather than the real sweep lets the needle be
 *    driven hundreds of steps into a hard stop, grinding a press-fit needle
 *    loose.
 */
void moveBy(int delta) {
    bool isA = (activeNeedle == 'A');
    int  pos = isA ? pressureAPos : pressureBPos;
    int  target = pos + delta;
    bool clamped = false;

    if (target < 0) { target = 0; clamped = true; }
    if (target > (int)STEPS_FULL_SWEEP) { target = STEPS_FULL_SWEEP; clamped = true; }

    if (isA) {
        pressureAPos = target;
        stepperA.setPosition((unsigned int)target);
        pressureA = stepsToPressure(calA, target);
    } else {
        pressureBPos = target;
        stepperB.setPosition((unsigned int)target);
        pressureB = stepsToPressure(calB, target);
    }

    String m = "HYD_" + String(activeNeedle) + ": " + String(target) + " steps (" +
               String(target * DEGREES_PER_STEP, 2) + " deg, " +
               String(isA ? pressureA : pressureB, 0) + " PSI)";
    if (clamped) m += "  (clamped - limit is 0.." + String(STEPS_FULL_SWEEP) + ")";
    out(m);
}

/**
 * Speed test: home at a known-good rate, then dash the selected needle to its
 * full-scale mark at the current top speed.
 *
 * There is no position feedback in this system, so the only way to detect
 * lost steps is against a physical mark - the counter reaches its target
 * whether or not the rotor followed.
 */
void speedTest() {
    out("\n=== SPEED TEST (needle " + String(activeNeedle) + ") ===");
    reportSpeed();

    initializeToStop();
    manualMode = true;

    const NeedleCal& c = (activeNeedle == 'A') ? calA : calB;
    SwitecX25& s = (activeNeedle == 'A') ? stepperA : stepperB;

    unsigned long t0 = millis();
    s.setPosition(c.refSteps);
    unsigned long deadline = millis() + 40000;
    while (s.currentStep != s.targetStep && millis() < deadline) {
        s.update();
    }
    unsigned long elapsed = millis() - t0;

    if (activeNeedle == 'A') pressureAPos = c.refSteps; else pressureBPos = c.refSteps;

    out("dashed 0 -> " + String(c.refSteps) + " steps in " + String(elapsed) + " ms");
    out("Needle exactly on the " + String(c.refPsi, 0) + " PSI mark? yes -> ] faster, short -> [");
}

void printPositions() {
    String o = "\n--- Current Positions ---\n";
    o += "HYD A: " + String(pressureAPos) + " steps  motor=" + String(stepperA.currentStep) +
         "  " + String(pressureAPos * DEGREES_PER_STEP, 1) + " deg  " +
         String(pressureA, 0) + " PSI\n";
    o += "HYD B: " + String(pressureBPos) + " steps  motor=" + String(stepperB.currentStep) +
         "  " + String(pressureBPos * DEGREES_PER_STEP, 1) + " deg  " +
         String(pressureB, 0) + " PSI\n";
    o += "cal A: zero=" + String(calA.zeroOffset) + " ref=" + String(calA.refSteps) +
         "@" + String(calA.refPsi, 0) + "psi\n";
    o += "cal B: zero=" + String(calB.zeroOffset) + " ref=" + String(calB.refSteps) +
         "@" + String(calB.refPsi, 0) + "psi\n";
    o += "selected: " + String(activeNeedle) +
         "   mode: " + String(manualMode ? "MANUAL (CAN ignored)" : "CAN") + "\n";
    // motor= is SwitecX25's own count. If it lags the commanded steps the
    // motor stalled and the commanded number is fiction.
    o += "-------------------------\n";
    Serial.print(o);
    if (telnetClient && telnetClient.connected()) telnetClient.print(o);
}

void showHelp() {
    String h = "\n========================================\n";
    h += "F-16 HYDRAULIC PRESSURE - MANUAL CONTROL\n";
    h += "========================================\n";
    h += "1 / 2 - select needle A / B\n";
    h += "w/W - +1/+10 steps    f/F - +100/+500\n";
    h += "s/S - -1/-10 steps    b/B - -100/-500\n";
    h += "h - home both needles\n";
    h += "y - SPEED TEST on the selected needle\n";
    h += "] / [ - faster / slower\n";
    h += "p - print positions and calibration\n";
    h += "c - resume CAN control (exit manual mode)\n";
    h += "? - this help\n";
    h += "\nCALIBRATION (per needle):\n";
    h += "1. h to home, then re-seat the needle to read 0\n";
    h += "2. w/W/f/F up to the 4500 PSI mark\n";
    h += "3. p, and report the step count -> refSteps/refPsi\n";
    h += "========================================\n";
    Serial.print(h);
    if (telnetClient && telnetClient.connected()) telnetClient.print(h);
}

void handleTelnetClient() {
    // Favor the newest client. Refusing it means a client that dies without a
    // clean FIN locks the console until the board is rebooted.
    if (telnetServer.hasClient()) {
        if (telnetClient) telnetClient.stop();
        telnetClient = telnetServer.available();
        Serial.println("Telnet client connected");
        out("Last reset: " + String(PanelConfig::resetReasonText()));
        out("Uptime: " + String(millis() / 1000) + "s");
        showHelp();
    }
}

// ========================================
// Setup / loop
// ========================================

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n========================================");
    Serial.println("F-16 Hydraulic Pressure Gauges");
    Serial.println("========================================");
    Serial.printf("  Stepper A: GPIO %d,%d,%d,%d\n",
                  STEPPER_A_PIN1, STEPPER_A_PIN2, STEPPER_A_PIN3, STEPPER_A_PIN4);
    Serial.printf("  Stepper B: GPIO %d,%d,%d,%d\n",
                  STEPPER_B_PIN1, STEPPER_B_PIN2, STEPPER_B_PIN3, STEPPER_B_PIN4);
    Serial.printf("  Scale: 0-%d PSI\n", (int)MAX_PRESSURE_PSI);
    Serial.printf("  Sweep limit: %d steps (%d deg)\n",
                  STEPS_FULL_SWEEP, (int)(STEPS_FULL_SWEEP * DEGREES_PER_STEP));
    Serial.println("  CALIBRATION NOT YET MEASURED - values are placeholders");

    PanelConfig::setupBacklight();

    setTopSpeed(topDelayUs);
    applyAccel(stepperA);
    applyAccel(stepperB);

    initializeToStop();

    Serial.println("Initializing CAN bus...");
    PanelConfig::setupTWAI();
    indicators.addHandler(VIPER_HYDRAULIC_PRESSURE_FRAME_ID, handleHydraulicData);
    indicators.begin();

    Serial.println("Connecting to WiFi...");
    PanelConfig::setupWiFi(DEVICE_NAME);
    PanelConfig::setupOTA(DEVICE_NAME);

    telnetServer.begin();
    Serial.printf("Telnet: telnet %s.local\n", DEVICE_NAME);

    showHelp();
}

void loop() {
    stepperA.update();
    stepperB.update();

    PanelConfig::handleOTA();
    handleTelnetClient();
    indicators.processMessages(1);

    char cmd = 0;
    if (Serial.available() > 0) cmd = Serial.read();
    else if (telnetClient && telnetClient.connected() && telnetClient.available() > 0)
        cmd = telnetClient.read();

    if (cmd != 0) {
        switch (cmd) {
            case '1': activeNeedle = 'A'; out("selected needle A"); break;
            case '2': activeNeedle = 'B'; out("selected needle B"); break;

            case 'w': manualMode = true; moveBy(1);    break;
            case 'W': manualMode = true; moveBy(10);   break;
            case 'f': manualMode = true; moveBy(100);  break;
            case 'F': manualMode = true; moveBy(500);  break;
            case 's': manualMode = true; moveBy(-1);   break;
            case 'S': manualMode = true; moveBy(-10);  break;
            case 'b': manualMode = true; moveBy(-100); break;
            case 'B': manualMode = true; moveBy(-500); break;

            case 'h': case 'H': initializeToStop(); break;
            case 'y': case 'Y': speedTest();        break;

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

            case 'c': case 'C':
                manualMode = false;
                out("CAN control resumed");
                break;

            case 'p': case 'P': printPositions(); break;
            case '?':           showHelp();       break;
            default: break;
        }
    }

    delay(1);
}
