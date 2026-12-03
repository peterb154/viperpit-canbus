# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

This is a complete F-16 Viper cockpit integration system that reads Falcon BMS shared memory and distributes data over CAN bus to ESP32-based cockpit panels. The system provides real-time flight data, cockpit indicators, and avionics information to physical cockpit hardware via a robust CAN bus architecture.

## Development Commands

### BMS Data Collection
- `uv run collector/main.py -p COM4` - Run the BMS data collector
  - The `-p` default is stale; check `uv run pio device list` for the master's
    current port. Without a valid port it retries forever, printing nothing
    useful - it does not error out.
  - Must run in an INTERACTIVE session. BMS shared memory is namespaced per
    Windows session, so a service, scheduled task, or agent shell in session 0
    can never attach - it sits in the retry loop looking healthy.

### Simulator (no BMS required)
- `uv run collector/simulator.py --list` - show scenarios
- `uv run collector/simulator.py -p COM4 -s all` - exercise every panel
- `uv run collector/simulator.py -p COM4 -s sweep --loop` - continuous gauge
  sweep, for calibrating or checking a needle
- `uv run collector/simulator.py -p None -s all` - dry run, no serial

Drives the real encoders and DBC, so the whole path below BMS is exercised:
`simulator -> encoders -> DBC -> serial -> master -> CAN -> panels`.

### ESP32/PlatformIO Development
- `uv run pio run -e master -t upload` - Build master firmware (USB upload)
- `uv run pio run -e master-ota -t upload` - Build and upload master via WiFi OTA
- `uv run pio run -e cnsl-rt-fwd -t upload` - Build console panel firmware (USB upload)
- `uv run pio run -e cnsl-rt-fwd-ota -t upload` - Build and upload console panel via WiFi OTA
- `uv run pio run -e fuel-totalizer -t upload` - Build and upload fuel totalizer firmware (USB, COM26)
- `uv run pio run -e fuel-totalizer-ota -t upload` - Build and upload fuel totalizer via WiFi OTA
- `uv run deploy_ota.py` - Deploy firmware to all boards via OTA (parallel)
- `uv run deploy_ota.py -s` - Deploy firmware to all boards sequentially

### Panel GPIO Mapping (for new panels)
- `uv run pio run -e esp-mapper -t upload -p COM20` - Flash GPIO discovery tool to panel ESP32
- `uv run pio device monitor -e esp-mapper -p COM20` - Monitor GPIO changes while testing switches

### Master Caution Panel Development
- `uv run pio run -e cnsl-rt-caution -t upload` - Flash caution panel firmware (USB upload, COM25)
- `uv run pio run -e cnsl-rt-caution-ota -t upload` - Upload caution panel firmware via OTA
- `winpty telnet viper-cnsl-rt-caution.local` - Monitor panel status and CAN messages (Windows Git Bash)
- `telnet viper-cnsl-rt-caution.local` - Monitor panel status (Linux/Mac/PowerShell)

### Fuel Totalizer Development
- `uv run pio run -e fuel-totalizer -t upload` - Flash fuel totalizer firmware (USB upload, COM26)
- `uv run pio run -e fuel-totalizer-ota -t upload` - Upload fuel totalizer firmware via OTA
- `winpty telnet viper-fuel-totalizer.local` - Monitor gauge status (Windows Git Bash)
- `telnet viper-fuel-totalizer.local` - Monitor gauge status (Linux/Mac/PowerShell)
- **Calibration Guide**: See [docs/fuel_totalizer_calibration.md](docs/fuel_totalizer_calibration.md) for step-by-step calibration procedure

### PFL Display Development
- `uv run pio run -e pfl -t upload` - Flash PFL display firmware (USB upload, COM28)
- `uv run pio run -e pfl-ota -t upload` - Upload PFL display firmware via OTA
- `uv run pio run -e pfl-test -t upload` - Flash diagnostic test firmware (tests display/SPI)
- `winpty telnet viper-pfl.local` - Monitor display status (Windows Git Bash)
- `telnet viper-pfl.local` - Monitor display status (Linux/Mac/PowerShell)
- Commands: 't' = test pattern, 's' = show PFL status

### Raspberry Pi Pico Development
**First-time flash or mass storage mode (RPI-RP2 drive appears):**
1. `uv run pio run -e pico-i2c-joystick` - Build firmware (creates .pio/build/pico-i2c-joystick/firmware.uf2)
2. Connect Pico while holding BOOTSEL button (or reconnect if already showing as RPI-RP2 drive)
3. `cp .pio/build/pico-i2c-joystick/firmware.uf2 /e/` - Copy to Pico drive (adjust drive letter as needed)
4. Pico will auto-reboot and appear as USB HID joystick
5. Repeat steps 2-4 for each Pico board

**Subsequent uploads (if serial bootloader is installed):**
- `uv run pio run -e pico-i2c-joystick -t upload` - Build and upload via serial (COM16)

### Package Management
- `uv sync` - Install dependencies from pyproject.toml
- `uv add <package>` - Add new dependencies

### Testing
- `make test` - Run all tests
- `make test-unit` - Run only unit tests (no external dependencies)
- `make test-integration` - Run only integration tests (may require BMS/hardware)
- `make test-verbose` - Run tests with verbose output
- Direct pytest commands:
  - `uv run pytest` - Run all tests
  - `uv run pytest -m unit` - Run unit tests only
  - `uv run pytest -m integration` - Run integration tests only
  - `uv run pytest -k test_fuel` - Run tests matching pattern
  - `uv run pytest -vv` - Very verbose output

### Code Quality
- `make lint` - Run ruff linting (check only, no changes)
- `make lint-fix` - Run ruff with auto-fix
- `make format` - Format code with ruff
- `make check` - Run both linting and tests (CI check)
- `make validate-routing` - Validate switch routing configuration against DBC file
- Direct ruff commands:
  - `uv run ruff check collector/` - Check linting
  - `uv run ruff check collector/ --fix` - Auto-fix issues
  - `uv run ruff format collector/` - Format code

### Switch Routing Validation
- `make validate-routing` or `uv run python scripts/validate_switch_routing.py`
- Validates [include/SwitchRouting.h](include/SwitchRouting.h) against [viper-pit-canbus.dbc](viper-pit-canbus.dbc)
- Checks:
  - Bit counts match DBC signal counts
  - CAN addresses exist in DBC
  - No overlapping button assignments on same Pico
  - Button numbers within valid range (0-127)
  - Pico numbers valid (1-4)
- Run this after:
  - Adding new switch panels to DBC
  - Modifying SwitchRouting.h
  - Changing panel signal definitions
- Required before flashing master firmware with routing changes

### Python Environment
- Python 3.11+ required (specified in pyproject.toml)
- Uses uv as the package manager and virtual environment tool
- PlatformIO CLI required for ESP32 development



## System Architecture

### Architecture Diagram
![System Architecture](docs/architecture.drawio.png)

*Complete system diagram showing all components, data flows, and hardware connections. Edit with [Draw.io](docs/architecture.drawio)*

### Overall Data Flow
```
Falcon BMS → Python Collector → USB Serial → ESP32 Master → CAN Bus → Console Panels
                                                     ↓
                                               I2C Bus → Raspberry Pi Pico → USB HID Joystick
```

**Switch Integration Flow:**
```
Console Panel Switches → CAN Bus → ESP32 Master → I2C Bus → Pico Joystick → Windows/DCS
```

### Core Components

#### BMS Interface Layer
**FlightData.h** (comes with Falcon BMS, not in this repo): C++ header defining shared memory layout:
- `FlightData` class with flight parameters, navigation data, cockpit lights
- `OSBData` class for MFD button labels  
- `FlightData2` class with extended telemetry data
- Multiple enums (LightBits, LightBits2, LightBits3, etc.) with official BMS bit definitions
- Complete documentation on data versioning and compatibility

**collector/bms_flight_data.py**: Low-level BMS shared memory interface:
- `BmsFlightData` and `BmsFlightData2` ctypes structures matching BMS C++ headers
- `BmsFlightDataView` - context manager for safe shared memory access
- Extends `SimulatorData` for type-safe encoder dispatch
- Fields accessible directly via `__getattr__` (e.g., `bms_data.fwd`, `bms_data.lightBits`)

