# Viper Pit CAN Bus

A system for integrating Falcon BMS flight data (DCS is planned, not yet implemented) with physical F-16 Viper cockpit hardware via CAN bus and ESP32 microcontrollers

## Overview

This project provides bidirectional integration between flight simulators and physical cockpit hardware:

### Key Features

- **DBC-driven architecture** - CAN messages defined once in `viper-pit-canbus.dbc`, code auto-generated
- **Simulator data to Physical cockpit lights & guages** Simulator data is send to physical lights and gauges in Physical cockpit
- **Physical Cockpit Switches to Simulator joystick buttons** Physical Cockpit panel switch positions are mapped to one of 4 joysticks each providing 128 joystick buttons
- **Robust CAN bus architecture** All communication between panels and simulator is over a 2 wire CAN bus
- **Wifi connected Panels** ESP32s are wifi connected for OTA firmware updates and debugging
- **Type-safe message handling** - DBC-generated structs with pack/unpack functions for all panels

**📊 BMS Data Flow:** `Simulator (BMS; DCS planned)` → `Python Viper-Collector` → `USB Serial` → `ESP32 Master` → `CAN Bus` → `Console Panels`
  - The Python viper-collector reads data from the sim and formats the data for the can bus
  - The collector sends the indicator data via usb serial as a json structure to the esp32 master, which then puts the data on the can bus with no post processing. The master is a simple proxy
  - Each panel/guage listens on the CAN bus for data that it cares about (by address) and drives the steppers/lights etc in that panel accordingly. 
  - This is an open loop system where the collector and master just broadcast indicator data from the sim and the panels recieve it and react. The collector runs at 10 Hz and sends changes immediately while re-sending all data every 5 seconds. 
  - The master runs this process on Core 1

**🎮 Switch Integration:** `Console Panel Switches` → `CAN Bus` → `ESP32 Master` → `I2C Bus` → `Raspberry Pi Pico` → `USB HID Joystick Emulation` → `Windows` → `BMS or DCS via joystick mapping`
  - The ESP32 in each panel polls each GPIO pin for switch positions and pushes switch position data to the can bus. Generally a switch panel uses a single CAN address (with 64 bits) to hold all switch position. All switch positions from the panel are sent immediately when any button switch position changes and periodically to keep things in sync
  - The Master listens for all switch position data and maps each switch position to one of 4 Pi Pico joystics each with 128 buttons. 
  - The master sends button presses are sent to the correct Pico over an I2C mux. The picos must respond with an ACK that the button press has been recieved else the master will re-try. The picos will hold a button pressed until they get a signal that the button state has changed 
  - The Picos are connected to the computer via USB. 
  - Switch positions are the lowest CAN addresses which are the highest priority on the bus. The keeps our rotary encoder response snappy!
  - The master runs this process on Core 2

![architecture](docs/architecture.drawio.png)
[docs/architecture.drawio](docs/architecture.drawio)

## Quick Start

### Software Prerequisites

- **uv**: <https://docs.astral.sh/uv/> - to manage python and dependencies including:
  - Python 3.11+ - for the collector script and to run PlatformIO (can be installed with uv)
  - PlatformIO CLI - to build and flash the ESP32 and Pico devices (installed with uv)

### Setup

```bash
# Install Python dependencies
uv sync
# Update your env variables
cp .env.example .env
vi .env

# Build and deploy firmware
uv run pio run -e master -t upload        # Build and upload the ESP32-S3 master fimrware
uv run pio run -e cnsl-rt-snsr-hud -t upload   # Build and upload one of the panel firmwares
uv run pio run -e pico-i2c-joystick # Build pico firmware (requires copy of firmware to pico via storage) 
uv run deploy_ota.py                       # OTA updates to all ESP32 boards
```

### Run the Collector

```bash
# Start BMS data collector
uv run viper-collector
```

