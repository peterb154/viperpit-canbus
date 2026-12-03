/**
 * Master Caution Panel LED Mapper
 *
 * Maps LED strip indices to physical caution lights.
 *
 * Controls:
 *   H - Next LED (Higher)
 *   L - Previous LED (Lower)
 *
 * Hardware:
 *   - LED Data Pin: GPIO10
 *   - LED Type: WS2812B/NeoPixel
 */

#include <Arduino.h>
#include <Adafruit_NeoPixel.h>

// LED Configuration
#define LED_PIN 10
#define NUM_LEDS 250  // Adjust based on your strip length (200+ LEDs)
#define BRIGHTNESS 50  // 0-255

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

int currentLED = 0;
bool needsUpdate = true;

// Forward declaration
void updateLED();

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n\n=== Master Caution Panel LED Mapper ===");
    Serial.println("LED Data Pin: GPIO10");
    Serial.printf("Total LEDs: %d\n", NUM_LEDS);
    Serial.println("\nControls:");
    Serial.println("  H - Next LED (Higher)");
    Serial.println("  L - Previous LED (Lower)");
    Serial.println("\nStarting at LED 0...\n");

    // Initialize LED strip
    strip.begin();
    strip.setBrightness(BRIGHTNESS);
    strip.clear();
    strip.show();

    // Show first LED
    updateLED();
}

void updateLED() {
    // Clear all LEDs
    strip.clear();

    // Light up current LED (bright white)
    strip.setPixelColor(currentLED, strip.Color(255, 255, 255));

    // Show changes
    strip.show();

    // Print current LED number
    Serial.printf(">>> LED %d <<<\n", currentLED);

    needsUpdate = false;
}

void loop() {
    // Check for serial input
    if (Serial.available() > 0) {
        char cmd = Serial.read();
        cmd = toupper(cmd);  // Convert to uppercase

        if (cmd == 'H') {
            // Next LED
            currentLED++;
            if (currentLED >= NUM_LEDS) {
                currentLED = NUM_LEDS - 1;
                Serial.println("(Already at last LED)");
            } else {
                needsUpdate = true;
            }
        }
        else if (cmd == 'L') {
            // Previous LED
            currentLED--;
            if (currentLED < 0) {
                currentLED = 0;
                Serial.println("(Already at first LED)");
            } else {
                needsUpdate = true;
            }
        }
        else if (cmd == '\n' || cmd == '\r') {
            // Ignore newlines
        }
        else {
            Serial.printf("Unknown command: %c (use H or L)\n", cmd);
        }
    }

    // Update display if needed
    if (needsUpdate) {
        updateLED();
    }

    delay(10);  // Small delay to prevent serial overflow
}
