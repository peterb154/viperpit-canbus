/**
 * Gauge Stepper Pin Finder - DIAGNOSTIC TOOL
 *
 * Temporary firmware for discovering how a gauge's stepper motor is actually
 * wired. Analogous to esp_mapper.cpp, but for OUTPUTS (steppers) rather than
 * INPUTS (switches).
 *
 * Why this exists: src/epu_fuel.cpp declared GPIO 4/5/7/6 in its first and
 * only commit (fb7a410), and that firmware never ran on hardware until the
 * board's first flash. The pin assignment was never verified.
 *
 * Two modes:
 *   'a' - step through SwitecX25 pin ORDERINGS looking for rotation
 *   'c' - RAW COIL PROBE: drive each pair of pins directly, interactively.
 *         Use this when 'a' finds nothing - it answers the more basic
 *         question of whether any pair is a live coil at all.
 *
 * Usage:
 *   uv run pio run -e gauge-pin-finder-ota -t upload
 *   telnet viper-epu-fuel.local
 *
 * Reserved pins never driven: GPIO1 (CAN RX), GPIO2 (CAN TX), GPIO3 (backlight).
 */

#include <Arduino.h>
#include <SwitecX25.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include "PanelConfig.h"

#define TEST_RANGE 1200          // generous range so we never clamp during a sweep
#define SWEEP_STEPS 160          // ~61 degrees - unmistakable if it moves
#define SWEEP_DWELL_MS 1200

// ========================================
// Candidate pin orderings
// ========================================
struct PinSet {
    const char* label;
    uint8_t p1, p2, p3, p4;
};

// EPU motor is confirmed wired to GPIO 4,5,6,7 - lead order unknown.
// All 24 permutations. First entry is what epu_fuel.cpp ships today.
static const PinSet CANDIDATES[] = {
    { "4,5,7,6  <- epu_fuel.cpp as written", 4, 5, 7, 6 },
    { "4,5,6,7", 4, 5, 6, 7 },  { "4,6,5,7", 4, 6, 5, 7 },
    { "4,6,7,5", 4, 6, 7, 5 },  { "4,7,5,6", 4, 7, 5, 6 },
    { "4,7,6,5", 4, 7, 6, 5 },  { "5,4,6,7", 5, 4, 6, 7 },
    { "5,4,7,6", 5, 4, 7, 6 },  { "5,6,4,7", 5, 6, 4, 7 },
    { "5,6,7,4", 5, 6, 7, 4 },  { "5,7,4,6", 5, 7, 4, 6 },
    { "5,7,6,4", 5, 7, 6, 4 },  { "6,4,5,7", 6, 4, 5, 7 },
    { "6,4,7,5", 6, 4, 7, 5 },  { "6,5,4,7", 6, 5, 4, 7 },
    { "6,5,7,4", 6, 5, 7, 4 },  { "6,7,4,5", 6, 7, 4, 5 },
    { "6,7,5,4", 6, 7, 5, 4 },  { "7,4,5,6", 7, 4, 5, 6 },
    { "7,4,6,5", 7, 4, 6, 5 },  { "7,5,4,6", 7, 5, 4, 6 },
    { "7,5,6,4", 7, 5, 6, 4 },  { "7,6,4,5", 7, 6, 4, 5 },
    { "7,6,5,4", 7, 6, 5, 4 },
};
static const int NUM_CANDIDATES = sizeof(CANDIDATES) / sizeof(CANDIDATES[0]);

static SwitecX25* steppers[NUM_CANDIDATES];
static int active = 0;

static const uint8_t PROBE_PINS[4] = {4, 5, 6, 7};

WiFiServer telnetServer(23);
WiFiClient telnetClient;

// ========================================
// I/O helpers
// ========================================

// Telnet needs CRLF. A bare \n leaves the cursor in the same column and the
// output walks diagonally across the terminal.
static void out(const String& s) {
    Serial.print(s);
    if (telnetClient && telnetClient.connected()) {
        String crlf;
        crlf.reserve(s.length() + 16);
        for (unsigned int i = 0; i < s.length(); i++) {
            char ch = s[i];
            if (ch == '\n') crlf += "\r\n";
            else            crlf += ch;
        }
        telnetClient.print(crlf);
    }
}