You can get help for cli options with `-h`
```text
$ uv run viper-collector -h
usage: viper-collector [-h] [-p PORT] [-b BAUD] [-s {bms,dcs}] [-d ADDR]

Viper Pit Data Collector - CAN Bus Integration

options:
  -h, --help            show this help message and exit
  -p PORT, --port PORT  Serial port for ESP32 master (default: COM17)
  -b BAUD, --baud BAUD  Baud rate (default: 115200)
  -s {bms,dcs}, --sim {bms,dcs}
                        Flight simulator: bms (Falcon BMS); dcs is not yet implemented (default: bms)
  -d ADDR, --debug-filter ADDR
                        Filter debug output to single CAN address (e.g., 0x100, 0x415)
```

## Hardware Requirements

### Core System

- Collector: Software that runs on the sim to collect simulator information (gauge position, light status) and send to the Master over USB/Serial
- Master (one per system)
  - **(1) ESP32-S3**: Master Microcontroller
    - receives serial data from collector & sends to CAN bus
    - recieves switch positions over CAN and send to correct Pico joystick)
  - **SN65HVD230**: CAN transceivers for connecting master ESP32 to the can bus
  - **(4) Raspberry Pi Pico** boards for joystick interfaces (optional). Provides 128 buttons each
  - **TCA9548A I2C multiplexer** for connecting the 4 Picos to an ESP32 master on a single i2c bus
  - **Buck Converter**: 12V > 5V step down buck converter for powering ESP32 (picos are powered over USB)
- Panels (one per panel / guage)
  - **ESP32-S3**: Panel Microcontroller
    - receive CAN data and drive lights / guage on panel
    - read switches positions and broadcas on can bus
  - **SN65HVD230**: CAN transceivers for each panel to the can bus
  - **Switches**: Toggles, encoders, rotary switches as required for panel
  - **Indicators**: individual LEDs or WS2812B individually addressable LEDs as required for panel
  - **Gauges**: VID29-05 single shaft stepper for single needle gauges or BKA30D-R5C for dual needle gauges
  - **Displays**: OLED displays for digital readouts as required
  - **Backlighting**: 5v, 2.7mm green LED strip embedded in light panels for back-lighting
  - **Buck Converter**: 12V > 5V step down buck converter for powering ESP32 & LED backlights
- **Power Distribution**:
  - Power supply that can provide 12V and ~5A of power (i.e Computer Power Supply)
  - Power distribution of 12V and GND into each panel (suggest 18 guage Wire to carry 5 amps 20+ feet)
- **CAN Bus**:
  - Physical wiring (CAN-H, CAN-L, GND) - CAN bus requires 120 ohn impedance twisted pair. Suggest RS485 Shielded Twisted Pair
- **WiFi Network**: For OTA firmware updates and diagnostics

## Resources

### Physical Hardware

### Button Presses from Panel to Joystick (DBC-Driven)
- [viper-pit-canbus.dbc](viper-pit-canbus.dbc) - **Single source of truth** for all CAN messages, signals, and bit positions
- [lib/CANMessages/viper.h](lib/CANMessages/viper.h) - Auto-generated C structs and pack/unpack functions from DBC file
- [lib/CANMessages/viper_helpers.h](lib/CANMessages/viper_helpers.h) - `VIPER_FIELD()` macro for IntelliSense-friendly field pointers
- [scripts/generate_can_code.py](scripts/generate_can_code.py) - Script to regenerate C code from DBC (uses cantools)
- [lib/CANAddresses.h](lib/CANAddresses.h) - Legacy CAN address allocation reference (being phased out in favor of DBC)
- [include/SwitchRouting.h](include/SwitchRouting.h) - Maps CAN addresses to Pico joystick button ranges
- [scripts/validate_switch_routing.py](scripts/validate_switch_routing.py) - Validates routing config against DBC (run `make validate-routing`)

