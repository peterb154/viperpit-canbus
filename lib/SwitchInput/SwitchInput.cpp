/**
 * SwitchInput Library Implementation
 *
 * DBC-Driven Architecture: Hardware updates DBC struct fields via pointers,
 * panel packMessage() encodes via DBC-generated pack functions.
 */

#include "SwitchInput.h"

// ========================================
// Constructor
// ========================================

SwitchInput::SwitchInput(uint16_t canAddress, uint8_t messageLength)
    : _canAddress(canAddress),
      _messageLength(messageLength),
      _hasInitialState(false),
      _lastSend(0),
      _lastPeriodicSend(0),
      _sendInterval(SWITCH_SEND_INTERVAL),
      _periodicInterval(PERIODIC_SEND_INTERVAL),
      _basicSwitchCount(0),
      _encoderCount(0),
      _threePosSwitchCount(0),
      _momentaryButtonCount(0),
      _buttonDebounceMs(50) {

    memset(_prevPackedMessage, 0, sizeof(_prevPackedMessage));
}

// ========================================
// Configuration Methods
// ========================================

void SwitchInput::addSwitch(uint8_t gpio, uint8_t* field, bool activeLow) {
    if (_basicSwitchCount >= MAX_BASIC_SWITCHES) {
        PanelConfig::telnetPrintln("ERROR: Max basic switches exceeded");
        return;
    }

    _basicSwitches[_basicSwitchCount].gpio = gpio;
    _basicSwitches[_basicSwitchCount].field = field;
    _basicSwitches[_basicSwitchCount].activeLow = activeLow;
    _basicSwitchCount++;
}

void SwitchInput::addEncoder(uint8_t pinA, uint8_t pinB, uint8_t pinSW,
                              uint8_t* fieldCW, uint8_t* fieldCCW, uint8_t* fieldSW) {
    if (_encoderCount >= MAX_ENCODERS) {
        PanelConfig::telnetPrintln("ERROR: Max encoders exceeded");
        return;
    }

    _encoders[_encoderCount].pinA = pinA;
    _encoders[_encoderCount].pinB = pinB;
    _encoders[_encoderCount].pinSW = pinSW;
    _encoders[_encoderCount].fieldCW = fieldCW;
    _encoders[_encoderCount].fieldCCW = fieldCCW;
    _encoders[_encoderCount].fieldSW = fieldSW;

    // Initialize runtime state
    _encoders[_encoderCount].encoder = nullptr;
    _encoders[_encoderCount].lastPosition = 0;
    _encoders[_encoderCount].lastDirection = 0;
    _encoders[_encoderCount].lastChangeTime = 0;
    _encoders[_encoderCount].cwPulseEnd = 0;
    _encoders[_encoderCount].ccwPulseEnd = 0;

    _encoderCount++;
}

void SwitchInput::add3PositionSwitch(uint8_t gpio1, uint8_t gpio2,
                                     uint8_t* fieldPos1, uint8_t* fieldMiddle, uint8_t* fieldPos3) {
    if (_threePosSwitchCount >= MAX_THREE_POSITION_SWITCHES) {
        PanelConfig::telnetPrintln("ERROR: Max 3-position switches exceeded");
        return;
    }

    _threePosSwitches[_threePosSwitchCount].gpio1 = gpio1;
    _threePosSwitches[_threePosSwitchCount].gpio2 = gpio2;
    _threePosSwitches[_threePosSwitchCount].fieldPos1 = fieldPos1;
    _threePosSwitches[_threePosSwitchCount].fieldMiddle = fieldMiddle;
    _threePosSwitches[_threePosSwitchCount].fieldPos3 = fieldPos3;
    _threePosSwitchCount++;
}

void SwitchInput::addMomentaryButton(uint8_t gpio, uint8_t* field, bool activeLow, uint8_t debounceMs) {
    if (_momentaryButtonCount >= MAX_MOMENTARY_BUTTONS) {
        PanelConfig::telnetPrintln("ERROR: Max momentary buttons exceeded");
        return;
    }

    _momentaryButtons[_momentaryButtonCount].gpio = gpio;
    _momentaryButtons[_momentaryButtonCount].field = field;
    _momentaryButtons[_momentaryButtonCount].activeLow = activeLow;
    _momentaryButtons[_momentaryButtonCount].lastState = false;
    _momentaryButtons[_momentaryButtonCount].lastChangeTime = 0;
    _momentaryButtonCount++;

    _buttonDebounceMs = debounceMs;
}

// ========================================
// Runtime Methods
// ========================================