#### Python Collector Architecture (DBC-Driven Pattern)

The Python collector uses a DBC-driven architecture where the DBC file is the single source of truth for all CAN encoding:

**Pattern Overview:**
1. **DBC file** (`viper-pit-canbus.dbc`) defines:
   - CAN addresses (frame IDs)
   - Signal definitions (names, bit positions, ranges, types)
   - Message formats (byte order, scaling, cycle times)
2. **Encoders instantiated ONCE** at startup (cached DBC lookups for performance)
3. **Each loop iteration**: Encoders extract signals from BMS, cantools library encodes to CAN frames
4. **Change detection**: Only modified CAN messages sent immediately + periodic SYNC broadcast

**Key Classes:**
- `CANEncoder` (base class in `collector/models/base.py`): Handles DBC loading, encoding, change detection
- `CANEncoderCollection` (`collector/models/collection.py`): Instantiates all encoders, provides unified interface
- Individual encoders (in `collector/models/`): Focus only on extracting signals from simulator data

**Example: Creating a new encoder**
```python
# models/airspeed_indicator.py
from .base import CANEncoder
from .simulator_data import SimulatorData

class AirspeedEncoder(CANEncoder):
    DBC_MESSAGE_NAME = "AIRSPEED"  # Must match message name in DBC file

    def extract_signals(self, sim_data: SimulatorData) -> dict:
        from collector.bms_flight_data import BmsFlightDataView

        if isinstance(sim_data, BmsFlightDataView):
            return {
                "IndicatedAirspeed": int(sim_data.kias),
                "TrueAirspeed": int(sim_data.vt * 0.592484),  # ft/s to knots
                "Mach": round(sim_data.mach, 2),
            }
        else:
            raise NotImplementedError("DCS support not yet implemented")

# Then add AirspeedEncoder to ENCODER_CLASSES list in collection.py - done!
```

**Benefits:**
- **No hardcoded addresses** in Python code (all from DBC)
- **Automatic validation** via cantools library
- **Single instance pattern** - encoders reused across iterations
- **Clean separation** - encoders only extract data, DBC handles encoding
- **ESP32 master is a stupid proxy** - forwards ALL data to CAN bus without special logic

#### Simulator Abstraction (SimulatorData)

Encoders consume `SimulatorData` (collector/models/simulator_data.py), a
semantic interface in engineering units - `epu_fuel_pct`, `hyd_pressure_a_psi`,
`caution_lights` as a set of NAMES. They never see BMS struct fields.

**Adding a simulator is one adapter, not seven encoder branches.** Everything
below the DBC - CAN frames, master, panels, gauge calibration - is already
simulator-agnostic; this makes the collector agnostic too.

    BMS shared memory --> BmsFlightDataView --.
                                              |--> SimulatorData --> encoders
    DCS-BIOS UDP export --> DcsData (future) -'         |
                                                       DBC -> CAN -> panels

Two rules for anything added to the interface:

1. **Engineering units, never needle positions.** Each panel owns its own face
   calibration. DCS exports most cockpit values as 0.0-1.0 arguments;
   converting those to real units is the adapter's job, not the panel's.
2. **Simulator quirks stay behind the interface.** BMS scales fuel by 10 on
   some fields and not others, and packs caution lights into three bitfields
   (collector/bms_caution_map.py). None of that is visible to an encoder.

Guarded by collector/tests/test_simulator_interface.py, which fails if an
encoder imports a BMS type or reads a BMS field name.

**For DCS**, use DCS-BIOS as an external process and read its UDP export
(multicast 239.255.50.10:5010). Do NOT use its serial bridge - that would put
DCS-BIOS's binary protocol into the master, which must stay sim-agnostic.
DCS-BIOS is GPL-3.0, so read its stream rather than copying its Lua modules.
Set SO_REUSEADDR or Windows blocks other listeners on the same stream.

#### CAN Bus Layer
**viper-pit-canbus.dbc**: DBC file is the **single source of truth** for all CAN configuration

The DBC file defines all CAN messages, addresses, signals, and data types. Code is generated from this file using `cantools`.

**Generated Files:**
- `lib/CANMessages/viper.h` - Frame IDs, struct definitions, pack/unpack functions
- `lib/CANMessages/viper.c` - Implementation of pack/unpack functions
- Generated via: `uv run python scripts/generate_can_code.py`

**Address Space Organization** (see viper-pit-canbus.dbc for complete listings):
- `0x001-0x0FF`: Switches - 16 bytes each (128 bits per panel)
  - Right console: 0x010-0x01A
  - Left console: 0x020-0x032
  - Instrument panel: 0x040-0x04E
- `0x100-0x3FF`: LED indicators (caution panel, warning lights)
- `0x400-0x4FF`: Analog gauges (fuel, airspeed, altitude, etc.)
- `0x500-0x5FF`: Engine parameters
- `0x600-0x6FF`: Display data (DED, PFL)
- `0x700-0x7FF`: System configuration (LIGHTING message for backlights)

**Example DBC Usage:**
```cpp
// Use DBC-generated constants and functions
if (message.identifier == VIPER_FUEL_QTY_FRAME_ID) {
    viper_fuel_qty_t fuelMsg;
    viper_fuel_qty_init(&fuelMsg);

    if (viper_fuel_qty_unpack(&fuelMsg, message.data, message.data_length_code) == 0) {
        // Type-safe field access
        int fuelFwd = fuelMsg.fuel_fwd;
        int fuelAft = fuelMsg.fuel_aft;
    }
}
```

