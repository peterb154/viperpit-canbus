#include <Arduino.h>
#include <ArduinoJson.h>
#include "driver/twai.h"
#include "PanelConfig.h"
#include "../lib/CANMessages/viper.h"
#include "../include/SwitchRouting.h"
#include <Wire.h>

// ============================================================================
// MASTER ESP32 - DUAL ROLE ARCHITECTURE
// ============================================================================
//
// ROLE A (Task on Core 1): Serial -> CAN Bus Proxy
//   - Receives JSON data from Python collector over serial
//   - Parses and forwards ALL data to CAN bus (stupid proxy)
//   - No special handling - collector decides what to send
//
// ROLE B (Task on Core 1): CAN Bus -> I2C Router
//   - Receives switch data from console panels via CAN bus
//   - Routes to appropriate Pico joystick via I2C multiplexer (defined with include/SwitchRouting.h)
//   - Handles ACK protocol and retries to joysticks
//
// Both tasks run independently on Core 1 (Core 0 reserved for WiFi/system)
// ============================================================================

// Forward declarations - Role A (Serial -> CAN)
void taskSerialToCANProxy(void* parameter);
void processSerialJSON();
void sendCANHexString(uint16_t canAddress, const char* hexStr);

// Forward declarations - Role B (CAN -> I2C)
void taskCANToI2CRouter(void* parameter);
void processTWAIReceive();
void processSwitchFrame(uint16_t canAddr, uint8_t* frameData, uint8_t frameLength);
void transmitToAllPicos();

int messageCount = 0;

// I2C Pin Configuration (ESP32-S3) - Single bus with TCA9548A multiplexer
#define I2C_SDA         13  // ESP32 GPIO13 -> TCA9548A SDA
#define I2C_SCL         14  // ESP32 GPIO14 -> TCA9548A SCL
#define TCA9548A_ADDR   0x70  // TCA9548A multiplexer address (A0-A2 floating/GND)

// TCA9548A channels (each connected to one Pico via GP4=SDA, GP5=SCL)
#define MUX_CHANNEL_PICO1  0  // TCA9548A SC0/SD0 -> Pico 1
#define MUX_CHANNEL_PICO2  1  // TCA9548A SC1/SD1 -> Pico 2
#define MUX_CHANNEL_PICO3  2  // TCA9548A SC2/SD2 -> Pico 3
#define MUX_CHANNEL_PICO4  3  // TCA9548A SC3/SD3 -> Pico 4

// I2C Protocol constants
#define CMD_BUTTON_DATA 0x01
#define ACK_SUCCESS     0xA5
#define ACK_ERROR       0xE0
#define MAX_RETRIES     3
#define ACK_TIMEOUT     10  // 10ms timeout for ACK

// I2C address - all Picos use same address (multiplexer separates them)
#define PICO_ADDR   0x10

// Switch state storage (16 bytes = 128 switches each)
uint8_t pico1Switches[16] = {0};
uint8_t pico2Switches[16] = {0};
uint8_t pico3Switches[16] = {0};
uint8_t pico4Switches[16] = {0};

// Previous state for change detection
uint8_t prevPico1Switches[16] = {0};
uint8_t prevPico2Switches[16] = {0};
uint8_t prevPico3Switches[16] = {0};
uint8_t prevPico4Switches[16] = {0};

// Periodic I2C transmission
unsigned long lastI2CTransmit = 0;
const unsigned long I2C_TRANSMIT_INTERVAL = 20; // 20ms = 50Hz update rate

// Select TCA9548A multiplexer channel (0-7)
void selectMuxChannel(uint8_t channel) {
    Wire.beginTransmission(TCA9548A_ADDR);
    Wire.write(1 << channel);  // Enable channel (bit position = channel number)
    Wire.endTransmission();
}