void SwitchInput::begin() {
    // Initialize basic switch GPIOs
    for (int i = 0; i < _basicSwitchCount; i++) {
        pinMode(_basicSwitches[i].gpio, INPUT_PULLUP);
    }

    // Initialize encoder objects and GPIOs
    for (int i = 0; i < _encoderCount; i++) {
        _encoders[i].encoder = new Encoder(_encoders[i].pinA, _encoders[i].pinB);
        pinMode(_encoders[i].pinSW, INPUT_PULLUP);
        _encoders[i].lastPosition = _encoders[i].encoder->read();
    }

    // Initialize 3-position switch GPIOs
    for (int i = 0; i < _threePosSwitchCount; i++) {
        pinMode(_threePosSwitches[i].gpio1, INPUT_PULLUP);
        pinMode(_threePosSwitches[i].gpio2, INPUT_PULLUP);
    }

    // Initialize momentary button GPIOs
    for (int i = 0; i < _momentaryButtonCount; i++) {
        pinMode(_momentaryButtons[i].gpio, INPUT_PULLUP);
    }

    Serial.println("SwitchInput initialized:");
    Serial.println("  Basic switches: " + String(_basicSwitchCount));
    Serial.println("  Encoders: " + String(_encoderCount));
    Serial.println("  3-position switches: " + String(_threePosSwitchCount));
    Serial.println("  Momentary buttons: " + String(_momentaryButtonCount));
    Serial.println("  CAN Address: 0x" + String(_canAddress, HEX));

    PanelConfig::telnetPrintln("SwitchInput initialized:");
    PanelConfig::telnetPrintln("  Basic switches: " + String(_basicSwitchCount));
    PanelConfig::telnetPrintln("  Encoders: " + String(_encoderCount));
    PanelConfig::telnetPrintln("  3-position switches: " + String(_threePosSwitchCount));
    PanelConfig::telnetPrintln("  Momentary buttons: " + String(_momentaryButtonCount));
    PanelConfig::telnetPrintln("  CAN Address: 0x" + String(_canAddress, HEX));
}

void SwitchInput::update() {
    // Always read hardware to update DBC struct fields
    readBasicSwitches();
    readEncoders();
    read3PositionSwitches();
    readMomentaryButtons();

    unsigned long currentTime = millis();
    bool periodicSendDue = (currentTime - _lastPeriodicSend >= _periodicInterval);

    // Send at defined interval
    if (currentTime - _lastSend >= _sendInterval) {
        // Check if anything changed
        bool changed = hasChanged();

        // Send if changed OR periodic update is due
        if (changed || periodicSendDue) {
            // Log changes (skip logging if just periodic)
            if (changed) {
                PanelConfig::telnetPrintln("=== Switch State Changed ===");
            } else {
                PanelConfig::telnetPrintln("=== Periodic State Broadcast ===");
            }

            sendToCANBus();

            // Reset periodic timer if we just sent
            if (periodicSendDue) {
                _lastPeriodicSend = currentTime;
            }
        }

        _lastSend = currentTime;
    }
}

void SwitchInput::forceSend() {
    sendToCANBus();
    _lastSend = millis();
    _lastPeriodicSend = millis();
}

void SwitchInput::setUpdateRate(unsigned long intervalMs) {
    _sendInterval = intervalMs;
}

void SwitchInput::setPeriodicBroadcast(unsigned long intervalMs) {
    _periodicInterval = intervalMs;
}

// ========================================
// Private Helper Methods
// ========================================

void SwitchInput::readBasicSwitches() {
    for (int i = 0; i < _basicSwitchCount; i++) {
        bool pinState = digitalRead(_basicSwitches[i].gpio);
        bool isActive = (_basicSwitches[i].activeLow) ? (pinState == LOW) : (pinState == HIGH);

        // Write directly to DBC struct field
        *(_basicSwitches[i].field) = isActive ? 1 : 0;
    }
}

