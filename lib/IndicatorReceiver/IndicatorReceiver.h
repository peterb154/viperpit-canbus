/**
 * IndicatorReceiver Library
 *
 * Unified CAN message reception and filtering for indicator panels.
 * Handles receiving indicator data from CAN bus and routing to panel-specific handlers.
 * Also provides standardized backlight control reception.
 *
 * Usage:
 *   IndicatorReceiver indicators;
 *   indicators.addHandler(CAN_IND_CAUTION_PANEL, handleCautionData);
 *   indicators.addHandler(CAN_GA_FUEL_QTY, handleFuelData);
 *   indicators.begin();
 *
 *   // In loop:
 *   indicators.processMessages();  // Automatically handles backlight + custom handlers
 */

#ifndef INDICATOR_RECEIVER_H
#define INDICATOR_RECEIVER_H

#include <Arduino.h>
#include "driver/twai.h"
#include "PanelConfig.h"
#include "../CANMessages/viper.h"

// ========================================
// Configuration Constants
// ========================================

#define MAX_INDICATOR_HANDLERS 24

// ========================================
// Handler Function Type
// ========================================

/**
 * Callback function signature for handling CAN messages
 * @param address CAN message ID that triggered this handler
 * @param data Pointer to message data bytes
 * @param length Number of data bytes (DLC)
 */
typedef void (*IndicatorHandler)(uint16_t address, const uint8_t* data, uint8_t length);

// ========================================
// Handler Registration Structure
// ========================================

struct HandlerEntry {
    uint16_t canAddress;
    IndicatorHandler handler;
};

// ========================================
// Main IndicatorReceiver Class
// ========================================

class IndicatorReceiver {
public:
    /**
     * Constructor
     * @param useTasking If true, run indicator processing on separate FreeRTOS task (Core 0)
     */
    IndicatorReceiver(bool useTasking = false);

    // ========================================
    // Configuration Methods
    // ========================================

    /**
     * Register a handler for a specific CAN address
     * @param canAddress CAN bus address to listen for (e.g., CAN_IND_CAUTION_PANEL)
     * @param handler Callback function to invoke when message received
     */
    void addHandler(uint16_t canAddress, IndicatorHandler handler);

    /**
     * Enable automatic backlight handling (enabled by default)
     * When enabled, CAN_SYS_LIGHTING messages automatically call PanelConfig::setBacklightBrightness()
     */
    void enableBacklightHandler(bool enable = true);

    /**
     * Initialize the indicator receiver
     * Call this in setup() after registering handlers
     */
    void begin();

    // ========================================
    // Runtime Methods
    // ========================================

    /**
     * Process incoming CAN messages and dispatch to handlers
     * Call this in loop()
     * @param timeoutMs Maximum time to spend processing messages (default 10ms)
     */
    void processMessages(unsigned long timeoutMs = 10);

    /**
     * Drain CAN queue without processing (useful for switch panels that don't need indicators)
     * This prevents CAN buffer overflow on panels that only send data
     */
    void drainQueue();

    // ========================================
    // Statistics (for debugging)
    // ========================================

    /**
     * Get count of messages received since last reset
     */
    unsigned long getReceivedCount();

    /**
     * Get count of messages handled (matched a registered handler)
     */
    unsigned long getHandledCount();

    /**
     * Get count of messages ignored (no handler registered)
     */
    unsigned long getIgnoredCount();

    /**
     * Reset statistics counters
     */
    void resetStats();

private:
    HandlerEntry _handlers[MAX_INDICATOR_HANDLERS];
    int _handlerCount;
    bool _backlightHandlerEnabled;
    bool _useTasking;

    // Statistics
    unsigned long _receivedCount;
    unsigned long _handledCount;
    unsigned long _ignoredCount;

    // FreeRTOS task handle (if using tasking)
    TaskHandle_t _taskHandle;

    // Internal methods
    void handleBacklightMessage(const uint8_t* data, uint8_t length);
    IndicatorHandler findHandler(uint16_t canAddress);
    void processMessagesInternal(unsigned long timeoutMs);

    // Static task wrapper for FreeRTOS
    static void indicatorTaskWrapper(void* parameter);
};

#endif // INDICATOR_RECEIVER_H