#### ESP32 Hardware Layer
**lib/PanelConfig/**: Shared library for all ESP32 boards:
- WiFi connectivity with mDNS hostnames (*.local)
- OTA firmware update capability
- TWAI (CAN) interface setup (GPIO1=RX, GPIO2=TX - PCB hardwired)
- Telnet debug console
- Common error handling

**src/master.cpp**: Main data master (ESP32-S3) - **Dual-Role Architecture**:
- **Role A (FreeRTOS Task)**: Serial → CAN Bus Proxy (Dumb Proxy Pattern)
  - Receives JSON with hex-encoded CAN frames from Python collector
  - Collector uses `cantools` library to encode data per DBC specification
  - Master simply parses hex strings → bytes and forwards to CAN bus
  - No encoding logic, no type detection, no special handling
  - Example: `{"0x415": "cf07fd0a7017"}` → CAN frame at 0x415 with bytes [0xCF, 0x07, ...]
- **Role B (FreeRTOS Task)**: CAN Bus → I2C Router
  - Receives switch data from console panels via CAN bus
  - Routes to appropriate Pico joystick using SwitchRouting.h mapping
  - I2C master with TCA9548A multiplexer (supports 4 Pico boards)
  - Handles ACK protocol and retries
- Both tasks run independently on Core 1 (Core 0 reserved for WiFi)
- Real-time status via telnet console

**src/cnsl_rt_caution.cpp**: Caution panel LED controller (ESP32-S3) - DBC-driven:
- Uses IndicatorReceiver for unified CAN message handling
- Receives CAUTION_PANEL message (`VIPER_CAUTION_PANEL_FRAME_ID`) - 32-bit bitfield
- Receives CNSL_RT_LIGHTING message (`VIPER_CNSL_RT_LIGHTING_FRAME_ID`) for LED brightness
- Automatic panel backlight handling via IndicatorReceiver
- Controls 159 WS2812B LEDs (GPIO14) arranged as 32 caution light positions
- Supports TEST MODE (bit 31) to light all positions including blanks
- Real-time telnet monitoring of light states and CAN messages

**src/fuel_totalizer.cpp**: Fuel totalizer gauge controller (ESP32-S3) - DBC-driven:
- Uses IndicatorReceiver for unified CAN message handling
- Receives FUEL_QTY message (`VIPER_FUEL_QTY_FRAME_ID`) with fuel_fwd, fuel_aft, fuel_total signals
- Automatic panel backlight handling via IndicatorReceiver
- Controls 1x BKA30D-R5C (VID28-05) dual-shaft stepper (GPIO35-42) - 1080 steps/360°, no internal stops; a pin in the face is the stop
- Drives 0.91" SSD1306 OLED display (GPIO4/5 I2C) with right-justified fuel total
- Hardware stop-based homing for absolute position reference
- Calibrated range: 0-4100 lbs per tank (ZERO_OFFSET_STEPS=92, FULL_SCALE_OFFSET_STEPS=800)
- Manual control mode (w/s/a/d keys) for testing and calibration
- See [docs/fuel_totalizer_calibration.md](docs/fuel_totalizer_calibration.md) for calibration procedure

**src/pfl.cpp**: PFL (Pilot Fault List) display controller (ESP32-S3) - DBC-driven:
- Uses IndicatorReceiver for unified CAN message handling
- Receives 20 PFL text messages (`VIPER_PFL_LINE1_TEXT1_FRAME_ID` through `VIPER_PFL_LINE5_TEXT4_FRAME_ID`)
- Automatic panel backlight handling via IndicatorReceiver
- Drives 2.8" SSD1322 OLED display (256×64 grayscale, software SPI on GPIO35-39)
- Displays BMS fault messages (24 characters × 5 lines) in real-time
- 150ms debounce delay to batch progressive CAN updates (collector sends changes immediately)
- First-message immediate clear strategy (removes test pattern instantly on CAN data arrival)
- Font: u8g2_font_9x15_m_symbols with 12px line spacing (rows at Y=12,24,36,48,60)
- IndicatorReceiver with tasking disabled (requires manual `processMessages()` polling)
- Telnet commands: 't' = test pattern, 's' = display status

**src/pico_i2c_joystick.cpp**: Raspberry Pi Pico joystick interface:
- I2C slave device receiving switch data from ESP32 master
- 128-button HID joystick using MGS-Pico-Joystick library
- Real-time button state management with change detection
- Efficient I2C protocol with acknowledgment system

#### Panel Firmware Libraries (DBC-Driven Architecture - January 2025)

**DBC-Driven Switch Architecture**:
All switch panels now use a unified DBC-driven pattern where the DBC file is the single source of truth:

1. **DBC File** (`viper-pit-canbus.dbc`): Defines CAN frame IDs, signal names, bit positions, data types
2. **Generated C Code** (`lib/CANMessages/viper.h`, `viper.c`): Auto-generated from DBC via `cantools generate_c_source`
3. **Helper Macro** (`lib/CANMessages/viper_helpers.h`): `VIPER_FIELD()` macro for IntelliSense-friendly field pointers
4. **Panel Firmware**: Maps GPIO pins directly to DBC struct fields using `VIPER_FIELD()` macro

**Key Benefits**:
- ✅ **No manual bit position tracking** - DBC defines all signal positions
- ✅ **Full IntelliSense support** - `_msg.` autocompletes signal names, compiler catches typos
- ✅ **~100 lines per panel** - Self-contained, no separate _map.h files
- ✅ **Type-safe** - Compiler errors guide updates when DBC changes
- ✅ **DBC changes propagate automatically** - Regenerate code → compiler finds all affected locations

**lib/SwitchInput/**: DBC-aware switch input base class
- Panel-specific subclass implements `packMessage()` using DBC-generated pack functions
- GPIO pins mapped to DBC struct field pointers via `VIPER_FIELD()` macro
- Automatic CAN transmission with change detection and periodic broadcasts (50ms updates, 5s full state)
- Encoder debouncing (2-step threshold) and direction locking (50ms) prevents false triggers
- Supports basic toggle/rotary switches, encoders with push buttons, 3-position middle detection, momentary buttons

**lib/IndicatorReceiver/**: Unified CAN message reception for indicator panels
- Handler registration system for specific CAN addresses
- Automatic backlight control (`VIPER_LIGHTING_FRAME_ID`) - no panel code needed
- Optional FreeRTOS task on Core 0 for parallel indicator processing
- Message statistics (received, handled, ignored) for debugging
- Used by all indicator panels (caution, fuel totalizer, PFL)
- Used by switch panels for backlight reception (with FreeRTOS tasking)

**lib/PanelConfig/**: Common panel infrastructure
- WiFi/OTA/Telnet setup and management
- TWAI (CAN) interface configuration (GPIO1=RX, GPIO2=TX)
- Backlight PWM control (GPIO3, 5 kHz, 8-bit)
- `printStatus()` helper for consistent startup logging

**Dual-Core Architecture Standard** (all panels):
- **Core 1 (Main Loop)**: Switch processing, WiFi, OTA, Telnet
- **Core 0 (FreeRTOS Task)**: Indicator reception (LEDs, displays) when needed
- Prevents blocking between switch reads and indicator updates
- IndicatorReceiver automatically creates Core 0 task when `useTasking=true`

**DBC-Driven Switch Panels** (refactored January 2025):
- `cnsl_rt_snsr_hud.cpp` - Sensor Power & HUD (33 signals: 26 switches, 9 middle positions) - DEPLOYED ✓
- `cnsl_rt_ice_avionics.cpp` - Ice & Avionics (25 signals: 3-pos switches, toggles, rotaries) - DEPLOYED ✓
- `cnsl_rt_light_air.cpp` - Lighting & Air (24 signals: 6 encoders, toggle, rotary) - DEPLOYED ✓
- `cnsl_rt_ky58_oxy.cpp` - KY58 Crypto & Oxygen (18 signals: 1 encoder, rotaries) - DEPLOYED ✓

**Indicator Panels** (DBC-driven with IndicatorReceiver - January 2025):
- `cnsl_rt_caution.cpp` - Master Caution Panel (159 WS2812B LEDs, 32 positions) - DEPLOYED ✓
- `fuel_totalizer.cpp` - Fuel Gauge Panel (2x stepper motors, OLED display) - DEPLOYED ✓
- `pfl.cpp` - PFL Display Panel (SSD1322 256×64 OLED, 5 lines × 24 chars) - DEPLOYED ✓

**DBC Architecture Benefits**:
- **All panels now DBC-driven** - No hardcoded CAN addresses anywhere
- **Unified backlight handling** - IndicatorReceiver handles `VIPER_LIGHTING_FRAME_ID` automatically
- **Type-safe field access** - DBC-generated structs with unpack functions
- **Eliminated all _map.h files** - Configuration co-located with firmware
- **IntelliSense everywhere** - Full autocomplete and compiler type checking
- **Single source of truth** - viper-pit-canbus.dbc defines everything
- **Automatic validation** - Compiler catches DBC changes immediately

#### Development Tools
**deploy_ota.py**: Automated deployment system:
- Parallel or sequential deployment to all ESP32 boards
- Color-coded status output with progress monitoring
- Comprehensive error reporting and success statistics
- Easy board management (just add to BMS_BOARDS list)

### Hardware Configuration

**CAN Bus Physical Layer:**
- SN65HVD230 CAN transceivers on all ESP32 boards
- GPIO1 = CAN-R (RX), GPIO2 = CAN-D (TX) - PCB hardwired
- GPIO3 = Backlight PWM (5 kHz, 8-bit) - PCB hardwired
- 500 Kbps CAN bus speed
- All boards share common CAN bus backbone

**Network Configuration:**
- mDNS hostnames: `viper-master.local`, `viper-cnsl-rt-caution.local`, etc.
  (all `viper-*`, NOT `falcon-*`)
- WiFi credentials come from environment variables at BUILD time, not from the
  repo - see `platformio.ini` `[esp32_wifi_flags]`. If `WIFI_SSID` is unset,
  PlatformIO substitutes an empty string and builds cleanly, producing firmware
  that can never join WiFi. Verify with `uv run pio project config` first.
- OTA password: read `OTA_PASSWORD` from the gitignored `.env`.
- Telnet debug access on port 23

**Board Assignments:**
- **ESP32-S3 (COM12)**: Main master - receives serial data, broadcasts over CAN, I2C master for Picos
- **ESP32-S3 (COM25)**: Caution panel - receives CAN data, drives 159 WS2812B LEDs (32 positions)
- **ESP32-S3 (COM26)**: Fuel totalizer - receives CAN fuel data, drives 2x stepper motors + OLED display
- **ESP32-S3 (COM28)**: PFL display - receives 20 CAN messages, drives 256×64 OLED display (5 lines × 24 chars)
- **ESP32 (COM14)**: Console panels - receive CAN data, drive physical hardware, send switch data
- **Raspberry Pi Pico (COM16)**: USB HID joystick - receives I2C switch data, 128-button interface

**I2C Bus Configuration (ESP32-S3 Master with TCA9548A Multiplexer):**
- **ESP32-S3 I2C Master**: SDA=GPIO13, SCL=GPIO14
- **TCA9548A Multiplexer**: Address 0x70 (A0-A2 floating/GND)
- **Channel 0 (SC0/SD0)** → Pico 1 at 0x10
- **Channel 1 (SC1/SD1)** → Pico 2 at 0x10
- **Channel 2 (SC2/SD2)** → Pico 3 at 0x10
- **Channel 3 (SC3/SD3)** → Pico 4 at 0x10
- All Picos use same I2C address 0x10 (multiplexer prevents conflicts)
- Channel selection via I2C command (write 1<<channel to 0x70)

**Pico I2C Configuration:**
- SDA=GP4, SCL=GP5 (I2C0 interface)
- 400kHz clock speed for fast switch response
- Protocol: CMD_BUTTON_DATA (0x01) + 16 bytes + ACK system
- Common ground required between ESP32 and Pico (Picos are USB powered)

### Physical Hardware

**Reference Documentation:**

### Communication Protocols

**Python → ESP32 (Serial JSON):**
```json
{
  "type": "can_data",
  "timestamp": 1635789123000,
  "data": {
    "0x100": "00000000",           // CAN_INDICATOR_CAUTION_PANEL (hex string: 4 bytes)
    "0x415": "cf07fd0a7017",       // CAN_GAUGE_FUEL_QTY (hex string: 6 bytes)
    "0x620": "2020202020202020",   // CAN_DISP_PFL_LINE1_TEXT1 (hex string: 8 bytes)
    "0x700": "00"                  // CAN_SYSTEM_LIGHTING (hex string: 1 byte)
  }
}
```
- **Hex string values**: Collector uses `cantools` library to encode per DBC, sends as hex strings
- **Master is a dumb proxy**: Parses hex string → bytes, forwards to CAN bus without interpretation
- **No encoding logic in master**: All encoding done by Python collector using DBC file
- **Hex string keys**: CAN addresses sent as "0x100" format for readability

**ESP32 Master → CAN Bus (TWAI Messages):**
Master acts as dumb proxy - forwards hex-encoded bytes from collector to CAN bus:
- **LED indicators** (`CAN_INDICATOR_*`, 0x100-0x3FF): Variable length per DBC
  - Example: `CAN_INDICATOR_CAUTION_PANEL` (0x100): 4 bytes (32-bit bitfield for 32 caution lights)
- **Analog gauges** (`CAN_GAUGE_*`, 0x400-0x4FF): Variable length per DBC
  - Example: `CAN_GAUGE_FUEL_QTY` (0x415): 6 bytes (3×uint16 for fwd, aft, total)
- **Display data** (`CAN_DISP_*`, 0x600-0x6FF): Variable length per DBC
  - Example: `CAN_DISP_PFL_LINE1_TEXT1` (0x620): 8 bytes (ASCII text)
- **System configuration** (`CAN_SYSTEM_*`, 0x700-0x7FF): Variable length per DBC
  - Example: `CAN_SYSTEM_LIGHTING` (0x700): 1 byte (brightness level)
- **Switch banks** (`CAN_SWITCH_*`, 0x001-0x0FF): 16 bytes per panel (128 switches)
  - Sent by console panel firmware (DBC-encoded), routed to Picos by master
  - Example: `CAN_SWITCH_CNSL_RT_LIGHTING` (0x012)
- All encoding defined in DBC file, enforced by cantools library (Python) and generated C code (ESP32 panels)
- Standard 11-bit CAN IDs (addresses 0x000-0x7FF)

**ESP32 Master → Pico (I2C Protocol via TCA9548A):**
```
1. Master selects TCA9548A channel: Write (1 << channel) to 0x70
2. Master → Pico: [CMD_BUTTON_DATA][16 bytes switch data]
3. Pico → Master: [ACK_SUCCESS (0xA5) | ACK_ERROR (0xE0)]
```
- 16 bytes = 128 bits = 128 button states
- Retry mechanism with 3 attempts and 10ms ACK timeout
- TCA9548A multiplexer prevents conflicts between Picos with same address

### Master ESP32 Threading Architecture

The master ESP32 uses FreeRTOS for parallel execution of its dual roles:

**Task A: Serial → CAN Proxy (Core 1, Priority 1)**
- Polls serial port for JSON data from collector
- Parses and forwards to CAN bus
- 4KB stack, 1ms yield interval
- Independent of switch routing task

**Task B: CAN → I2C Router (Core 1, Priority 1)**
- Receives CAN switch messages from panels
- Routes to appropriate Pico via I2C multiplexer
- 4KB stack, 1ms yield interval
- Independent of serial processing

**Main Loop (Core 1)**
- Handles WiFi/OTA/Telnet only
- Both primary roles run as independent tasks
- 10ms delay to keep watchdog happy

**Benefits:**
- Parallel execution prevents blocking between roles
- Serial and CAN processing happen simultaneously
- Clean separation of concerns
- Tasks can be monitored independently via telnet

### Safety Features

- Context manager ensures shared memory is properly closed
- Local struct copying prevents memory corruption from concurrent access
- Error handling for cases when BMS is not running
- FreeRTOS task isolation prevents blocking between serial and CAN processing
- OTA deployment with timeout protection (5 min per board)
- Parallel deployment prevents single board failure blocking others

## Dependencies

**Python Dependencies:**
- **psutil** (>=7.0.0): Process and system utilities  
- **ruff** (>=0.12.10): Code linting and formatting
- **pyserial**: Serial communication with ESP32 master

**ESP32 Dependencies (PlatformIO):**
- **ArduinoJson** (^7.0.0): JSON parsing for serial communication
- **FastLED** (^3.6.0): WS2812B LED strip control (caution panel)
- **ESP32 Arduino Framework**: TWAI (CAN), WiFi, OTA, I2C support

**Pico Dependencies (PlatformIO):**  
- **MGS-Pico-Joystick**: 128-button HID joystick library
- **Wire**: I2C slave communication with ESP32 master

## Network Setup

**Required Hardware:**
1. ESP32-S3 board for main master (USB + CAN + I2C capability)
2. ESP32 boards for console panels (10+ boards supported)
3. Raspberry Pi Pico boards for joystick interfaces (up to 4 supported)
4. TCA9548A I2C multiplexer board (1x8 channel multiplexer)
5. SN65HVD230 CAN transceivers for each ESP32 board
6. Common CAN bus wiring (CAN-H, CAN-L, GND)
7. I2C wiring: ESP32 ↔ TCA9548A ↔ Pico boards
8. WiFi network access for OTA updates

**I2C Wiring Detail:**
```
ESP32-S3 Master:
  GPIO13 (SDA) ──┐
  GPIO14 (SCL) ──┼─→ TCA9548A (0x70)
  GND ───────────┘     A0-A2 → GND (or floating)
                       │
        ┌──────────────┼──────────────┬──────────────┐
        │              │              │              │
    Channel 0      Channel 1      Channel 2      Channel 3
    SC0/SD0        SC1/SD1        SC2/SD2        SC3/SD3
        │              │              │              │
     Pico 1         Pico 2         Pico 3         Pico 4
    GP4=SDA        GP4=SDA        GP4=SDA        GP4=SDA
    GP5=SCL        GP5=SCL        GP5=SCL        GP5=SCL
    (0x10)         (0x10)         (0x10)         (0x10)
```
- Each Pico: 3 wires to TCA9548A (SDA, SCL, GND)
- Common ground between all devices (Picos powered via USB)

**Board Hostnames** (all on `viperpit`, verified 2026-08-31):

| board | hostname |
|---|---|
| master | `viper-master.local` |
| PFL display | `viper-pfl.local` |
| fuel totalizer | `viper-fuel-totalizer.local` |
| ice & avionics | `viper-cnsl-rt-ice-avionics.local` |
| EPU fuel | `viper-epu-fuel.local` |
| hydraulic | `viper-hydraulic.local` |
| sensor & HUD | `viper-cnsl-rt-snsr-hud.local` |
| caution panel | `viper-cnsl-rt-caution.local` |
| lighting & air | `viper-cnsl-rt-light-air.local` |
| KY58 & oxygen | `viper-cnsl-rt-ky58-oxy.local` |

mDNS resolves all of these reliably from Windows; prefer `.local` names over
hardcoded IPs, which go stale whenever DHCP changes. Add new panels to the
`BMS_BOARDS` list in `deploy_ota.py` - master is deliberately LAST there,
since it carries collector traffic to the whole CAN bus.

## Expansion Guide

### Adding New Switch Panels (DBC-Driven - 3 Steps!)

The DBC-driven architecture makes adding panels simple - just 3 steps:

#### Step 1: Update DBC File

Add your panel message definition to `viper-pit-canbus.dbc`:

```dbc
BO_ 24 CNSL_RT_MY_PANEL: 16 Vector__XXX
 SG_ my_switch_on : 0|1@1+ (1,0) [0|1] "" Vector__XXX
 SG_ my_switch_off : 1|1@1+ (1,0) [0|1] "" Vector__XXX
 SG_ my_encoder_cw : 2|1@1+ (1,0) [0|1] "" Vector__XXX
 SG_ my_encoder_ccw : 3|1@1+ (1,0) [0|1] "" Vector__XXX
 SG_ my_encoder_sw : 4|1@1+ (1,0) [0|1] "" Vector__XXX
```

Then regenerate C code:
```bash
uv run python scripts/generate_can_code.py
```

**Optional: GPIO Discovery** - If you need to map physical pins, use esp_mapper:
```bash
uv run pio run -e esp-mapper -t upload -p COM20
uv run pio device monitor -e esp-mapper -p COM20
```
Actuate each switch and note which GPIO pins change.

#### Step 2: Create Panel Firmware

Create a single self-contained .cpp file (~100 lines):
```cpp
#include <Arduino.h>
#include "PanelConfig.h"
#include "SwitchInput.h"
#include "../lib/CANMessages/viper.h"
#include "../lib/CANMessages/viper_helpers.h"

class MyPanelSwitchInput : public SwitchInput {
private:
    viper_cnsl_rt_my_panel_t _msg;  // DBC-generated struct
public:
    MyPanelSwitchInput()
        : SwitchInput(VIPER_CNSL_RT_MY_PANEL_FRAME_ID, VIPER_CNSL_RT_MY_PANEL_LENGTH) {
        viper_cnsl_rt_my_panel_init(&_msg);
    }

    void setupHardware() {
        // Map GPIO pins to DBC fields - full IntelliSense support!
        addSwitch(14, VIPER_FIELD(_msg, my_switch_on), true);
        addSwitch(15, VIPER_FIELD(_msg, my_switch_off), true);
        addEncoder(7, 16, 8,
                   VIPER_FIELD(_msg, my_encoder_cw),
                   VIPER_FIELD(_msg, my_encoder_ccw),
                   VIPER_FIELD(_msg, my_encoder_sw));
    }

    int packMessage(uint8_t* buffer, size_t maxLength) override {
        if (maxLength < VIPER_CNSL_RT_MY_PANEL_LENGTH) return -1;
        int result = viper_cnsl_rt_my_panel_pack(buffer, &_msg, maxLength);
        // Pack function returns length on success, negative on error
        return result;
    }
};

MyPanelSwitchInput switches;
void setup() {
    PanelConfig::setupWiFi(DEVICE_NAME);
    PanelConfig::setupOTA(DEVICE_NAME);
    PanelConfig::setupTelnet(23);
    PanelConfig::setupTWAI();
    switches.setupHardware();
    switches.begin();
}
void loop() {
    PanelConfig::handleOTA();
    PanelConfig::handleTelnet();
    switches.update();
    delay(1);
}
```

Add environment to `platformio.ini`:
```ini
[env:my-panel]
extends = esp32_base, esp32_wifi_flags
board = esp32-s3-devkitc-1
build_src_filter = +<cnsl_rt_my_panel.cpp>
build_flags = ${esp32_wifi_flags.build_flags} -DDEVICE_NAME=\"viper-my-panel\"
lib_deps = ${esp32_base.lib_deps}
    paulstoffregen/Encoder@^1.4.4  ; If using encoders
```

#### Step 3: Update Switch Routing

Edit `include/SwitchRouting.h` - add one line to the routing table:
```cpp
const SwitchMapping SWITCH_MAPPINGS[] = {
    {CAN_SW_CNSL_RT_SNSR_HUD, 0, 33, 1, 0, "cnsl_rt_snsr_hud: All switches"},
    {CAN_SW_CNSL_RT_LIGHT_AIR, 0, 24, 1, 33, "cnsl_rt_light_air: All switches"},
    {CAN_SW_CNSL_RT_ICE_AVIONICS, 0, 25, 1, 57, "cnsl_rt_ice_avionics: All switches"},
    {CAN_SW_CNSL_RT_KY58_OXY, 0, 16, 1, 82, "cnsl_rt_ky58_oxy: All switches"},
    {CAN_SW_CNSL_RT_MY_PANEL, 0, 5, 1, 98, "cnsl_rt_my_panel: All switches"}  // NEW!
};
```

**Validate routing configuration:**
```bash
make validate-routing  # Manual validation (recommended before committing)
```

**Note:** Validation runs **automatically** before building master firmware! The build will fail if routing config is invalid.

**Deploy:**
```bash
# Flash panel firmware (initial USB upload)
uv run pio run -e my-panel -t upload -p COM20

# Flash master firmware (validation runs automatically before build)
uv run pio run -e master-ota -t upload

# Add to deploy_ota.py for future OTA updates
```

**That's it!** Your panel now:
- ✅ Sends switch data via CAN bus using DBC-encoded messages
- ✅ Routes to correct Pico joystick buttons (buttons 98-102 on Pico 1)
- ✅ Has full IntelliSense support in panel firmware
- ✅ Is validated against DBC automatically

---

### Adding New Indicator/Gauge Panels (DBC-Driven - 4 Steps!)

For panels that only receive data (LEDs, gauges, displays), use IndicatorReceiver for unified message handling:

#### Step 1: Update DBC File

Add your indicator message definition to `viper-pit-canbus.dbc`:

```dbc
BO_ 1045 AIRSPEED: 6 Vector__XXX
 SG_ indicated_airspeed : 0|16@1+ (1,0) [0|999] "knots" Vector__XXX
 SG_ true_airspeed : 16|16@1+ (1,0) [0|999] "knots" Vector__XXX
 SG_ mach : 32|16@1+ (0.01,0) [0|3] "" Vector__XXX
```

Then regenerate C code:
```bash
uv run python scripts/generate_can_code.py
```

#### Step 2: Create Python Encoder

Create encoder in `collector/models/` to extract BMS data:

```python
# collector/models/airspeed.py
from .base import CANEncoder
from .simulator_data import SimulatorData

class AirspeedEncoder(CANEncoder):
    DBC_MESSAGE_NAME = "AIRSPEED"  # Must match DBC message name

    def extract_signals(self, sim_data: SimulatorData) -> dict:
        from collector.bms_flight_data import BmsFlightDataView

        if isinstance(sim_data, BmsFlightDataView):
            return {
                "indicated_airspeed": int(sim_data.kias),
                "true_airspeed": int(sim_data.vt * 0.592484),  # ft/s to knots
                "mach": int(sim_data.mach * 100),  # Scale for fixed-point
            }
        else:
            raise NotImplementedError("DCS support not yet implemented")
```

Add to `ENCODER_CLASSES` list in `collector/models/collection.py`.

#### Step 3: Create Panel Firmware

Create self-contained .cpp file using IndicatorReceiver:

```cpp
#include <Arduino.h>
#include "PanelConfig.h"
#include "IndicatorReceiver.h"
#include "../lib/CANMessages/viper.h"

#define DEVICE_NAME "viper-airspeed"

// Hardware-specific includes (servos, displays, LEDs, etc.)
// ...

// Indicator receiver for automatic backlight + data handling
IndicatorReceiver indicators(false);  // No tasking for simple panels

// CAN Message Handler
void handleAirspeedData(uint16_t canId, const uint8_t* data, uint8_t len) {
    viper_airspeed_t airspeedMsg;
    viper_airspeed_init(&airspeedMsg);

    if (viper_airspeed_unpack(&airspeedMsg, data, len) == 0) {
        // Type-safe field access from DBC struct
        updateIndicatedAirspeed(airspeedMsg.indicated_airspeed);
        updateTrueAirspeed(airspeedMsg.true_airspeed);
        updateMach(airspeedMsg.mach / 100.0f);  // Descale fixed-point
    }
}

void setup() {
    Serial.begin(115200);

    // Initialize hardware (servos, displays, etc.)
    // ...

    // Initialize CAN and WiFi
    PanelConfig::setupTWAI();
    PanelConfig::setupBacklight();
    PanelConfig::setupWiFi(DEVICE_NAME);
    PanelConfig::setupOTA(DEVICE_NAME);

    // Register CAN handler (automatic backlight via IndicatorReceiver)
    indicators.addHandler(VIPER_AIRSPEED_FRAME_ID, handleAirspeedData);
    indicators.begin();
}

void loop() {
    PanelConfig::handleOTA();

    // Process CAN messages (data + automatic backlight)
    indicators.processMessages(10);

    // Update hardware (steppers, displays, etc.)
    // ...

    delay(10);
}
```

Add environment to `platformio.ini`:
```ini
[env:airspeed]
extends = esp32_base, esp32_wifi_flags
board = esp32-s3-devkitc-1
build_src_filter = +<airspeed.cpp>
build_flags = ${esp32_wifi_flags.build_flags} -DDEVICE_NAME=\"viper-airspeed\"
```

#### Step 4: Deploy

```bash
# Flash panel firmware (initial USB upload)
uv run pio run -e airspeed -t upload -p COM20

# Flash master firmware (no routing changes needed!)
uv run pio run -e master-ota -t upload

# Add to deploy_ota.py for future OTA updates
```

**That's it!** Your indicator panel now:
- ✅ Receives DBC-encoded CAN messages with type-safe field access
- ✅ Automatic panel backlight control (no code needed)
- ✅ Full IntelliSense support in panel firmware
- ✅ Master automatically forwards data (no special logic required)

---

**Address Space for Indicator Panels:**
- 0x100-0x3FF: LED indicators (caution panel, warning lights)
- 0x400-0x4FF: Analog gauges (airspeed, altitude, fuel, attitude, etc.)
- 0x500-0x5FF: Engine parameters (RPM, fuel flow, temperatures)
- 0x600-0x6FF: Display data (DED, PFL, navigation)
- 0x700: LIGHTING message (automatic backlight control)

## Switch Integration System

The system now includes a complete switch-to-joystick integration:

### Architecture Overview
1. **Console Panels** read physical switch positions and send via CAN bus
2. **ESP32-S3 Master** receives CAN switch data and forwards via I2C  
3. **Raspberry Pi Pico** receives I2C data and presents as USB HID joystick
4. **DCS/Windows** sees standard 128-button joystick for binding

### Key Features
- **128 switches per Pico** (16 bytes × 8 bits)
- **Up to 4 Pico boards** (512 total switches, expandable to 8 with TCA9548A)
- **Real-time switch detection** with press/unpress events
- **Robust I2C protocol** with ACK system and retries
- **TCA9548A multiplexer** prevents conflicts between Picos (all use same 0x10 address)
- **Performance monitoring** with telnet debug output

### Testing System
- `cnsl_rt_fwd.cpp` includes fake switch data generator
- Cycles through switches 0-63 every second for testing
- Enables end-to-end system validation without physical switches
- Monitor via telnet on ESP32 boards and serial on Pico

### Switch Routing Configuration

**File:** [include/SwitchRouting.h](include/SwitchRouting.h)

The master firmware uses a simple bit-range routing table to map CAN switch data to Pico joystick buttons:

```cpp
struct SwitchMapping {
    uint16_t canAddr;        // CAN address (e.g., 0x010)
    uint8_t  startBit;       // First bit in CAN frame (0-127)
    uint8_t  bitCount;       // Number of consecutive bits to map
    uint8_t  picoNum;        // Target Pico (1-4)
    uint8_t  startButton;    // First button on target Pico (0-127)
    const char* description; // Human-readable description for debugging
};
```

**Current Configuration:**
- All 4 panels route to Pico 1 (98 buttons total: 0-97)
- Pico 1 has 30 buttons available (98-127)
- Picos 2-4 are available for future panels (384 total buttons)

**Architecture:** "Dumb proxy" approach
- Master doesn't decode signal names - just copies bit ranges
- Panel firmware packs signals via DBC → CAN frame
- Master copies CAN frame bits → I2C buffer bits
- Pico interprets I2C buffer bits → joystick button states
- Simple, fast, and DBC-compatible without complex unpacking

**Validation:** Run `make validate-routing` after any changes
- Validates bit counts match DBC signal counts
- Checks for overlapping button assignments
- Verifies CAN addresses exist in DBC
- Ensures button/Pico numbers are in valid ranges
- See [scripts/validate_switch_routing.py](scripts/validate_switch_routing.py)

## Stepper Gauges (VID29-05)

Analog gauges use VID29-05 stepper motors driven directly from ESP32 GPIO.
Measured characteristics live in [include/vid29_motor.h](include/vid29_motor.h)
- use those constants rather than re-deriving them:

| property | value | note |
|---|---|---|
| step angle | 1/3 degree | datasheet |
| full sweep | 945 steps = 315 deg | hard mechanical limit, stop to stop |
| max rate at 3.3V | ~1000 steps/sec | MEASURED; loses steps by 600us/step |
| production rate | 1200us/step (~278 deg/sec) | 20% margin |
| homing rate | 2000us/step | extra margin; homing hits a hard stop |

**945 steps is the SWEEP, not a revolution.** A full turn would be 1080 steps.
Firmware previously called this `STEPS_PER_REVOLUTION`, inflating every
reported angle by 360/315.

Going faster than ~1000 steps/sec needs a 5V driver, not a firmware change:
these are 5V motors run at 3.3V through ~270 ohm coils, roughly 2/3 rated
torque.

### Bringing up a new gauge

1. **Verify the pins on hardware.** Measure coil pairs at the ESP32 header
   (~270 ohm each). SwitecX25 drives coil 1 across (p1,p2) and coil 2 across
   (p3,p4).
2. **Verify DIRECTION before anything else.** Swapping the last two pins
   inverts rotation. Increasing steps must drive AWAY from the homed end. Get
   this backwards and the needle parks against an internal stop, where a
   stepper stalls SILENTLY while the step counter keeps counting - identical
   to dead hardware from the firmware side.
3. **Home, then re-seat the needle** to read zero at the homed position.
4. **Measure against a printed mark**, and record WHICH mark. There is no
   position feedback anywhere in this system, so a physical reference is the
   only way to detect lost steps.

`src/gauge_pin_finder.cpp` (`gauge-pin-finder` env) is the diagnostic tool for
step 1-2: raw coil probe, GPIO drive self-test that needs no meter, and a
sweep of all 24 pin orderings.

**Never trust a step counter as evidence a needle moved.** Both the commanded
count and SwitecX25's own count reach their target whether or not the rotor
followed.

## Panel Mapping System

The project uses a structured header file system to map physical cockpit switches and encoders to CAN bus bits and GPIO pins.

### Panel Naming Convention

**Format:** `cnsl_[side]_[panel]` or `cnsl_[side]_[panel1]_[panel2]` (for consolidated panels)

**Components:**
- **side**: `rt` (right) or `lt` (left) or `inst` (instrument panel)
- **panel**: Abbreviated functional name (e.g., `snsr`, `hud`, `lighting`, `air`)

**Examples:**
- Individual panels: `cnsl_rt_snsr`, `cnsl_rt_hud`, `cnsl_rt_lighting`
- Consolidated panels (legacy): `cnsl_rt_snsr_hud`, `cnsl_rt_light_air`, `cnsl_rt_ice_avionics`

**Address Allocation Strategy:**
- Each physical panel gets its own sequential CAN address in CANAddresses.h
- Multiple panels can be consolidated on one ESP32 (uses backwards compatibility alias)
- This allows flexible hardware organization without address conflicts

### Header File Structure

Each panel has a corresponding header file in `include/` that defines:
1. **Panel CAN Address** - References constant from CANAddresses.h (e.g., `CAN_SWITCH_CNSL_RT_LIGHTING`)
2. **Encoder Mappings** - Rotary knobs with push buttons (GPIO pins + CAN bit positions)
3. **Switch Position Mappings** - Toggles, rotary switches, momentary buttons (GPIO + CAN bits)
4. **3-Position Switch Middle Detection** - When applicable (computed middle position)

**Common Structures** (`include/panel_map_common.h`):
```cpp
struct EncoderMap {
    uint8_t pinA, pinB, pinSW;           // GPIO pins
    uint8_t canBitCW, canBitCCW, canBitSW;  // CAN bit positions
};

struct SwitchPos {
    uint8_t gpio;        // GPIO pin
    bool triggerOnLow;   // Active when LOW or HIGH
    uint8_t canBit;      // CAN bit position (0-127)
};

struct ThreePosSwitchMiddle {
    uint8_t bitPos1, bitPos2;  // Outer position bits
    uint8_t bitMiddle;          // Middle position bit
};
```

### CAN Bit Allocation Strategy

**Per Panel (16 bytes = 128 bits):**
- **Encoders**: 3 bits each (CW rotation, CCW rotation, push button)
- **2-Position Toggles**: 2 bits (one per position)
- **3-Position Switches**: 3 bits (two GPIO positions + one computed middle)
- **4-Position Rotary**: 4 bits (one per position)

**Example (cnsl_rt_light_air):**
- Bits 0-17: 6 encoders × 3 bits
- Bits 18-19: MAL & IND LTS toggle (BRT/DIM)
- Bits 20-23: AIR SOURCE rotary (OFF/NORM/DUMP/RAM)

### GPIO Discovery Tool: esp_mapper.cpp

**Purpose:** Temporary firmware for discovering which GPIO pins are connected to which physical switches/encoders.

**Features:**
- Monitors 30 GPIO pins (0, 4-21, 35-42, 45-48)
- Skips reserved pins (1=CAN-RX, 2=CAN-TX, 3=Backlight PWM)
- All pins configured with INPUT_PULLUP (switches short to ground)
- Logs state changes: `GPIO14 - ON` (LOW) or `GPIO14 - OFF` (HIGH)
- Backlight pulses at 8-second cycle to test backlight circuit (GPIO3)

**Usage Workflow:**
1. Flash esp_mapper to panel ESP32: `uv run pio run -e esp-mapper -t upload -p COM20`
2. Open serial monitor: `uv run pio device monitor -e esp-mapper -p COM20`
3. Physically actuate each switch/encoder and document GPIO changes:
   - Toggles: Note single GPIO and ON/OFF states
   - Encoders: Rotate to find 2 pins (A/B phases), push to find switch pin
   - Rotary switches: Note which GPIO activates for each position
4. Document findings: `"Landing Light ON - GPIO32"`, `"ALT Knob - Encoder GPIO14/GPIO15/GPIO16"`
5. Create/update panel header file with discovered GPIO mappings

**Important Notes:**
- **Encoders**: Rotation direction (CW vs CCW) can be determined during firmware testing, not mapping
- **3-Position Switches**: Middle position = both outer GPIOs HIGH (neither active)
- **esp_mapper is temporary**: Replace with actual panel firmware after mapping is complete

### Existing Panel Configurations

**cnsl_rt_light_air (consolidated firmware using `CAN_SWITCH_CNSL_RT_LIGHT_AIR` alias → 0x012):**
- 6 encoders: Lighting controls (Primary Consoles, Primary Ins Pnl, Primary DED, Flood Consoles, Flood Inst Pnl) + Air Temp
- MAL & IND LTS toggle (2-position)
- AIR SOURCE rotary (4-position)
- **Future split**: Can separate into `CAN_SWITCH_CNSL_RT_LIGHTING` (0x012) + `CAN_SWITCH_CNSL_RT_AIR` (0x013)

**cnsl_rt_snsr_hud (consolidated firmware using `CAN_SWITCH_CNSL_RT_SNSR_HUD` alias → 0x010):**
- SNSR Panel: LEFT HDPT, RIGHT HDPT, FCR toggles + RDR ALT (3-position)
- HUD Panel: 8 three-position switches (VV/VAH, ATT/FPM, DED DATA, DEPR RET, CAS/TAS/GND SPD, ALT, DAY/AUTO BRT/NIGHT, TEST STEP)
- **Future split**: Can separate into `CAN_SWITCH_CNSL_RT_SNSR` (0x010) + `CAN_SWITCH_CNSL_RT_HUD` (0x011)

**cnsl_rt_ice_avionics (consolidated firmware using `CAN_SWITCH_CNSL_RT_ICE_AVIONICS` alias → 0x014):**
- ANTI_ICE (3-position: ON, AUTO, OFF)
- ANT_IFF (3-position: UPPER, NORM, LOWER)
- ANT_UHF (3-position: UPPER, NORM, LOWER)
- 6 Avionics toggles: MMC, ST_STA, MFD, UFC, MAP, DL
- EGI rotary (7-position: OFF, STOR_HDG, NORM, NAV, CAL, IN_FLT_ALIGN, ATT)
- MIDS rotary (3-position: ZERO, OFF, ON)
- **Future split**: Can separate into `CAN_SWITCH_CNSL_RT_ICE` (0x014) + `CAN_SWITCH_CNSL_RT_AVIONICS` (0x015)

**Available addresses:** 0x016-0x01A (right console), 0x020-0x032 (left console), 0x040-0x049 (instrument panel)

## Master Caution Panel System

The Master Caution Panel is an LED-based warning/status display using WS2812B addressable LEDs (NeoPixels) arranged in a 4×8 grid (32 caution lights total). Integrated with BMS via CAN bus for real-time cockpit warning lights.

### Panel Overview

**Hardware:**
- **ESP32-S3** (COM25) - Main controller with WiFi/OTA support
- **GPIO14** - LED data pin (WS2812B strip)
- **159 LEDs total** - 32 caution lights (4-5 LEDs per light) + gaps between rows
- **Grid Layout:** 8 rows × 4 columns (1A-8D naming convention)
- **LED Color:** Amber yellow (255, 140, 0 RGB)

**Firmware:**
- **src/cnsl_rt_caution.cpp** - Production firmware with BMS integration
- **include/cnsl_rt_caution_map.h** - Physical layout and CAN protocol documentation

**PlatformIO Environments:**
- **cnsl-rt-caution** - Production firmware (USB upload, COM25)
- **cnsl-rt-caution-ota** - OTA firmware update

### CAN Bus Integration

**CAN Address:** 0x100 (`CAN_INDICATOR_CAUTION_PANEL`)

**Protocol:**
- 32-bit value where bits 0-30 represent panel positions 1A-8D
- Bit 31 = TEST MODE (lights all 32 positions including blanks)
- Master sends `CAN_INDICATOR_CAUTION_PANEL` even when zero to allow panel to clear lights

**Data Mapping:**
- Python collector maps BMS lightbits to caution panel format
- `collector/caution_panel_map.py` contains 24 mapped caution lights
- Test mode detected when >40 lightbits active (MAL & IND LTS test switch)

**Physical Layout:**
```
Row 1: FLCS FAULT, ENGINE FAULT, AVIONICS FAULT, SEAT NOT ARMED
Row 2: ELEC SYS, SEC, EQUIP HOT, NWS FAIL
Row 3: PROBE HEAT, FUEL OIL HOT, RADAR ALT, ANTI SKID
Row 4: CADC, INLET ICING, IFF, HOOK
Row 5: STORES CONFIG, OVERHEAT, NUCLEAR*, OXY LOW
Row 6: ATF NOT ENGAGED, EEC*, [blank], CABIN PRESS
Row 7: FWD FUEL LOW, BUC, [blank], [blank]
Row 8: AFT FUEL LOW, [blank], [blank], [blank]
* Not modelled in BMS - no such bit exists in any lightBits field, so these
  light only during TEST MODE. EEC is a distinct DBC signal (bit 21) kept
  for a simulator that does model it; it must NOT be driven from SEC, which
  made both lamps light together. OXY LOW *is* modelled (LightBits2
  0x800000) and was wrongly listed here as unmodelled.
```

### Brightness Control

**Source:** MAL & IND LTS switch on lighting panel (`CAN_SWITCH_CNSL_RT_LIGHTING`, 0x012, bits 18-19)

**Modes:**
- **BRT** (Bit 18): 255 brightness (full)
- **DIM** (Bit 19): 64 brightness (25%)

Panel automatically adjusts FastLED brightness when switch position changes.

### TEST MODE Operation

**Trigger:** MAL & IND LTS test switch in BMS cockpit

**Behavior:**
1. Python collector detects >40 active lightbits across all three fields
2. Sets bit 31 in 0x104 CAN message
3. Panel firmware lights ALL 32 positions including:
   - Blank positions (no physical label)
   - Unmapped warnings (NUCLEAR, OXY LOW)
4. Allows full LED strip verification

**Normal Operation:**
- Only positions with bits 0-30 set are illuminated
- Individual caution lights based on BMS flight state

### Monitoring and Debug

**Telnet Access:**
```bash
telnet viper-cnsl-rt-caution.local
```

**Output:**
- CAN message reception (ID, DLC, data bytes)
- Caution state changes (32-bit hex value)
- Active light count and positions
- LED illumination details per position
- Brightness changes

### LED Mapping

LED ranges for each position are defined in `setupCautionGrid()` within [src/cnsl_rt_caution.cpp](src/cnsl_rt_caution.cpp). Each position has `start_led` and `end_led` indices that define which physical LEDs illuminate for that caution light.

## PFL Display System

The PFL (Pilot Fault List) Display is a text-based fault message display using a 256×64 grayscale OLED panel. Shows real-time BMS fault messages in standard F-16 format with 5 lines of 24 characters each.

### Panel Overview

**Hardware:**
- **ESP32-S3** (COM28) - Main controller with WiFi/OTA support
- **SSD1322 OLED Display** - 256×64 pixels, 16-level grayscale
- **Software SPI Pins** - GPIO35 (MOSI), GPIO36 (SCK), GPIO37 (CS), GPIO39 (DC), GPIO38 (RST)
- **Display Format** - 5 lines × 24 characters (monospace font)
- **Font** - u8g2_font_9x15_m_symbols (9px wide × 15px tall)

**Firmware:**
- **[src/pfl.cpp](src/pfl.cpp)** - Production firmware with BMS integration
- **[include/pfl_map.h](include/pfl_map.h)** - Display configuration and data structures

**PlatformIO Environments:**
- **pfl** - Production firmware (USB upload, COM28)
- **pfl-ota** - OTA firmware update
- **pfl-test** - Diagnostic test firmware (display/SPI validation)

### CAN Bus Integration

**CAN Addresses:** 0x620-0x633 (`CAN_DISP_PFL_LINE1` through `CAN_DISP_PFL_LINE5`)

**Protocol:**
- 20 CAN messages total (5 lines × 4 messages per line)
- Each line split across 4 messages:
  - Message 1 (0x620, 0x624, etc.): Characters 0-7
  - Message 2 (0x621, 0x625, etc.): Characters 8-15
  - Message 3 (0x622, 0x626, etc.): Characters 16-23
  - Message 4 (0x623, 0x627, etc.): Reserved (future: chars 24-25 + invert flags)
- Messages contain raw ASCII text bytes

**Data Flow:**
1. Python collector extracts `PFLLines[5][26]` array from BMS shared memory
2. Truncates to 24 characters per line (PFL format vs DED 26-char format)
3. Splits each line into 4 CAN messages (8 bytes each)
4. Master broadcasts all messages to CAN bus
5. PFL display receives and assembles complete lines

**Progressive Updates:**
- Collector sends only changed CAN addresses immediately (optimized for responsiveness)
- Full SYNC broadcast every 5 seconds (ensures consistency)
- PFL firmware uses 150ms debounce to batch message arrivals
- Display updates after any message part received (progressive assembly)

### Display Architecture

**Buffer Management:**
- U8g2 full buffer mode (`clearBuffer()` → `drawStr()` → `sendBuffer()`)
- Internal data buffer: 5 lines × 25 bytes (24 chars + null terminator)
- Buffer initialized to spaces on startup (clean slate for CAN data)
- Test pattern display-only (never writes to data buffer)

**Update Strategy:**
```cpp
// 150ms debounce - waits for message burst to complete
const unsigned long UPDATE_DELAY_MS = 150;

// First message clears test pattern immediately
bool firstMessageReceived = false;

// Progressive assembly - ANY message part triggers line update
pflData.updated[lineNum] = true;
lastUpdateTime = millis();
```

**Display Timing:**
- Row baseline positions: Y=12, 24, 36, 48, 60
- Line height: 12 pixels (matches DED firmware)
- Font: 9x15 monospace for readability
- No scrolling or animation (instant fault appearance/clearance)

### IndicatorReceiver Configuration

**Tasking Disabled Mode:**
- PFL uses `IndicatorReceiver(false)` - no Core 0 FreeRTOS task
- Requires manual polling: `indicators.processMessages(1)` in main loop
- Prevents dual-core complexity for display-only panel
- Main loop handles: OTA updates, WiFi, Telnet, CAN reception, display updates

**Handler Registration:**
```cpp
// Register all 20 PFL CAN addresses (0x620-0x633)
for (int line = 0; line < 5; line++) {
    uint32_t baseAddr = CAN_DISP_PFL_LINE1 + (line * 4);
    for (int msg = 0; msg < 4; msg++) {
        indicators.addHandler(baseAddr + msg, handlePFLMessage);
    }
}
```

**Why 24 Handlers Fit:**
- MAX_INDICATOR_HANDLERS increased from 16 to 24
- 20 PFL handlers + 1 backlight handler = 21 total
- Allows future expansion without handler limit issues

### Test Pattern and Debug

**Telnet Access:**
```bash
telnet viper-pfl.local
```

**Commands:**
- **'t'** - Display test pattern (Sockeye's Viper Pit branding)
- **'s'** - Show PFL status (current text for all 5 lines)

**Test Pattern Behavior:**
- Reinitializes display (recovers from power/interference issues)
- Shows splash screen without modifying data buffer
- Cleared instantly on first CAN message receipt
- Useful for verifying display/SPI functionality

**Status Output Example:**
```
=== PFL Status ===
Line 1: [AV      RWR        DEGR]
Line 2: [FLCS    RUDDER     FAIL]
Line 3: [                       ]
Line 4: [                       ]
Line 5: [                       ]
```

### Troubleshooting Guide

**Issue: Display shows splash screen, no CAN data**
- Verify collector is running and sending PFL messages
- Check master is broadcasting to CAN bus (telnet to master)
- Ensure `indicators.processMessages(1)` called in main loop
- Confirm CAN bus wiring (GPIO1=RX, GPIO2=TX)

**Issue: Truncated text ("D" instead of "DEGR")**
- Increase UPDATE_DELAY_MS if needed (default 150ms works for most cases)
- Check collector SYNC interval (should be every 5 seconds)
- Verify master is forwarding all 4 message parts per line

**Issue: Test pattern persists after CAN data**
- Confirm `firstMessageReceived` flag logic working
- Check `displayTestPattern()` doesn't write to `pflData.lines[]`
- Verify immediate update on first message (bypasses debounce)

**Issue: Stale/incomplete data**
- Buffer should initialize to spaces in `initDisplay()` BEFORE splash
- Collector sends changes immediately + periodic SYNC
- Check progressive update flag set after ANY message part

### Design Lessons Learned

**Key Architectural Decisions:**
1. **150ms Debounce** - Balances responsiveness with message batching (collector sends bursts)
2. **Progressive Updates** - Mark line updated after ANY message part (not just message 3)
3. **First-Message Immediate Clear** - Removes test pattern instantly without waiting for debounce
4. **Test Pattern Display-Only** - Never pollutes data buffer (prevents stale data)
5. **Manual Polling** - Simpler than dual-core for display-only panels (no switch processing)

**Display Space:**
- 9×15 font fills ~226 pixels of 256-pixel width (30 pixels unused)
- BMS provides 24-25 characters, PFL shows 24 (matches real hardware)
- Extra horizontal space is acceptable and matches DED behavior