void SwitchInput::readEncoders() {
    unsigned long currentTime = millis();

    for (int i = 0; i < _encoderCount; i++) {
        long newPosition = _encoders[i].encoder->read();
        long delta = newPosition - _encoders[i].lastPosition;

        // Only react to significant changes (filters encoder bounce)
        if (abs(delta) >= ENCODER_DEBOUNCE_THRESHOLD) {
            int8_t newDirection = (delta > 0) ? 1 : -1;
            unsigned long timeSinceLastChange = currentTime - _encoders[i].lastChangeTime;

            // Block direction reversals that happen too quickly (likely bounce)
            bool isReversal = (_encoders[i].lastDirection != 0 && newDirection != _encoders[i].lastDirection);
            bool tooSoon = (timeSinceLastChange < ENCODER_DIRECTION_LOCK_MS);

            if (!isReversal || !tooSoon) {
                if (delta > 0) {
                    // Clockwise rotation - set field and start/restart timer
                    *(_encoders[i].fieldCW) = 1;
                    _encoders[i].cwPulseEnd = currentTime + ENCODER_PULSE_DURATION;
                    PanelConfig::telnetPrintln("Encoder " + String(i) + " (GPIO " + String(_encoders[i].pinA) + "/" + String(_encoders[i].pinB) + ") CW");
                } else {
                    // Counter-clockwise rotation - set field and start/restart timer
                    *(_encoders[i].fieldCCW) = 1;
                    _encoders[i].ccwPulseEnd = currentTime + ENCODER_PULSE_DURATION;
                    PanelConfig::telnetPrintln("Encoder " + String(i) + " (GPIO " + String(_encoders[i].pinA) + "/" + String(_encoders[i].pinB) + ") CCW");
                }
                _encoders[i].lastPosition = newPosition;
                _encoders[i].lastDirection = newDirection;
                _encoders[i].lastChangeTime = currentTime;
            } else {
                // Blocked: direction reversal too soon (likely bounce)
                PanelConfig::telnetPrintln("Encoder " + String(i) + " bounce blocked");
            }
        }

        // Check if CW pulse should end
        if (_encoders[i].cwPulseEnd > 0 && currentTime >= _encoders[i].cwPulseEnd) {
            *(_encoders[i].fieldCW) = 0;
            _encoders[i].cwPulseEnd = 0;
        }

        // Check if CCW pulse should end
        if (_encoders[i].ccwPulseEnd > 0 && currentTime >= _encoders[i].ccwPulseEnd) {
            *(_encoders[i].fieldCCW) = 0;
            _encoders[i].ccwPulseEnd = 0;
        }

        // Read push button (immediate, not pulsed)
        bool buttonPressed = !digitalRead(_encoders[i].pinSW); // Active LOW
        *(_encoders[i].fieldSW) = buttonPressed ? 1 : 0;
    }
}

void SwitchInput::read3PositionSwitches() {
    for (int i = 0; i < _threePosSwitchCount; i++) {
        bool gpio1Low = digitalRead(_threePosSwitches[i].gpio1) == LOW;
        bool gpio2Low = digitalRead(_threePosSwitches[i].gpio2) == LOW;

        // Position 1: GPIO1 LOW (active)
        *(_threePosSwitches[i].fieldPos1) = gpio1Low ? 1 : 0;

        // Position 3: GPIO2 LOW (active)
        *(_threePosSwitches[i].fieldPos3) = gpio2Low ? 1 : 0;

        // Middle position: both GPIOs HIGH (neither active)
        *(_threePosSwitches[i].fieldMiddle) = (!gpio1Low && !gpio2Low) ? 1 : 0;
    }
}

void SwitchInput::readMomentaryButtons() {
    unsigned long currentTime = millis();

    for (int i = 0; i < _momentaryButtonCount; i++) {
        bool pinState = digitalRead(_momentaryButtons[i].gpio);
        bool isActive = (_momentaryButtons[i].activeLow) ? (pinState == LOW) : (pinState == HIGH);

        // Simple debouncing: only change state if enough time has passed
        if (isActive != _momentaryButtons[i].lastState) {
            if (currentTime - _momentaryButtons[i].lastChangeTime >= _buttonDebounceMs) {
                _momentaryButtons[i].lastState = isActive;
                _momentaryButtons[i].lastChangeTime = currentTime;

                // Write directly to DBC struct field
                *(_momentaryButtons[i].field) = isActive ? 1 : 0;
            }
        }
    }
}

bool SwitchInput::hasChanged() {
    // Pack current state via DBC-generated function (implemented by derived class)
    uint8_t currentPackedMessage[16];
    int packedBytes = packMessage(currentPackedMessage, sizeof(currentPackedMessage));

    if (packedBytes <= 0) {
        return false;  // Pack failed
    }

    // First time initialization
    if (!_hasInitialState) {
        memcpy(_prevPackedMessage, currentPackedMessage, _messageLength);
        _hasInitialState = true;
        return true;  // Send initial state
    }

    // Compare packed messages
    for (int i = 0; i < _messageLength; i++) {
        if (currentPackedMessage[i] != _prevPackedMessage[i]) {
            return true;
        }
    }

    return false;
}

void SwitchInput::sendToCANBus() {
    // Pack message using DBC-generated code (panel-specific implementation)
    uint8_t dbcBuffer[16];
    int packedBytes = packMessage(dbcBuffer, sizeof(dbcBuffer));

    if (packedBytes <= 0) {
        PanelConfig::telnetPrintln("✗ DBC pack failed - returned: " + String(packedBytes));
        return;
    }

    // Send DBC-encoded CAN frame
    if (PanelConfig::sendTWAI(_canAddress, dbcBuffer, packedBytes)) {
        PanelConfig::telnetPrintln("✓ Sent to CAN 0x" + String(_canAddress, HEX) + " (" + String(packedBytes) + " bytes, DBC-encoded)");
    } else {
        PanelConfig::telnetPrintln("✗ CAN send failed");
    }

    // Update previous state
    memcpy(_prevPackedMessage, dbcBuffer, _messageLength);
}
