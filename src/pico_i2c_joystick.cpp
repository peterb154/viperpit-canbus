#include <Arduino.h>
#include <PicoGamepad.h>
#include <Wire.h>

// Raspberry Pi Pico 128-button joystick with I2C communication  
// Much simpler than SPI!

#define PICO_I2C_ADDR    0x10   // This Pico's I2C address (0x10 = Pico 1)
#define BUTTON_DATA_SIZE 16     // 16 bytes = 128 bits = 128 buttons

// Protocol constants
#define CMD_BUTTON_DATA 0x01
#define ACK_SUCCESS     0xA5
#define ACK_ERROR       0xE0

// I2C Pin Configuration (Pico I2C0)
#define PICO_SDA    4   // GP4 → I2C Mux SDx (data)
#define PICO_SCL    5   // GP5 → I2C Mux SCx (clock) 

PicoGamepad gamepad;

uint8_t buttonData[BUTTON_DATA_SIZE] = {0};
uint8_t currentButtonState[BUTTON_DATA_SIZE] = {0};  // Persistent button state
bool dataReceived = false;
uint8_t ackResponse = ACK_ERROR;  // Response to send when requested

// I2C receive callback - much simpler than SPI bit-banging!
void receiveEvent(int bytes) {
    if (bytes < 1) {
        ackResponse = ACK_ERROR;
        return;
    }

    uint8_t command = Wire.read();

    if (command == CMD_BUTTON_DATA && bytes == (BUTTON_DATA_SIZE + 1)) {
        // Read button data
        int index = 0;
        while (Wire.available() && index < BUTTON_DATA_SIZE) {
            buttonData[index] = Wire.read();
            index++;
        }

        if (index == BUTTON_DATA_SIZE) {
            dataReceived = true;
            ackResponse = ACK_SUCCESS;
        } else {
            ackResponse = ACK_ERROR;
        }
    } else {
        // Unknown command or wrong size - flush remaining bytes
        while (Wire.available()) {
            Wire.read();
        }
        ackResponse = ACK_ERROR;
    }
}

// I2C request callback - send acknowledgment
void requestEvent() {
    Wire.write(ackResponse);
}

void setup() {
    Serial.begin(115200);
    delay(2000); // Give time for USB enumeration
    
    Serial.println("=== Raspberry Pi Pico I2C Joystick ===");
    Serial.println("Connected via TCA9548A I2C Multiplexer");
    Serial.print("I2C address: 0x");
    Serial.println(PICO_I2C_ADDR, HEX);
    Serial.println("I2C Pin Configuration:");
    Serial.print("  SDA: GP"); Serial.println(PICO_SDA);
    Serial.print("  SCL: GP"); Serial.println(PICO_SCL);
    Serial.println("  Note: GP4/GP5 are default I2C0 pins on Pico");
    Serial.println();

    // Initialize I2C slave (GP4/GP5 are default I2C0 pins, no need to set explicitly)
    Wire.begin(PICO_I2C_ADDR);
    Wire.onReceive(receiveEvent);  // Set callback for incoming data
    Wire.onRequest(requestEvent);  // Set callback for ACK requests
    
    // Initialize joystick - no begin() method needed for PicoGamepad
    Serial.println("Joystick initialized with 128 buttons!");
    Serial.println("Waiting for I2C data from ESP32 master...");
    Serial.println();
    
    delay(1000);
}

void loop() {
    static unsigned long lastStatsTime = 0;
    static int messagesReceived = 0;
    static unsigned long totalProcessTime = 0;
    static unsigned long lastHeartbeat = 0;

    // Heartbeat every 5 seconds to show we're alive
    if (millis() - lastHeartbeat >= 5000) {
        Serial.println("*** PICO ALIVE: Waiting for I2C data... ***");
        lastHeartbeat = millis();
    }

    // Process received data - much simpler than SPI!
    if (dataReceived) {
        unsigned long processStart = micros();
        // Find which buttons changed state and report them
        for (int byteIndex = 0; byteIndex < BUTTON_DATA_SIZE; byteIndex++) {
            uint8_t newByte = buttonData[byteIndex];
            uint8_t oldByte = currentButtonState[byteIndex];
            
            // Process each bit in the byte (8 buttons per byte)
            for (int bitIndex = 0; bitIndex < 8; bitIndex++) {
                int buttonNumber = (byteIndex * 8) + bitIndex;
                bool newState = (newByte >> bitIndex) & 0x01;
                bool oldState = (oldByte >> bitIndex) & 0x01;
                
                // Report button state changes
                if (newState && !oldState) {
                    Serial.print("Button ");
                    Serial.print(buttonNumber);
                    Serial.println(" PRESSED");
                } else if (!newState && oldState) {
                    Serial.print("Button ");
                    Serial.print(buttonNumber);
                    Serial.println(" UNPRESSED");
                }
            }
        }
        
        // Update persistent button state with new data
        memcpy(currentButtonState, buttonData, BUTTON_DATA_SIZE);
        
        // Apply current button states to gamepad
        for (int byteIndex = 0; byteIndex < BUTTON_DATA_SIZE; byteIndex++) {
            uint8_t currentByte = currentButtonState[byteIndex];
            
            for (int bitIndex = 0; bitIndex < 8; bitIndex++) {
                int buttonNumber = (byteIndex * 8) + bitIndex;
                bool buttonState = (currentByte >> bitIndex) & 0x01;
                gamepad.SetButton(buttonNumber, buttonState);
            }
        }
        
        // Send update to host
        gamepad.send_update();
        
        dataReceived = false;
        
        // Update timing statistics
        unsigned long processTime = micros() - processStart;
        messagesReceived++;
        totalProcessTime += processTime;
        
        // Show performance stats every 5 seconds
        if (millis() - lastStatsTime >= 5000) {
            float avgProcessTime = (float)totalProcessTime / messagesReceived;
            float messagesPerSec = messagesReceived / 5.0;
            Serial.print("*** PICO PERFORMANCE: Avg ");
            Serial.print(avgProcessTime);
            Serial.print(" us/msg, ");
            Serial.print(messagesPerSec);
            Serial.println(" msgs/sec ***");
            
            // Reset counters
            messagesReceived = 0;
            totalProcessTime = 0;
            lastStatsTime = millis();
        }
    }
    
    delay(1); // Small delay for stability
}