// Block until a key arrives, keeping OTA and telnet alive.
// CR/LF ignored so stray newlines never count as an answer.
static char waitKey() {
    while (true) {
        PanelConfig::handleOTA();
        if (telnetServer.hasClient()) {
            if (telnetClient) telnetClient.stop();
            telnetClient = telnetServer.available();
        }
        char ch = 0;
        if (Serial.available() > 0) ch = Serial.read();
        else if (telnetClient && telnetClient.connected() && telnetClient.available() > 0)
            ch = telnetClient.read();
        if (ch != 0 && ch != '\r' && ch != '\n') return ch;
        delay(10);
    }
}

static void showHelp() {
    String h = "\n=== Gauge Stepper Pin Finder ===\n";
    h += "v = VELOCITY SWEEP - find the pull-in limit\n";
    h += "g = slow grind at a fixed rate    + / - = slower / faster\n";
    h += "d = GPIO drive self-test (no meter needed)\n";
    h += "c = raw coil probe (interactive)\n";
    h += "a = auto-test all 24 pin orderings\n";
    h += "n / b = next / back one set        l = list sets\n";
    h += "w / W = +10 / +100 steps           s / S = -10 / -100 steps\n";
    h += "x = sweep current set              ? = help\n";
    h += "--------------------------------\n";
    out(h);
}

static void listSets() {
    String s = "\nCandidate pin orderings:\n";
    for (int i = 0; i < NUM_CANDIDATES; i++) {
        s += (i == active) ? " >" : "  ";
        s += String(i + 1) + ") GPIO " +
             String(CANDIDATES[i].p1) + "," + String(CANDIDATES[i].p2) + "," +
             String(CANDIDATES[i].p3) + "," + String(CANDIDATES[i].p4) +
             "  - " + CANDIDATES[i].label + "\n";
    }
    out(s);
}

static void announce() {
    const PinSet& p = CANDIDATES[active];
    out("\n>>> SET " + String(active + 1) + " of " + String(NUM_CANDIDATES) +
        ": GPIO " + String(p.p1) + "," + String(p.p2) + "," +
        String(p.p3) + "," + String(p.p4) + "  (" + p.label + ")\n");
}

// ========================================
// Raw coil probe
// ========================================

static void allPinsLow() {
    for (int i = 0; i < 4; i++) {
        pinMode(PROBE_PINS[i], OUTPUT);
        digitalWrite(PROBE_PINS[i], LOW);
    }
}

static void energize(uint8_t hi, uint8_t lo) {
    allPinsLow();
    digitalWrite(hi, HIGH);
    digitalWrite(lo, LOW);
}

// A stepper only jumps when the coil state CHANGES. Holding a state longer
// does nothing after the initial snap - so drop the drive, then re-apply.
static void retrigger(uint8_t hi, uint8_t lo) {
    allPinsLow();
    delay(400);
    energize(hi, lo);
}

