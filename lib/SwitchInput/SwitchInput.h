/**
 * SwitchInput Library
 *
 * Unified switch input handling for all F-16 cockpit panels.
 * Supports basic switches, encoders, 3-position switches, and momentary push buttons.
 * Handles CAN transmission with change detection and periodic broadcasts.
 *
 * DBC-Driven Architecture:
 *   Panel firmware maps GPIO pins directly to DBC struct field pointers.
 *   Library updates fields in-place, panel calls packMessage() to encode via DBC pack functions.
 *
 * Usage:
 *   viper_cnsl_rt_lighting_t msg;
 *   SwitchInput switches(CAN_ADDRESS, message_length);
 *   switches.addSwitch(gpio, VIPER_FIELD(msg, signal_name), activeLow);
 *   switches.addEncoder(pinA, pinB, pinSW,
 *                       VIPER_FIELD(msg, signal_cw),
 *                       VIPER_FIELD(msg, signal_ccw),
 *                       VIPER_FIELD(msg, signal_sw));
 *   switches.add3PositionSwitch(gpio1, gpio2,
 *                               VIPER_FIELD(msg, pos1),
 *                               VIPER_FIELD(msg, pos_middle),
 *                               VIPER_FIELD(msg, pos3));
 *   switches.begin();
 *
 *   // In loop:
 *   switches.update();
 */

#ifndef SWITCH_INPUT_H
#define SWITCH_INPUT_H

#include <Arduino.h>
#include <Encoder.h>
#include "PanelConfig.h"

// ========================================
// Configuration Constants
// ========================================

#define MAX_BASIC_SWITCHES 64
#define MAX_ENCODERS 12
#define MAX_THREE_POSITION_SWITCHES 16
#define MAX_MOMENTARY_BUTTONS 32

#define SWITCH_SEND_INTERVAL 50         // 50ms = 20Hz update rate
#define PERIODIC_SEND_INTERVAL 5000     // 5 second full state broadcast

// Encoder configuration
#define ENCODER_PULSE_DURATION 75       // milliseconds to hold encoder rotation bit
#define ENCODER_DEBOUNCE_THRESHOLD 2    // Minimum delta to register rotation
#define ENCODER_DIRECTION_LOCK_MS 50    // Ignore direction reversals within this time

// ========================================
// Switch Type Structures
// ========================================

struct BasicSwitch {
    uint8_t gpio;           // GPIO pin number
    uint8_t* field;         // Pointer to DBC struct field
    bool activeLow;         // true = active when LOW, false = active when HIGH
};

struct EncoderSwitch {
    uint8_t pinA;           // Encoder phase A
    uint8_t pinB;           // Encoder phase B
    uint8_t pinSW;          // Push button (active LOW)
    uint8_t* fieldCW;       // Pointer to DBC CW rotation field
    uint8_t* fieldCCW;      // Pointer to DBC CCW rotation field
    uint8_t* fieldSW;       // Pointer to DBC push button field

    // Runtime state (managed by library)
    Encoder* encoder;
    long lastPosition;
    int8_t lastDirection;
    unsigned long lastChangeTime;
    unsigned long cwPulseEnd;
    unsigned long ccwPulseEnd;
};

struct ThreePositionSwitch {
    uint8_t gpio1;          // First outer position GPIO
    uint8_t gpio2;          // Second outer position GPIO
    uint8_t* fieldPos1;     // Pointer to DBC position 1 field
    uint8_t* fieldMiddle;   // Pointer to DBC middle position field (computed)
    uint8_t* fieldPos3;     // Pointer to DBC position 3 field
};

struct MomentaryButton {
    uint8_t gpio;           // GPIO pin number
    uint8_t* field;         // Pointer to DBC struct field
    bool activeLow;         // true = active when LOW, false = active when HIGH

    // Runtime state for debouncing
    bool lastState;
    unsigned long lastChangeTime;
};

// ========================================
// Main SwitchInput Class
// ========================================

class SwitchInput {
public:
    /**
     * Constructor
     * @param canAddress CAN bus address for this panel (e.g., VIPER_CNSL_RT_LIGHTING_FRAME_ID)
     * @param messageLength Length of packed CAN message in bytes (e.g., VIPER_CNSL_RT_LIGHTING_LENGTH)
     */
    SwitchInput(uint16_t canAddress, uint8_t messageLength);

    // ========================================
    // Configuration (call before begin())
    // ========================================

