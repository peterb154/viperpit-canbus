# Testing and DBC Migration Strategy

## Current Status

### Unit Test Coverage ✅

Comprehensive unit tests have been created for the CAN encoding logic in the collector. All tests pass with the current implementation.

**Test File**: `tests/test_can_encoding.py`

**Test Coverage**:
- ✅ 6 tests for fuel gauge encoding (0x415)
  - Basic values, zero values, max values
  - Clamping (min/max bounds)
  - Serialization to 6-byte CAN message format
- ✅ 5 tests for caution panel encoding (0x100)
  - All lights off/on scenarios
  - Single light validation
  - TEST mode (bit 31)
  - Serialization to 4-byte CAN message format
- ✅ 4 tests for CAN data structure
  - Return type validation
  - Required messages present
  - Address format and range validation
- ✅ 2 tests for DBC compatibility
  - DBC file exists
  - Message IDs match (requires cantools)

**Run Tests**:
```bash
uv run pytest                           # Run all tests
uv run pytest tests/test_can_encoding.py -v  # Verbose output
uv run pytest -k fuel                   # Run specific tests
```

**Test Results**:
```
16 passed, 1 skipped in 0.02s
```

The skipped test (`test_dbc_message_ids_match`) requires `cantools` library and will run after Phase 2 migration.

## Migration Phases

### Phase 1: Create DBC and Tests ✅ COMPLETE

**Status**: ✅ Complete

**Deliverables**:
- ✅ [viper-pit-canbus.dbc](../viper-pit-canbus.dbc) - Complete protocol definition
- ✅ [docs/dbc_usage.md](dbc_usage.md) - Comprehensive usage guide
- ✅ [tests/test_can_encoding.py](../tests/test_can_encoding.py) - 17 unit tests
- ✅ pytest configuration and dependencies

**What We Have**:
1. DBC file defining all current messages (caution panel, fuel gauges, switches, backlight)
2. 70+ signal definitions with proper bit positions, units, and ranges
3. Unit tests that validate current encoding behavior
4. Test framework that's implementation-agnostic (tests OUTPUT, not HOW)

### Phase 2: Migrate Python Collector to cantools 🔄 READY

**Status**: 🔄 Ready to start

**Goal**: Replace manual encoding in `collector/flight_data.py` with cantools library while maintaining identical output.

**Prerequisites**:
- ✅ DBC file created and validated
- ✅ Unit tests passing with current implementation
- ✅ pytest installed and configured

**Steps**:

1. **Install cantools**:
   ```bash
   uv add cantools
   ```

2. **Update FlightDataView.get_can_data()**:
   ```python
   import cantools

   class FlightDataView:
       def __init__(self, shm, shm2=None):
           # ... existing init code ...
           self._db = cantools.database.load_file('viper-pit-canbus.dbc')

       def get_can_data(self):
           from caution_panel_map import map_caution_lights

           # Prepare fuel data (existing logic)
           fwd_gauge = self._struct.fwd / 10.0 if self._struct.fwd > 0 else 0
           aft_gauge = self._struct.aft / 10.0 if self._struct.aft > 0 else 0
           fwd_gauge = max(0, min(4100, fwd_gauge))
           aft_gauge = max(0, min(4100, aft_gauge))

           # Use cantools to encode
           fuel_msg = self._db.get_message_by_name('CAN_GAUGE_FUEL_QTY')
           fuel_data = fuel_msg.encode({
               'FuelFwd': int(fwd_gauge),
               'FuelAft': int(aft_gauge),
               'FuelTotal': int(self._struct.total)
           })

           caution_msg = self._db.get_message_by_name('CAN_INDICATOR_CAUTION_PANEL')
           caution_value = map_caution_lights(self._struct)
           caution_data = caution_msg.encode({
               'FLCS_FAULT': caution_value & (1 << 0),
               'ENGINE_FAULT': caution_value & (1 << 1),
               # ... etc for all 32 signals
           })

           return {
               0x100: caution_data,
               0x415: fuel_data,
               0x700: self._struct2.instrLight if self._struct2 else 0,
           }
   ```

3. **Run tests to verify**:
   ```bash
   uv run pytest tests/test_can_encoding.py -v
   ```

   **Expected**: All 17 tests should still pass (16 passed + 1 newly enabled DBC test)

4. **Update master.cpp to decode binary data**:
   Currently master expects JSON with arrays/integers. After cantools migration:
   - Option A: Keep JSON but send hex-encoded strings
   - Option B: Switch to binary protocol over serial
   - Option C: Hybrid - use cantools for validation but send same JSON format

**Testing Strategy**:
- Run existing tests after each change
- Compare output byte-for-byte with original implementation
- Monitor CAN bus traffic to ensure no changes in panel behavior

**Benefits**:
- ✅ Automatic validation (range checking, type checking)
- ✅ Self-documenting code (signal names from DBC)
- ✅ Future-proof (add signals by editing DBC only)
- ✅ Debugging (cantools can decode captured CAN traffic)

### Phase 3: Generate C++ Headers from DBC

**Status**: ⏸️ Not started

**Goal**: Replace manual `lib/CANAddresses.h` with auto-generated code from DBC.