bool sendToPicoWithAck(uint8_t muxChannel, uint8_t address, uint8_t* data, int dataSize, const char* picoName) {
    selectMuxChannel(muxChannel);  // Select the Pico's channel on the multiplexer
    delay(1);  // Small delay after channel selection
    for (int retry = 0; retry < MAX_RETRIES; retry++) {
        // Send command + data
        Wire.beginTransmission(address);
        Wire.write(CMD_BUTTON_DATA);  // Command byte
        for (int i = 0; i < dataSize; i++) {
            Wire.write(data[i]);
        }
        uint8_t sendResult = Wire.endTransmission();

        if (sendResult != 0) {
            PanelConfig::telnetPrintln("I2C send failed to " + String(picoName) + " (retry " + String(retry + 1) + ") - error " + String(sendResult));
            delay(2);
            continue;
        }

        // Minimal delay for Pico to process
        delay(1);

        // Request acknowledgment
        Wire.requestFrom(address, (uint8_t)1);
        unsigned long ackStart = millis();

        while (!Wire.available() && (millis() - ackStart) < ACK_TIMEOUT) {
            delay(1);
        }

        if (Wire.available()) {
            uint8_t ack = Wire.read();
            if (ack == ACK_SUCCESS) {
                if (retry > 0) {
                    PanelConfig::telnetPrintln(String(picoName) + " ACK received (retry " + String(retry + 1) + ")");
                }
                return true;  // Success!
            } else {
                PanelConfig::telnetPrintln(String(picoName) + " sent bad ACK: 0x" + String(ack, HEX) + " (retry " + String(retry + 1) + ")");
            }
        } else {
            PanelConfig::telnetPrintln(String(picoName) + " no ACK received (retry " + String(retry + 1) + ")");
        }

        delay(2);  // Wait before retry
    }
    
    PanelConfig::telnetPrintln(String(picoName) + " FAILED after " + String(MAX_RETRIES) + " retries");
    return false;
}

// Get pointer to Pico buffer based on Pico number (1-4)
uint8_t* getPicoBuffer(uint8_t picoNum) {
    switch(picoNum) {
        case 1: return pico1Switches;
        case 2: return pico2Switches;
        case 3: return pico3Switches;
        case 4: return pico4Switches;
        default: return nullptr;
    }
}

// Get pointer to previous Pico buffer based on Pico number (1-4)
uint8_t* getPrevPicoBuffer(uint8_t picoNum) {
    switch(picoNum) {
        case 1: return prevPico1Switches;
        case 2: return prevPico2Switches;
        case 3: return prevPico3Switches;
        case 4: return prevPico4Switches;
        default: return nullptr;
    }
}

// Check if buffer changed
bool bufferChanged(uint8_t* current, uint8_t* previous, int size) {
    for (int i = 0; i < size; i++) {
        if (current[i] != previous[i]) {
            return true;
        }
    }
    return false;
}