static void coilProbe() {
    out("\n=== RAW COIL PROBE (interactive) ===\n");
    out("m = MOVED    n = nothing    r = re-trigger    q = quit\n");
    out("One energized coil snaps the needle to a detent and holds it stiff,\n");
    out("so keep a finger on the needle. Press r to make it jump again.\n\n");

    bool moved[13];
    for (int i = 0; i < 13; i++) moved[i] = false;

    static const char* NAMES[13] = { "",
        "4-5 (4H/5L)", "4-5 (5H/4L)", "4-6 (4H/6L)", "4-6 (6H/4L)",
        "4-7 (4H/7L)", "4-7 (7H/4L)", "5-6 (5H/6L)", "5-6 (6H/5L)",
        "5-7 (5H/7L)", "5-7 (7H/5L)", "6-7 (6H/7L)", "6-7 (7H/6L)" };

    int n = 0;
    bool quit = false;
    for (int i = 0; i < 4 && !quit; i++) {
        for (int j = i + 1; j < 4 && !quit; j++) {
            uint8_t a = PROBE_PINS[i];
            uint8_t b = PROBE_PINS[j];
            for (int pol = 0; pol < 2 && !quit; pol++) {
                uint8_t hi = pol ? b : a;
                uint8_t lo = pol ? a : b;
                n++;
                energize(hi, lo);
                out("[" + String(n) + "/12] GPIO" + String(hi) + " HIGH, GPIO" +
                    String(lo) + " LOW   (pair " + String(a) + "-" + String(b) + ")  ? ");

                bool answered = false;
                while (!answered) {
                    char k = waitKey();
                    if (k == 'm' || k == 'M') {
                        moved[n] = true;
                        out("MOVED\n");
                        answered = true;
                    } else if (k == 'n' || k == 'N') {
                        out("nothing\n");
                        answered = true;
                    } else if (k == 'r' || k == 'R') {
                        out("re-trigger... ");
                        retrigger(hi, lo);
                    } else if (k == 'q' || k == 'Q') {
                        out("quit\n");
                        quit = true;
                        answered = true;
                    } else {
                        out("(m/n/r/q) ? ");
                    }
                }
            }
        }
    }
    allPinsLow();

    out("\n=== RESULTS ===\n");
    int hits = 0;
    for (int i = 1; i <= 12; i++) {
        if (moved[i]) {
            out("  MOVED: [" + String(i) + "] " + NAMES[i] + "\n");
            hits++;
        }
    }
    if (hits == 0) {
        out("  no movement recorded on any pair\n");
        out("  => motor unpowered, a lead is off, or these are not the pins\n");
    }
    out("\n");
}


// ========================================
// GPIO continuity / drive self-test
// ========================================
//
// With a 270-ohm coil bridging two GPIOs, the chip can verify its own wiring:
// drive one pin and read the other THROUGH the winding. No meter required.
//
//   b reads HIGH when a is driven HIGH  -> a is driving AND a-b are linked
//   b reads LOW  when a is driven LOW   -> confirms it is not just a stuck pull
//
// An unconnected pin floats and follows its internal pull instead, so a
// non-coil pair reports "open". If EVERY pair reports open, the GPIOs are
// not driving at all - which is a chip/config fault, not a wiring fault.
static void continuityTest() {
    out("\n=== GPIO DRIVE / CONTINUITY SELF-TEST ===\n");
    out("drive one pin, read the other through the coil\n\n");

    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            if (i == j) continue;
            uint8_t a = PROBE_PINS[i];
            uint8_t b = PROBE_PINS[j];

            pinMode(a, OUTPUT);

            pinMode(b, INPUT_PULLDOWN);
            digitalWrite(a, HIGH);
            delay(25);
            int readHigh = digitalRead(b);

            pinMode(b, INPUT_PULLUP);
            digitalWrite(a, LOW);
            delay(25);
            int readLow = digitalRead(b);

            const char* verdict;
            if (readHigh == HIGH && readLow == LOW)      verdict = "LINKED (coil)";
            else if (readHigh == HIGH && readLow == HIGH) verdict = "stuck HIGH";
            else if (readHigh == LOW  && readLow == LOW)  verdict = "stuck LOW / not driving";
            else                                          verdict = "open";

            out("GPIO" + String(a) + " -> GPIO" + String(b) +
                "   drivenHIGH:" + String(readHigh) +
                "  drivenLOW:" + String(readLow) +
                "   " + verdict + "\n");
        }
    }
    allPinsLow();
    out("\nExpect LINKED on 4<->5 and 6<->7 (both directions).\n");
    out("All open = GPIOs not driving. Mixed = wiring fault.\n\n");
}

// ========================================
// Slow grind - bypass SwitecX25 acceleration
// ========================================
//
// SwitecX25 ramps up using an acceleration table tuned for a 5V X25. Driven
// at 3.3V this motor has ~2/3 rated torque, and a stepper commanded past its
// pull-in rate stalls SILENTLY: no motion, no noise, counters still counting.
// That would defeat every pin ordering identically - which is what we saw.
//
// This writes the same 6-state sequence by hand at a fixed, slow rate with
// both coils fully driven. If the motor turns here but not under SwitecX25,
// the problem is speed, not wiring.
static const uint8_t STATE_MAP[6] = {0x9, 0x1, 0x7, 0x6, 0xE, 0x8};

