/**
 * IndicatorReceiver Library Implementation
 */

#include "IndicatorReceiver.h"

// ========================================
// Constructor
// ========================================

IndicatorReceiver::IndicatorReceiver(bool useTasking)
    : _handlerCount(0),
      _backlightHandlerEnabled(true),
      _useTasking(useTasking),
      _receivedCount(0),
      _handledCount(0),
      _ignoredCount(0),
      _taskHandle(nullptr) {

    memset(_handlers, 0, sizeof(_handlers));
}

// ========================================
// Configuration Methods
// ========================================

void IndicatorReceiver::addHandler(uint16_t canAddress, IndicatorHandler handler) {
    if (_handlerCount >= MAX_INDICATOR_HANDLERS) {
        PanelConfig::telnetPrintln("ERROR: Max indicator handlers exceeded");
        return;
    }

    _handlers[_handlerCount].canAddress = canAddress;
    _handlers[_handlerCount].handler = handler;
    _handlerCount++;

    PanelConfig::telnetPrintln("Registered handler for CAN 0x" + String(canAddress, HEX));
}

void IndicatorReceiver::enableBacklightHandler(bool enable) {
    _backlightHandlerEnabled = enable;
}

void IndicatorReceiver::begin() {
    Serial.println("IndicatorReceiver initialized:");
    Serial.println("  Handlers: " + String(_handlerCount));
    Serial.println("  Backlight: " + String(_backlightHandlerEnabled ? "enabled" : "disabled"));
    Serial.println("  Tasking: " + String(_useTasking ? "enabled (Core 0)" : "disabled"));

    PanelConfig::telnetPrintln("IndicatorReceiver initialized:");
    PanelConfig::telnetPrintln("  Handlers: " + String(_handlerCount));
    PanelConfig::telnetPrintln("  Backlight: " + String(_backlightHandlerEnabled ? "enabled" : "disabled"));
    PanelConfig::telnetPrintln("  Tasking: " + String(_useTasking ? "enabled (Core 0)" : "disabled"));

    // If tasking enabled, create FreeRTOS task on Core 0
    if (_useTasking) {
        xTaskCreatePinnedToCore(
            indicatorTaskWrapper,    // Task function
            "IndicatorTask",         // Task name
            4096,                    // Stack size (bytes)
            this,                    // Parameter (this object)
            1,                       // Priority
            &_taskHandle,            // Task handle
            0                        // Core 0 (Core 1 for switches/main loop)
        );

        if (_taskHandle) {
            Serial.println("  Task created successfully on Core 0");
            PanelConfig::telnetPrintln("  Task created successfully on Core 0");
        } else {
            Serial.println("  ERROR: Failed to create task");
            PanelConfig::telnetPrintln("  ERROR: Failed to create task");
        }
    }
}

// ========================================
// Runtime Methods
// ========================================

void IndicatorReceiver::processMessages(unsigned long timeoutMs) {
    // If tasking is enabled, task handles it automatically
    if (_useTasking) {
        return;  // Don't process here, task handles it
    }

    // Otherwise, process in main loop
    processMessagesInternal(timeoutMs);
}

void IndicatorReceiver::drainQueue() {
    twai_message_t message;
    while (twai_receive(&message, pdMS_TO_TICKS(0)) == ESP_OK) {
        _receivedCount++;
        _ignoredCount++;
        // Drain only - no processing
    }
}

// ========================================
// Statistics Methods
// ========================================

unsigned long IndicatorReceiver::getReceivedCount() {
    return _receivedCount;
}

unsigned long IndicatorReceiver::getHandledCount() {
    return _handledCount;
}

unsigned long IndicatorReceiver::getIgnoredCount() {
    return _ignoredCount;
}

void IndicatorReceiver::resetStats() {
    _receivedCount = 0;
    _handledCount = 0;
    _ignoredCount = 0;
}

// ========================================
// Private Helper Methods
// ========================================

void IndicatorReceiver::handleBacklightMessage(const uint8_t* data, uint8_t length) {
    if (length >= 1) {
        uint8_t level = data[0];
        PanelConfig::setBacklightBrightness(level);
        PanelConfig::telnetPrintln("Backlight: " + String(level));
    }
}

IndicatorHandler IndicatorReceiver::findHandler(uint16_t canAddress) {
    for (int i = 0; i < _handlerCount; i++) {
        if (_handlers[i].canAddress == canAddress) {
            return _handlers[i].handler;
        }
    }
    return nullptr;
}

void IndicatorReceiver::processMessagesInternal(unsigned long timeoutMs) {
    unsigned long startTime = millis();
    twai_message_t message;

    // Process messages until timeout
    while (millis() - startTime < timeoutMs) {
        if (twai_receive(&message, pdMS_TO_TICKS(1)) == ESP_OK) {
            _receivedCount++;

            // Handle backlight messages if enabled (DBC-driven address)
            if (_backlightHandlerEnabled && message.identifier == VIPER_LIGHTING_FRAME_ID) {
                handleBacklightMessage(message.data, message.data_length_code);
                _handledCount++;
                continue;
            }

            // Find and invoke registered handler
            IndicatorHandler handler = findHandler(message.identifier);
            if (handler) {
                handler(message.identifier, message.data, message.data_length_code);
                _handledCount++;
            } else {
                _ignoredCount++;
            }
        }
    }
}

// ========================================
// FreeRTOS Task Implementation
// ========================================

void IndicatorReceiver::indicatorTaskWrapper(void* parameter) {
    IndicatorReceiver* self = static_cast<IndicatorReceiver*>(parameter);

    Serial.println("Indicator task started on Core " + String(xPortGetCoreID()));
    PanelConfig::telnetPrintln("Indicator task started on Core " + String(xPortGetCoreID()));

    while (true) {
        // Process messages continuously (10ms chunks)
        self->processMessagesInternal(10);

        // Yield to allow other tasks to run
        vTaskDelay(1 / portTICK_PERIOD_MS);
    }
}