// Process incoming CAN switch frame using routing table
void processSwitchFrame(uint16_t canAddr, uint8_t* frameData, uint8_t frameLength) {
    // Validate address range
    if (!isValidSwitchAddress(canAddr)) {
        return;  // Silently ignore invalid addresses
    }

    bool mappingFound = false;
    bool anyChanges = false;

    // Look through all mappings for this CAN address
    for (int i = 0; i < NUM_SWITCH_MAPPINGS; i++) {
        const SwitchMapping* mapping = &SWITCH_MAPPINGS[i];

        if (mapping->canAddr == canAddr) {
            mappingFound = true;

            // Get target Pico buffer
            uint8_t* picoBuffer = getPicoBuffer(mapping->picoNum);
            uint8_t* prevBuffer = getPrevPicoBuffer(mapping->picoNum);
            if (!picoBuffer || !prevBuffer) {
                PanelConfig::telnetPrintln("Invalid Pico number in mapping: " + String(mapping->picoNum));
                continue;
            }

            // Track which buttons changed
            String changedButtons = "";
            int changeCount = 0;

            // Extract bits from CAN frame and copy to Pico buffer
            for (uint8_t bit = 0; bit < mapping->bitCount; bit++) {
                uint8_t sourceBit = mapping->startBit + bit;
                uint8_t destBit = mapping->startButton + bit;

                // Read bit from CAN frame
                uint8_t sourceByteIdx = sourceBit / 8;
                uint8_t sourceBitPos = sourceBit % 8;

                if (sourceByteIdx >= frameLength) continue; // Bit outside frame

                bool bitValue = (frameData[sourceByteIdx] >> sourceBitPos) & 0x01;

                // Check previous value
                uint8_t destByteIdx = destBit / 8;
                uint8_t destBitPos = destBit % 8;
                bool prevValue = (prevBuffer[destByteIdx] >> destBitPos) & 0x01;

                // Write bit to Pico buffer
                if (bitValue) {
                    picoBuffer[destByteIdx] |= (1 << destBitPos);  // Set bit
                } else {
                    picoBuffer[destByteIdx] &= ~(1 << destBitPos); // Clear bit
                }

                // Log if changed
                if (bitValue != prevValue) {
                    anyChanges = true;
                    if (changeCount > 0) changedButtons += ", ";
                    changedButtons += "btn" + String(destBit) + "=" + (bitValue ? "ON" : "OFF");
                    changeCount++;
                }
            }

            // Only log if something changed
            if (anyChanges) {
                PanelConfig::telnetPrintln("CAN 0x" + String(canAddr, HEX) + " -> Pico " + String(mapping->picoNum) +
                                        ": " + changedButtons);
            }
        }
    }

    if (!mappingFound) {
        // Only log unknown addresses once
        static uint16_t lastUnknown = 0;
        if (canAddr != lastUnknown) {
            PanelConfig::telnetPrintln("Unknown CAN address: 0x" + String(canAddr, HEX));
            lastUnknown = canAddr;
        }
    }
}

void processTWAIReceive() {
    twai_message_t message;

    if (twai_receive(&message, pdMS_TO_TICKS(1)) == ESP_OK) {
        // Check if this is a switch message (0x001-0x0FF)
        if (isValidSwitchAddress(message.identifier)) {
            processSwitchFrame(message.identifier, message.data, message.data_length_code);
        }
        else {
            // Unknown message type (only log once per type)
            static uint16_t lastUnknownType = 0;
            if (message.identifier != lastUnknownType) {
                PanelConfig::telnetPrintln("Unknown CAN type: 0x" + String(message.identifier, HEX));
                lastUnknownType = message.identifier;
            }
        }
    }
}

// Periodically transmit all Pico buffers via I2C
void transmitToAllPicos() {
    if (millis() - lastI2CTransmit < I2C_TRANSMIT_INTERVAL) {
        return; // Not time yet
    }
    lastI2CTransmit = millis();

    // Check which Picos have data AND data changed
    bool pico1Changed = bufferChanged(pico1Switches, prevPico1Switches, 16);
    bool pico2Changed = bufferChanged(pico2Switches, prevPico2Switches, 16);
    bool pico3Changed = bufferChanged(pico3Switches, prevPico3Switches, 16);
    bool pico4Changed = bufferChanged(pico4Switches, prevPico4Switches, 16);

    bool anythingSent = false;

    // Send to Pico 1 if changed
    if (pico1Changed) {
        if (sendToPicoWithAck(MUX_CHANNEL_PICO1, PICO_ADDR, pico1Switches, 16, "Pico 1")) {
            memcpy(prevPico1Switches, pico1Switches, 16);
            PanelConfig::telnetPrintln("I2C: Pico 1 updated");
            anythingSent = true;
        }
    }

    // Send to Pico 2 if changed
    if (pico2Changed) {
        if (sendToPicoWithAck(MUX_CHANNEL_PICO2, PICO_ADDR, pico2Switches, 16, "Pico 2")) {
            memcpy(prevPico2Switches, pico2Switches, 16);
            PanelConfig::telnetPrintln("I2C: Pico 2 updated");
            anythingSent = true;
        }
    }

    // Send to Pico 3 if changed
    if (pico3Changed) {
        if (sendToPicoWithAck(MUX_CHANNEL_PICO3, PICO_ADDR, pico3Switches, 16, "Pico 3")) {
            memcpy(prevPico3Switches, pico3Switches, 16);
            PanelConfig::telnetPrintln("I2C: Pico 3 updated");
            anythingSent = true;
        }
    }

    // Send to Pico 4 if changed
    if (pico4Changed) {
        if (sendToPicoWithAck(MUX_CHANNEL_PICO4, PICO_ADDR, pico4Switches, 16, "Pico 4")) {
            memcpy(prevPico4Switches, pico4Switches, 16);
            PanelConfig::telnetPrintln("I2C: Pico 4 updated");
            anythingSent = true;
        }
    }
}