static void writeState(const PinSet& p, uint8_t state) {
    uint8_t pins[4] = {p.p1, p.p2, p.p3, p.p4};
    uint8_t mask = STATE_MAP[state % 6];
    for (int i = 0; i < 4; i++) {
        pinMode(pins[i], OUTPUT);
        digitalWrite(pins[i], mask & 0x1);
        mask >>= 1;
    }
}

static unsigned int grindDelayMs = 30;   // 30ms/step = ~11 deg/sec at 1/3 deg

// Drive ONE direction only, so a needle parked against the internal stop
// cannot mask movement. Driving into the stop stalls silently and can leave
// the rotor out of sync, so a round trip is not a reliable escape - test
// each direction on its own.
static void grindDirection(bool forward, int nsteps) {
    const PinSet& p = CANDIDATES[active];
    out("\n=== GRIND " + String(forward ? "FORWARD" : "REVERSE") + " ONLY ===\n");
    out("GPIO " + String(p.p1) + "," + String(p.p2) + "," + String(p.p3) + "," +
        String(p.p4) + "   " + String(grindDelayMs) + "ms/step   " +
        String(nsteps) + " steps (~" + String(nsteps / 3) + " deg)\n");
    out("If the needle sits against the internal stop, one direction will do\n");
    out("nothing and the other will move it away.\n\n");

    static int phase = 0;
    for (int i = 0; i < nsteps; i++) {
        phase = forward ? (phase + 1) % 6 : (phase + 5) % 6;
        writeState(p, phase);
        delay(grindDelayMs);
    }
    allPinsLow();
    out("=== DONE ===\n\n");
}

static void slowGrind() {
    const PinSet& p = CANDIDATES[active];
    out("\n=== SLOW GRIND (no acceleration) ===\n");
    out("GPIO " + String(p.p1) + "," + String(p.p2) + "," +
        String(p.p3) + "," + String(p.p4) + "   " +
        String(grindDelayMs) + "ms/step\n");
    out("240 steps forward (~80 deg), pause, 240 back. Watch the needle.\n\n");

    for (int i = 0; i < 240; i++) {
        writeState(p, i % 6);
        delay(grindDelayMs);
    }
    out("forward done - pausing 2s\n");
    delay(2000);
    for (int i = 240; i > 0; i--) {
        writeState(p, i % 6);
        delay(grindDelayMs);
    }
    allPinsLow();
    out("=== GRIND COMPLETE ===\n");
    out("Movement here but none under 'a' means SwitecX25 is driving too fast.\n\n");
}

// ========================================
// Velocity threshold sweep
// ========================================
//
// Steps a fixed arc at progressively faster rates and announces each one.
// The last rate where the needle still tracks is this motor's pull-in limit
// at 3.3V; the SwitecX25 accel table must top out slower than that.
//
// For reference the library's default table bottoms out at 600us/step,
// which is ~555 deg/sec - far beyond what this motor manages at 3.3V.
static const unsigned int SPEED_LADDER_MS[] = {60, 45, 35, 25, 20, 15, 12, 10, 8, 6, 5, 4};
static const int SPEED_LADDER_N = sizeof(SPEED_LADDER_MS) / sizeof(SPEED_LADDER_MS[0]);

static void velocitySweep() {
    const PinSet& p = CANDIDATES[active];
    out("\n=== VELOCITY THRESHOLD SWEEP ===\n");
    out("GPIO " + String(p.p1) + "," + String(p.p2) + "," +
        String(p.p3) + "," + String(p.p4) + "\n");
    out("Each rate sweeps 90 steps (~30 deg) out and back.\n");
    out("NOTE THE FASTEST RATE WHERE THE NEEDLE STILL MOVES.\n\n");

    for (int s = 0; s < SPEED_LADDER_N; s++) {
        unsigned int d = SPEED_LADDER_MS[s];
        float degPerSec = (1000.0f / d) / 3.0f;
        out("[" + String(s + 1) + "/" + String(SPEED_LADDER_N) + "] " +
            String(d) + "ms/step  (~" + String(degPerSec, 1) + " deg/sec)\n");

        for (int i = 0; i < 90; i++) { writeState(p, i % 6); delay(d); }
        delay(600);
        for (int i = 90; i > 0; i--) { writeState(p, i % 6); delay(d); }
        delay(900);
    }
    allPinsLow();
    out("\n=== SWEEP COMPLETE ===\n");
    out("Report the fastest rate that still tracked.\n\n");
}