### Indicator / Gauge Data from Sim to Panels
- `FlightData.h` - Falcon BMS shared memory structure. Not included here; it comes with Falcon BMS. Copy it to `lib/` to run the header cross-check test
- [collector/bms_flight_data.py](collector/bms_flight_data.py) - Python ctypes implementation of FlightData.h
- [collector/models/](collector/models/) - DBC-driven encoder classes that extract simulator data
  - [base.py](collector/models/base.py) - `CANEncoder` base class with DBC integration
  - [collection.py](collector/models/collection.py) - `CANEncoderCollection` instantiates all encoders
  - Individual encoders (e.g., `caution_panel.py`, `fuel_totalizer.py`) extract signals for DBC messages

**Note:** Python encoders and panel firmware both reference the same DBC file, ensuring protocol consistency


## Adding New Panels

### Quick Summary: Adding a Switch Panel (3 Steps!)

The DBC-driven architecture makes adding panels simple:

1. **Update DBC File** - Define panel message and signals in `viper-pit-canbus.dbc`, then run `uv run python scripts/generate_can_code.py`
2. **Create Panel Firmware** - Single ~100 line .cpp file mapping GPIO pins to DBC signals using `VIPER_FIELD()` macro (use `esp-mapper` for GPIO discovery if needed)
3. **Update Switch Routing** - Add one line to `include/SwitchRouting.h`, then run `make validate-routing` to verify

