/**
 * k
 * GPIO Discovery Mapper
 *
 * Maps physical switches to ESP32 GPIO pins by monitoring state changes.
 * All pins are pulled HIGH internally. Switches short to GND when closed.
 *
 * Pin Mapping:
 * - Monitor: 0, 4-21, 35-42, 45-48 (29 pins total)
 * - Reserved: Pin 1 (CAN-R), Pin 2 (CAN-D), Pin 3 (Backlight PWM - pulsing)
 *
 * Usage:
 * 1. Flash this sketch to ESP32
 * 2. Open serial monitor at 115200 baud
 * 3. Flip each switch and note which GPIO(s) change
 * 4. Document: "Landing Light On - GPIO32"
 * 5. GPIO3 will pulse to test backlight circuit
 */

#include <Arduino.h>
#include "PanelConfig.h"

// Backlight PWM config now centralized in BMSConfig.h

// GPIO pins to monitor (29 total)
const int GPIO_PINS[] = {
    0,                                    // GPIO 0
    4, 5, 6, 7, 8, 9, 10, 11, 12, 13,   // GPIO 4-13
    14, 15, 16, 17, 18, 19, 20, 21,     // GPIO 14-21
    35, 36, 37, 38, 39, 40, 41, 42,     // GPIO 35-42
    45, 46, 47, 48                      // GPIO 45-48
};

const int NUM_PINS = sizeof(GPIO_PINS) / sizeof(GPIO_PINS[0]);

// Track previous state of each pin
bool previousState[NUM_PINS];

void setup() {
    Serial.begin(115200);
    delay(1000);  // Give serial time to initialize

    Serial.println("\n========================================");
    Serial.println("GPIO Discovery Mapper");
    Serial.println("========================================");
    Serial.printf("Monitoring %d GPIO pins\n", NUM_PINS);
    Serial.println("Reserved: GPIO1 (CAN-R), GPIO2 (CAN-D), GPIO3 (Backlight)");
    Serial.println("HIGH = Switch Open (OFF)");
    Serial.println("LOW = Switch Closed (ON)");
    Serial.println("========================================\n");

    // Setup backlight PWM on GPIO3
    ledcSetup(BACKLIGHT_PWM_CHANNEL, BACKLIGHT_PWM_FREQ, BACKLIGHT_PWM_RESOLUTION);
    ledcAttachPin(BACKLIGHT_PIN, BACKLIGHT_PWM_CHANNEL);
    Serial.println("GPIO3 backlight test: Pulsing enabled\n");

    // Configure all pins as INPUT_PULLUP and read initial state
    for (int i = 0; i < NUM_PINS; i++) {
        pinMode(GPIO_PINS[i], INPUT_PULLUP);
        previousState[i] = digitalRead(GPIO_PINS[i]);
    }

    Serial.println("Ready for testing...\n");
}

void loop() {
    // Update backlight with breathing effect (8 second cycle)
    float breathe = (sin(millis() / 4000.0 * PI) + 1.0) / 2.0;  // 0.0 to 1.0
    int brightness = (int)(breathe * 255);
    ledcWrite(BACKLIGHT_PWM_CHANNEL, brightness);

    // Check each pin for state change
    for (int i = 0; i < NUM_PINS; i++) {
        bool currentState = digitalRead(GPIO_PINS[i]);

        // If state changed, log it
        if (currentState != previousState[i]) {
            int pin = GPIO_PINS[i];

            if (currentState == LOW) {
                Serial.printf("GPIO%d - ON - LOW\n", pin);
            } else {
                Serial.printf("GPIO%d - OFF - HIGH\n", pin);
            }

            previousState[i] = currentState;
        }
    }

    // Small delay to prevent excessive polling
    delay(10);
}