void setup() {
    // 921600, not 115200. This link is the system's bandwidth ceiling and it
    // was at 67% with less than half the panels built.
    //
    // USB does not save it: [env:master] sets ARDUINO_USB_CDC_ON_BOOT=0, so
    // Serial is a real hardware UART behind a CH343 USB-to-UART bridge. USB
    // runs at 12 Mbps but the bridge then clocks the data out over a genuine
    // 115200 line at 11.5 KB/s. A full sync is 767 bytes, so 10 Hz was
    // already two-thirds of capacity.
    //
    // At 921600 that drops to ~8%, leaving room for the remaining panels and
    // a faster loop rate. The collector's --baud default must match.
    //
    // NOTE the ESP32 boot ROM always logs at 115200, so the first few lines
    // after a reset look like garbage when monitoring at this speed. That is
    // expected; everything from "viper-master Starting..." onward is correct.
    // MUST come before begin(). The default RX buffer is 256 bytes, but a
    // full sync from the collector is ~767 bytes on one line.
    //
    // At 115200 that line takes ~67ms to arrive and the reader drains it as it
    // goes, so 256 bytes was survivable. At 921600 the same line lands in
    // ~8ms and overruns the buffer - which killed the master outright:
    // reachable with the port open and idle, dead within seconds of the
    // collector actually sending.
    //
    // Sized well past a full sync so the reader is never racing the UART.
    Serial.setRxBufferSize(4096);
    Serial.begin(921600);
    delay(1000);
    Serial.println(DEVICE_NAME " Starting...");
    
    PanelConfig::setupWiFi(DEVICE_NAME);
    PanelConfig::setupOTA(DEVICE_NAME);
    PanelConfig::setupTelnet(23);
    PanelConfig::setupTWAI();

    // Initialize single I2C bus with TCA9548A multiplexer
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(400000);  // 400kHz for fast communication

    PanelConfig::telnetPrintln(DEVICE_NAME " Ready ===");
    PanelConfig::telnetPrintln("I2C Bus Configuration:");
    PanelConfig::telnetPrintln("  Master Bus: SDA=GPIO" + String(I2C_SDA) + ", SCL=GPIO" + String(I2C_SCL));
    PanelConfig::telnetPrintln("  TCA9548A Multiplexer: 0x" + String(TCA9548A_ADDR, HEX) + " (A0-A2 floating)");
    PanelConfig::telnetPrintln("  Channel 0 -> Pico 1 (GP4=SDA, GP5=SCL)");
    PanelConfig::telnetPrintln("  Channel 1 -> Pico 2 (GP4=SDA, GP5=SCL)");
    PanelConfig::telnetPrintln("  Channel 2 -> Pico 3 (GP4=SDA, GP5=SCL)");
    PanelConfig::telnetPrintln("  Channel 3 -> Pico 4 (GP4=SDA, GP5=SCL)");
    PanelConfig::telnetPrintln("  All Picos use I2C address: 0x" + String(PICO_ADDR, HEX));

    // Print switch routing table
    PanelConfig::telnetPrintln("");
    PanelConfig::telnetPrintln("=== Switch Routing Configuration ===");
    PanelConfig::telnetPrintln("Loaded " + String(NUM_SWITCH_MAPPINGS) + " panel mapping(s):");
    for (int i = 0; i < NUM_SWITCH_MAPPINGS; i++) {
        const SwitchMapping* m = &SWITCH_MAPPINGS[i];
        PanelConfig::telnetPrintln("  [" + String(i + 1) + "] CAN 0x" + String(m->canAddr, HEX) +
                                " bits " + String(m->startBit) + "-" + String(m->startBit + m->bitCount - 1) +
                                " -> Pico " + String(m->picoNum) +
                                " buttons " + String(m->startButton) + "-" + String(m->startButton + m->bitCount - 1));
        PanelConfig::telnetPrintln("      " + String(m->description));
    }
    PanelConfig::telnetPrintln("====================================");
    PanelConfig::telnetPrintln("");
    PanelConfig::telnetPrintln("I2C transmission rate: " + String(I2C_TRANSMIT_INTERVAL) + "ms (" + String(1000 / I2C_TRANSMIT_INTERVAL) + "Hz)");

    // Launch FreeRTOS tasks for dual-role architecture
    PanelConfig::telnetPrintln("");
    PanelConfig::telnetPrintln("=== Launching FreeRTOS Tasks ===");

    // Task A: Serial -> CAN proxy (4KB stack, priority 1, Core 1)
    xTaskCreatePinnedToCore(
        taskSerialToCANProxy,        // Task function
        "SerialToCANProxy",          // Task name
        4096,                        // Stack size (bytes)
        NULL,                        // Parameters
        1,                           // Priority (1 = normal)
        NULL,                        // Task handle
        1                            // Core 1 (Core 0 reserved for WiFi)
    );

    // Task B: CAN -> I2C router (4KB stack, priority 1, Core 1)
    xTaskCreatePinnedToCore(
        taskCANToI2CRouter,          // Task function
        "CANToI2CRouter",            // Task name
        4096,                        // Stack size (bytes)
        NULL,                        // Parameters
        1,                           // Priority (1 = normal)
        NULL,                        // Task handle
        1                            // Core 1
    );

    PanelConfig::telnetPrintln("[Task A] Serial->CAN proxy: Created on Core 1");
    PanelConfig::telnetPrintln("[Task B] CAN->I2C router: Created on Core 1");
    PanelConfig::telnetPrintln("=================================");
    PanelConfig::telnetPrintln("");
    PanelConfig::telnetPrintln("System ready. Both tasks running independently.");
}