// ========================================
// SwitecX25 ordering test
// ========================================

static void driveTo(int target) {
    SwitecX25* st = steppers[active];
    st->setPosition(target);
    unsigned long deadline = millis() + 8000;
    while (st->currentStep != st->targetStep && millis() < deadline) {
        st->update();
        delay(1);
    }
}

static void sweepActive() {
    driveTo(SWEEP_STEPS);
    delay(SWEEP_DWELL_MS);
    driveTo(0);
    delay(SWEEP_DWELL_MS / 2);
}

static void autoTest() {
    out("\n=== AUTO-TEST: watch the needle ===\n");
    for (int i = 0; i < NUM_CANDIDATES; i++) {
        active = i;
        announce();
        sweepActive();
    }
    out("\n=== AUTO-TEST COMPLETE ===\n");
    out("Which SET NUMBER moved the needle?\n");
}

// ========================================
// Setup / loop
// ========================================

void setup() {
    Serial.begin(115200);
    delay(400);

    for (int i = 0; i < NUM_CANDIDATES; i++) {
        steppers[i] = new SwitecX25(TEST_RANGE,
                                    CANDIDATES[i].p1, CANDIDATES[i].p2,
                                    CANDIDATES[i].p3, CANDIDATES[i].p4);
        steppers[i]->currentStep = 0;
        steppers[i]->targetStep  = 0;
    }

    PanelConfig::setupWiFi(DEVICE_NAME);
    PanelConfig::setupOTA(DEVICE_NAME);
    PanelConfig::setupBacklight();
    telnetServer.begin();

    Serial.printf("Pin finder ready. telnet %s.local\n", DEVICE_NAME);
    showHelp();
}

void loop() {
    steppers[active]->update();
    PanelConfig::handleOTA();

    // Favor the newest telnet client - a stale half-open client must never
    // lock out the console.
    if (telnetServer.hasClient()) {
        if (telnetClient) telnetClient.stop();
        telnetClient = telnetServer.available();
        showHelp();
    }

    char cmd = 0;
    if (Serial.available() > 0) cmd = Serial.read();
    else if (telnetClient && telnetClient.connected() && telnetClient.available() > 0)
        cmd = telnetClient.read();

    switch (cmd) {
        case 'c': case 'C': coilProbe(); break;
        case 'd': case 'D': continuityTest(); break;
        case 'g': case 'G': slowGrind(); break;
        case 'f': grindDirection(true,  300); break;
        case 'r': grindDirection(false, 300); break;
        case 'v': case 'V': velocitySweep(); break;
        case '+': grindDelayMs += 10; out("\ngrind delay now " + String(grindDelayMs) + "ms/step\n"); break;
        case '-': if (grindDelayMs > 10) grindDelayMs -= 10;
                  out("\ngrind delay now " + String(grindDelayMs) + "ms/step\n"); break;
        case 'a': case 'A': autoTest(); break;
        case 'n': active = (active + 1) % NUM_CANDIDATES; announce(); break;
        case 'b': active = (active - 1 + NUM_CANDIDATES) % NUM_CANDIDATES; announce(); break;
        case 'l': case 'L': listSets(); break;
        case 'x': case 'X': sweepActive(); break;
        case 'w': driveTo(steppers[active]->currentStep + 10);  break;
        case 'W': driveTo(steppers[active]->currentStep + 100); break;
        case 's': driveTo(steppers[active]->currentStep - 10);  break;
        case 'S': driveTo(steppers[active]->currentStep - 100); break;
        case '?': showHelp(); break;
        default: break;
    }
}