See [CLAUDE.md Expansion Guide](CLAUDE.md#expansion-guide) for detailed step-by-step instructions.

**Key Benefits:**
- ✅ ~100 lines per panel (no separate header files)
- ✅ Full IntelliSense support (autocomplete for signal names)
- ✅ Type-safe (compiler catches typos)
- ✅ Automatic validation (`make validate-routing` catches mismatches)

#### Panel Naming Convention

Format: `cnsl_[side]_[panel1]_[panel2]`

- **side**: `rt` (right) or `lt` (left)
- **panels**: Functional abbreviations (e.g., `light_air`, `snsr_hud`, `ky58_oxy`)

Examples: `cnsl_rt_light_air`, `cnsl_rt_snsr_hud`, `cnsl_rt_ice_avionics`

---

For detailed step-by-step instructions with code examples, see the [CLAUDE.md Expansion Guide](CLAUDE.md#expansion-guide).

### For New Indicator/Gauge Panels

**1. Define DBC Message**
- Edit `viper-pit-canbus.dbc` and define message with signals
- Example:
```
BO_ 22 CNSL_RT_MY_PANEL: 3 Vector__XXX
 SG_ my_switch_on : 0|1@1+ (1,0) [0|1] "" Vector__XXX
 SG_ my_encoder_cw : 1|1@1+ (1,0) [0|1] "" Vector__XXX
 SG_ my_encoder_ccw : 2|1@1+ (1,0) [0|1] "" Vector__XXX
```
- Run: `uv run python scripts/generate_can_code.py` to regenerate C code

**2. GPIO Discovery** (using esp_mapper)
```bash
# Flash GPIO discovery tool to panel ESP32
uv run pio run -e esp-mapper -t upload -p COM20
uv run pio device monitor -e esp-mapper -p COM20

# Physically actuate each switch/encoder and document GPIO pins
# Example output: "GPIO14 - ON", "GPIO15 - OFF"
```

**3. Create Panel Firmware** (`src/[panel_name].cpp` - single file, ~100 lines)
```cpp
#include <Arduino.h>
#include "PanelConfig.h"
#include "SwitchInput.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"
#include "../lib/CANMessages/viper_helpers.h"

#define DEVICE_NAME "viper-cnsl-rt-my-panel"

class MyPanelSwitchInput : public SwitchInput {
private:
    viper_cnsl_rt_my_panel_t _msg;

public:
    MyPanelSwitchInput()
        : SwitchInput(VIPER_CNSL_RT_MY_PANEL_FRAME_ID, VIPER_CNSL_RT_MY_PANEL_LENGTH) {
        viper_cnsl_rt_my_panel_init(&_msg);
    }

    void setupHardware() {
        // Map GPIO pins to DBC fields (full IntelliSense!)
        addSwitch(14, VIPER_FIELD(_msg, my_switch_on), true);
        addEncoder(7, 16, 15,
                   VIPER_FIELD(_msg, my_encoder_cw),
                   VIPER_FIELD(_msg, my_encoder_ccw),
                   VIPER_FIELD(_msg, my_encoder_sw));
    }

    int packMessage(uint8_t* buffer, size_t maxLength) override {
        int result = viper_cnsl_rt_my_panel_pack(buffer, &_msg, maxLength);
        return (result == 0) ? VIPER_CNSL_RT_MY_PANEL_LENGTH : -1;
    }
};

MyPanelSwitchInput switches;
IndicatorReceiver indicators(true);

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println(DEVICE_NAME " Starting...");

    PanelConfig::setupWiFi(DEVICE_NAME);
    PanelConfig::setupOTA(DEVICE_NAME);
    PanelConfig::setupTelnet(23);
    PanelConfig::setupTWAI();
    PanelConfig::setupBacklight();
    switches.setupHardware();
    switches.begin();
    indicators.begin();
    PanelConfig::printStatus(DEVICE_NAME, "My Panel Description",
                             VIPER_CNSL_RT_MY_PANEL_FRAME_ID, "CNSL_RT_MY_PANEL",
                             VIPER_CNSL_RT_MY_PANEL_LENGTH);
}

void loop() {
    PanelConfig::handleOTA();
    PanelConfig::handleTelnet();
    switches.update();
    delay(1);
}
```

**4. Configure PlatformIO**
```ini
[env:cnsl-rt-my-panel]
extends = esp32_base, esp32_wifi_flags
board = esp32-s3-devkitc-1
upload_port = COM20
build_src_filter = +<cnsl_rt_my_panel.cpp>
build_flags =
    ${esp32_wifi_flags.build_flags}
    -DDEVICE_NAME=\"viper-cnsl-rt-my-panel\"
lib_deps =
    ${esp32_base.lib_deps}
    paulstoffregen/Encoder@^1.4.4  # If using encoders

[env:cnsl-rt-my-panel-ota]
extends = env:cnsl-rt-my-panel
upload_protocol = espota
upload_port = viper-cnsl-rt-my-panel.local
upload_flags = --auth=${sysenv.OTA_PASSWORD}
```

**5. Update Switch Routing**
- Edit `include/SwitchRouting.h` to map CAN address to Pico joystick buttons
- Add entry to `SWITCH_MAPPINGS` array with panel address, bit range, target Pico, button offset

**6. Deploy**
```bash
# Initial panel upload (USB)
uv run pio run -e cnsl-rt-my-panel -t upload

# CRITICAL: Flash master firmware (switch routing changes require master reflash)
uv run pio run -e master-ota -t upload

# Add panel to deploy_ota.py BMS_BOARDS list for future OTA updates
uv run deploy_ota.py -s -y
```

**7. Verify**
```bash
# Test switch data flow:
# 1. Panel telnet: telnet viper-cnsl-rt-my-panel.local (check CAN transmission)
# 2. Master telnet: telnet viper-master.local (check routing messages)
# 3. Windows joystick test (joy.cpl or https://www.planetpointy.co.uk/joystick-test-application/)
```

**DBC Architecture Benefits:**
- ~100 lines of code per panel (vs 166+ lines in old architecture)
- No separate _map.h files needed
- Full IntelliSense support catches typos at compile time
- DBC file serves as documentation and single source of truth
- Changes to DBC automatically propagate via compiler errors

### For New Indicators

2. See/Update [lib/CANAddresses.h](lib/CANAddresses.h) to determine the can address that will be used for indicators on panel
1. Review `FlightData.h` from Falcon BMS and/or [collector/bms_flight_data.py](collector/bms_flight_data.py) to see what data is available for driving panel
3. Create a collector model for the new panel [collector/models/<panel_name>.py](collector/models/) that defines the can bus data structure for the sim data
6. Create/Update include/<panel_name>_map.cpp with code to read CAN data from bus and activate indicators on using the same structure as is sent above
6. Create src/<panel_name>.cpp with code to read CAN data from bus and activate indicators

**Note** you can `caution_pnl_led_mapper.cpp` firmware if you are using individually addressable LEDs in panel and need to figure out which led number is driving a specific indication on panel

### Fuel Totalizer Calibration

The fuel totalizer requires one-time calibration to map stepper positions to gauge markings.
For initial calibration or recalibration, see: **[Fuel Totalizer Calibration Guide](docs/fuel_totalizer_calibration.md)**

### ESP32 Master > Pico Joysticks

**Wiring Configuration:**
```
ESP32-S3 Master (GPIO13/14)
         │
    TCA9548A (0x70)
    A0-A2 → GND/floating
         │
    ┌────┴────┬─────────┬─────────┐
    │         │         │         │
  SD0/SC0  SD1/SC1  SD2/SC2  SD3/SC3
    │         │         │         │
  Pico 1   Pico 2   Pico 3   Pico 4
  GP4/5    GP4/5    GP4/5    GP4/5
  (0x10)   (0x10)   (0x10)   (0x10)
```

**Steps:**
1. Wire Pico GP4 (SDA) and GP5 (SCL) to TCA9548A channel (SD0/SC0, SD1/SC1, etc.)
2. Connect common GND between ESP32, TCA9548A, and all Picos
3. Flash `pico_i2c_joystick` firmware to new Pico
4. Each Pico provides 128 additional joystick buttons
5. Up to 8 Picos supported with TCA9548A (currently configured for 4)

## CAN Bus Address Allocation

**All CAN addresses are defined in [lib/CANAddresses.h](lib/CANAddresses.h) - the single source of truth.**

This file contains the complete address map with detailed documentation. Key concepts:

### Address Space Organization

The CAN bus uses prioritized address ranges (lower addresses = higher priority). See [lib/CANAddresses.h](lib/CANAddresses.h) for the difinitive source of CAN addresses

- `0x001-0x0FF`: Switches (panels → master)
- `0x100-0x3FF`: LED indicators (master → panels)
- `0x400-0x4FF`: Analog gauges (master → panels)
- `0x500-0x5FF`: Engine parameters (master → panels)
- `0x600-0x6FF`: Display data (master → panels)
- `0x700-0x7FF`: System configuration (master → panels)

### Naming Convention

Constants follow a naming prefix system for clarity:

- `CAN_SW_*` - Switch data (e.g., `CAN_SW_CNSL_RT_LIGHT_AIR`)
- `CAN_IND_*` - LED indicators (e.g., `CAN_IND_CAUTION_PANEL`)
- `CAN_GA_*` - Analog gauges (e.g., `CAN_GA_CNSL_RT_FUEL_QTY`)
- `CAN_DISP_*` - Display data (e.g., `CAN_DISP_DED_LINE1`)
- `CAN_SYS_*` - System config (e.g., `CAN_SYS_LIGHTING`)

**Example usage:**

```cpp
// Panel header references centralized address
#define PANEL_CAN_ADDR CAN_SW_CNSL_RT_LIGHT_AIR  // 0x012

// Firmware uses the constant
BMSConfig::sendTWAI(CAN_GA_CNSL_RT_FUEL_QTY, data, 6);
```

For complete address listings and detailed documentation, see [lib/CANAddresses.h](lib/CANAddresses.h).

## License

MIT. `lib/CANMessages/viper.c` and `viper.h` are generated by cantools, © 2018-2019 Erik Moqvist, also MIT.