    /**
     * Add a basic toggle switch or rotary switch position
     * @param gpio GPIO pin number
     * @param field Pointer to DBC struct field (use VIPER_FIELD macro)
     * @param activeLow true if switch is active when pin is LOW (default for INPUT_PULLUP)
     */
    void addSwitch(uint8_t gpio, uint8_t* field, bool activeLow = true);

    /**
     * Add a rotary encoder with push button
     * @param pinA Encoder phase A GPIO
     * @param pinB Encoder phase B GPIO
     * @param pinSW Push button GPIO (active LOW)
     * @param fieldCW Pointer to DBC CW rotation field (use VIPER_FIELD macro)
     * @param fieldCCW Pointer to DBC CCW rotation field (use VIPER_FIELD macro)
     * @param fieldSW Pointer to DBC push button field (use VIPER_FIELD macro)
     */
    void addEncoder(uint8_t pinA, uint8_t pinB, uint8_t pinSW,
                    uint8_t* fieldCW, uint8_t* fieldCCW, uint8_t* fieldSW);

    /**
     * Add a 3-position switch with center detent
     * Automatically computes middle position when both outer GPIOs are HIGH (inactive).
     *
     * @param gpio1 GPIO for position 1 (outer position)
     * @param gpio2 GPIO for position 3 (other outer position)
     * @param fieldPos1 Pointer to DBC position 1 field (use VIPER_FIELD macro)
     * @param fieldMiddle Pointer to DBC middle position field (use VIPER_FIELD macro)
     * @param fieldPos3 Pointer to DBC position 3 field (use VIPER_FIELD macro)
     */
    void add3PositionSwitch(uint8_t gpio1, uint8_t gpio2,
                            uint8_t* fieldPos1, uint8_t* fieldMiddle, uint8_t* fieldPos3);

    /**
     * Add a momentary push button
     * @param gpio GPIO pin number
     * @param field Pointer to DBC struct field (use VIPER_FIELD macro)
     * @param activeLow true if button is active when pin is LOW
     * @param debounceMs Debounce time in milliseconds (default 50ms)
     */
    void addMomentaryButton(uint8_t gpio, uint8_t* field, bool activeLow = true, uint8_t debounceMs = 50);

    // ========================================
    // Runtime Methods
    // ========================================

    /**
     * Initialize GPIOs and encoder objects
     * Call this in setup() after adding all switches
     */
    void begin();

    /**
     * Read all switch states and send CAN updates if needed
     * Call this in loop()
     */
    void update();

    /**
     * Force immediate CAN transmission (ignores timing)
     */
    void forceSend();


    // ========================================
    // Configuration Setters
    // ========================================

    /**
     * Override default update rate (default 50ms = 20Hz)
     */
    void setUpdateRate(unsigned long intervalMs);

    /**
     * Override default periodic broadcast interval (default 1000ms)
     */
    void setPeriodicBroadcast(unsigned long intervalMs);

    // ========================================
    // DBC Integration (Pure Virtual)
    // ========================================

    /**
     * Pack current switch states into DBC message buffer.
     * Panel-specific derived class calls DBC-generated viper_*_pack() function.
     *
     * @param buffer Output buffer for packed CAN message
     * @param maxLength Maximum buffer size
     * @return Number of bytes written to buffer (should match DBC message length), or -1 on error
     */
    virtual int packMessage(uint8_t* buffer, size_t maxLength) = 0;

private:
    // CAN configuration
    uint16_t _canAddress;
    uint8_t _messageLength;

    // Previous message buffer for change detection
    uint8_t _prevPackedMessage[16];
    bool _hasInitialState;

    // Timing
    unsigned long _lastSend;
    unsigned long _lastPeriodicSend;
    unsigned long _sendInterval;
    unsigned long _periodicInterval;

    // Switch storage
    BasicSwitch _basicSwitches[MAX_BASIC_SWITCHES];
    int _basicSwitchCount;

    EncoderSwitch _encoders[MAX_ENCODERS];
    int _encoderCount;

    ThreePositionSwitch _threePosSwitches[MAX_THREE_POSITION_SWITCHES];
    int _threePosSwitchCount;

    MomentaryButton _momentaryButtons[MAX_MOMENTARY_BUTTONS];
    int _momentaryButtonCount;
    uint8_t _buttonDebounceMs;

    // Internal methods
    void readBasicSwitches();
    void readEncoders();
    void read3PositionSwitches();
    void readMomentaryButtons();

    bool hasChanged();
    void sendToCANBus();
};

#endif // SWITCH_INPUT_H