// ============================================================================
// ROLE A: SERIAL -> CAN BUS PROXY
// ============================================================================
// Receives JSON from Python collector and forwards to CAN bus.
// This is a "dumb proxy" - collector encodes with cantools, master just forwards bytes.

/**
 * Parse hex string and send raw bytes to CAN bus.
 * Collector already encoded the data using cantools/DBC - just forward as-is.
 *
 * @param canAddress CAN frame ID (e.g., 0x415)
 * @param hexStr Hex string from collector (e.g., "cf07fd0a7017")
 */
void sendCANHexString(uint16_t canAddress, const char* hexStr) {
    uint8_t data[8];  // Max 8 bytes for CAN message
    uint8_t dataLength = 0;

    // Parse hex string -> byte array
    // "cf07fd0a7017" -> [0xCF, 0x07, 0xFD, 0x0A, 0x70, 0x17]
    size_t hexLen = strlen(hexStr);
    for (size_t i = 0; i < hexLen && dataLength < 8; i += 2) {
        // Parse 2 hex chars -> 1 byte
        char byteStr[3] = {hexStr[i], hexStr[i+1], '\0'};
        data[dataLength++] = (uint8_t)strtol(byteStr, NULL, 16);
    }

    if (dataLength == 0) {
        PanelConfig::telnetPrintln("Empty hex string for 0x" + String(canAddress, HEX));
        return;
    }

    // Send to CAN bus
    if (PanelConfig::sendTWAI(canAddress, data, dataLength)) {
        // Log transmission with hex data
        String msg = "CAN 0x" + String(canAddress, HEX) + " [" + String(dataLength) + "]: ";
        for (int i = 0; i < dataLength; i++) {
            if (i > 0) msg += " ";
            if (data[i] < 0x10) msg += "0";
            msg += String(data[i], HEX);
        }
        PanelConfig::telnetPrintln(msg);
    } else {
        PanelConfig::telnetPrintln("TWAI failed: 0x" + String(canAddress, HEX));
    }

    delayMicroseconds(500);  // 0.5ms between messages to prevent bus flooding
}