**Steps**:

1. **Generate C code from DBC**:
   ```bash
   cantools generate_c_source viper-pit-canbus.dbc -o generated/
   ```

2. **Create C++ wrapper layer** (maintains API compatibility):
   ```cpp
   // lib/CANProtocol.h
   #include "generated/viper-pit-canbus.h"

   namespace CANProtocol {
       // Backwards-compatible constants
       constexpr uint16_t CAN_INDICATOR_CAUTION_PANEL = 0x100;
       constexpr uint16_t CAN_GAUGE_FUEL_QTY = 0x415;
       // ... etc

       // Type-safe encoding functions
       inline size_t encodeFuelGauge(uint8_t* buffer, uint16_t fwd, uint16_t aft, uint16_t total) {
           struct can_gauge_fuel_qty_t data = { .fuel_fwd = fwd, .fuel_aft = aft, .fuel_total = total };
           return can_gauge_fuel_qty_encode(buffer, &data, 8);
       }
   }
   ```

3. **Gradually migrate ESP32 firmware**:
   - Update master.cpp to use generated decoders
   - Update panel firmware to use generated encoders
   - Keep telnet debug output for validation

4. **Add build step to regenerate on DBC changes**:
   ```python
   # platformio_extra.py
   Import("env")
   import subprocess

   def generate_can_headers(source, target, env):
       subprocess.run(["cantools", "generate_c_source", "viper-pit-canbus.dbc", "-o", "generated/"])

   env.AddPreAction("buildprog", generate_can_headers)
   ```

**Benefits**:
- ✅ Single source of truth (DBC file)
- ✅ Compile-time type checking
- ✅ Automatic range validation
- ✅ Consistent encoding/decoding across all devices

### Phase 4: Full Integration

**Status**: ⏸️ Not started

**Goal**: Complete migration with DBC as sole protocol definition.

**Steps**:

1. **Remove legacy code**:
   - Delete `lib/CANAddresses.h`
   - Update all includes to use generated headers
   - Remove manual encoding/decoding logic

2. **Add DBC validation to CI/CD**:
   - Lint DBC file (check for conflicts, overlaps)
   - Verify all messages have documentation
   - Generate code and ensure clean compilation

3. **Create DBC management workflow**:
   - Document how to add new messages/signals
   - Template for new panel definitions
   - Versioning strategy for protocol changes

4. **Update documentation**:
   - CLAUDE.md references DBC as primary source
   - Panel mapping headers generated from DBC
   - Integration guide for new developers

## Testing Philosophy

### Why Tests First?

The tests were created **before** the cantools migration because:

1. **Safety Net**: Tests validate that refactoring doesn't break existing behavior
2. **Documentation**: Tests serve as executable specification of protocol
3. **Confidence**: Can refactor aggressively knowing tests will catch regressions
4. **Design Validation**: Writing tests revealed assumptions about data formats

### Test Design Principles

1. **Implementation-Agnostic**: Tests verify OUTPUT (bytes on CAN bus), not HOW they're generated
2. **Comprehensive**: Cover edge cases (zero, max, clamping, overflow)
3. **Isolated**: Each test is independent (no shared state)
4. **Fast**: All tests run in <0.1 seconds
5. **Readable**: Test names describe what's being tested

### Example Test Pattern

```python
def test_fuel_gauge_max_values(self):
    """Test fuel gauge at maximum capacity."""
    # ARRANGE: Set up test data
    mock_data = MockFlightData()
    mock_data.fwd = 41000  # 4100 lbs (max per tank)
    mock_data.aft = 41000
    mock_data.total = 8200

    # ACT: Call the function under test
    reader = MockFlightDataView(mock_data)
    can_data = reader.get_can_data()

    # ASSERT: Verify output
    fuel_array = can_data[0x415]
    assert fuel_array[0] == 4100, "Forward fuel should be 4100"
    assert fuel_array[1] == 4100, "Aft fuel should be 4100"
    assert fuel_array[2] == 8200, "Total fuel should be 8200"
```

This pattern makes it easy to:
- Understand what's being tested (docstring + test name)
- See the expected input (ARRANGE section)
- Verify correct output (ASSERT section)
- Modify later (clear structure)

## Next Steps: Starting Phase 2

Ready to migrate the Python collector to use cantools? Here's the plan:

1. **Install cantools**:
   ```bash
   uv add cantools
   ```

2. **Create new implementation** (alongside existing):
   ```python
   # collector/can_encoder.py - New cantools-based encoder
   ```

3. **Run tests continuously**:
   ```bash
   uv run pytest tests/test_can_encoding.py --watch
   ```

4. **Compare outputs** (add temporary validation code):
   ```python
   old_data = get_can_data_manual()
   new_data = get_can_data_cantools()
   assert old_data == new_data, "Output mismatch!"
   ```

5. **Switch over** once tests pass and output matches

6. **Remove old code** after validation period

The tests ensure we can refactor with confidence! 🎯

## Questions?

- How should master.cpp receive the encoded data? (JSON strings, binary, hybrid?)
- Should we keep backwards compatibility or make breaking changes?
- What's the timeline for migration? (can do incrementally)
- Want to add more test coverage first?