/**
 * Process incoming serial JSON and forward all data to CAN bus.
 * Dumb proxy - just parse hex strings and forward bytes to CAN.
 */
void processSerialJSON() {
    if (!Serial.available()) return;

    String jsonLine = Serial.readStringUntil('\n');
    jsonLine.trim();
    if (jsonLine.length() == 0) return;

    messageCount++;
    PanelConfig::telnetPrintln("Serial RX [" + String(jsonLine.length()) + " bytes] msg #" + String(messageCount));

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, jsonLine);

    if (error) {
        PanelConfig::telnetPrintln("JSON parse error: " + String(error.c_str()));
        PanelConfig::telnetPrintln("  Raw: " + jsonLine.substring(0, 100));
        return;
    }

    String type = doc["type"];
    if (type != "can_data") {
        PanelConfig::telnetPrintln("Unknown type: " + type);
        return;
    }

    JsonObject data = doc["data"];
    int sentCount = 0;

    // Iterate through all CAN addresses and forward hex strings to CAN bus
    for (JsonPair kv : data) {
        // Parse CAN address (sent as hex string like "0x100")
        uint16_t canAddress = (uint16_t)strtol(kv.key().c_str(), NULL, 0);

        // Get hex string value (e.g., "cf07fd0a7017")
        const char* hexStr = kv.value().as<const char*>();

        if (hexStr != nullptr && strlen(hexStr) > 0) {
            sendCANHexString(canAddress, hexStr);
            sentCount++;
        }
    }

    if (sentCount > 0) {
        PanelConfig::telnetPrintln("Broadcast: " + String(sentCount) + " CAN msgs");
    }
}

/**
 * FreeRTOS task: Serial -> CAN proxy
 * Runs continuously, processing serial input and forwarding to CAN bus.
 */
void taskSerialToCANProxy(void* parameter) {
    PanelConfig::telnetPrintln("[Task A] Serial->CAN proxy started");

    while (true) {
        processSerialJSON();
        vTaskDelay(1);  // Yield to other tasks (1ms)
    }
}


// ============================================================================
// ROLE B: CAN BUS -> I2C ROUTER
// ============================================================================
// Receives switch data from console panels via CAN and routes to Pico joysticks.

/**
 * FreeRTOS task: CAN -> I2C router
 * Runs continuously, receiving CAN switch data and forwarding to Picos.
 */
void taskCANToI2CRouter(void* parameter) {
    PanelConfig::telnetPrintln("[Task B] CAN->I2C router started");

    while (true) {
        // Check for incoming CAN messages from cockpit panels
        processTWAIReceive();

        // Periodically transmit switch data to all Picos
        transmitToAllPicos();

        vTaskDelay(1);  // Yield to other tasks (1ms)
    }
}

// ============================================================================
// MAIN LOOP
// ============================================================================
// Minimal loop - just handles WiFi/OTA/Telnet
// Both primary roles run as independent FreeRTOS tasks

void loop() {
    PanelConfig::handleOTA();
    PanelConfig::handleTelnet();
    delay(10);  // Keep watchdog happy
}