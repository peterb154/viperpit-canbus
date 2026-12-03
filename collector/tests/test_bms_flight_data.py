"""
Unit tests for bms_flight_data module.

Note: These tests focus on the data structure and view logic.
Integration tests with actual BMS would require BMS running.
"""
import ctypes

import pytest


@pytest.mark.unit
def test_bms_flight_data_structure_size():
    """Test that BmsFlightData structure has expected size."""
    from collector.bms_flight_data import BmsFlightData

    # Structure should have non-zero size
    size = ctypes.sizeof(BmsFlightData)
    assert size > 0
    # BMS FlightData is typically >1000 bytes
    assert size > 1000


@pytest.mark.unit
def test_bms_flight_data2_structure_size():
    """Test that BmsFlightData2 structure has expected size."""
    from collector.bms_flight_data import BmsFlightData2

    # Structure should have non-zero size
    size = ctypes.sizeof(BmsFlightData2)
    assert size > 0
    # BMS FlightData2 is typically >500 bytes
    assert size > 500


@pytest.mark.unit
def test_bms_flight_data_fields():
    """Test that BmsFlightData has expected fields."""
    from collector.bms_flight_data import BmsFlightData

    data = BmsFlightData()

    # Test some key fields exist
    assert hasattr(data, 'fwd')
    assert hasattr(data, 'aft')
    assert hasattr(data, 'total')
    assert hasattr(data, 'lightBits')
    assert hasattr(data, 'lightBits2')
    assert hasattr(data, 'lightBits3')
    assert hasattr(data, 'rpm')
    assert hasattr(data, 'ftit')
    assert hasattr(data, 'kias')
    assert hasattr(data, 'mach')


@pytest.mark.unit
def test_bms_flight_data2_fields():
    """Test that BmsFlightData2 has expected fields."""
    from collector.bms_flight_data import BmsFlightData2

    data = BmsFlightData2()

    # Test extended fields
    assert hasattr(data, 'instrLight')
    assert hasattr(data, 'floodConsole')
    assert hasattr(data, 'AAUZ')
    assert hasattr(data, 'cabinAlt')
    assert hasattr(data, 'BMSVersionMajor')


@pytest.mark.unit
def test_bms_flight_data_default_values():
    """Test that BmsFlightData initializes with zero values."""
    from collector.bms_flight_data import BmsFlightData

    data = BmsFlightData()

    # All fields should initialize to zero
    assert data.fwd == 0.0
    assert data.aft == 0.0
    assert data.total == 0.0
    assert data.lightBits == 0
    assert data.rpm == 0.0


@pytest.mark.unit
def test_bms_flight_data_value_assignment():
    """Test that BmsFlightData fields can be assigned."""
    from collector.bms_flight_data import BmsFlightData

    data = BmsFlightData()

    # Assign some values
    data.fwd = 2345.0
    data.aft = 1892.0
    data.total = 4237.0
    data.lightBits = 0x12345678

    # Verify assignments
    assert data.fwd == 2345.0
    assert data.aft == 1892.0
    assert data.total == 4237.0
    assert data.lightBits == 0x12345678


@pytest.mark.integration
def test_bms_flight_data_view_with_mock_shm():
    """Integration test for BmsFlightDataView with mock shared memory."""
    from collector.bms_flight_data import BmsFlightData, BmsFlightData2, BmsFlightDataView

    # Create mock data structures
    data1 = BmsFlightData()
    data1.fwd = 23450.0
    data1.aft = 18920.0
    data1.total = 4237.0
    data1.lightBits = 0x40000

    data2 = BmsFlightData2()
    data2.instrLight = 2  # BRT

    # Create mock shared memory buffers
    buf1 = (ctypes.c_char * ctypes.sizeof(BmsFlightData))()
    ctypes.memmove(buf1, ctypes.addressof(data1), ctypes.sizeof(BmsFlightData))

    buf2 = (ctypes.c_char * ctypes.sizeof(BmsFlightData2))()
    ctypes.memmove(buf2, ctypes.addressof(data2), ctypes.sizeof(BmsFlightData2))

    # Create mock SharedMemory objects
    class MockSharedMemory:
        def __init__(self, buffer):
            self.buf = buffer
        def close(self):
            pass

    shm1 = MockSharedMemory(buf1)
    shm2 = MockSharedMemory(buf2)

    # Create view and test
    view = BmsFlightDataView(shm1, shm2)
    view.refresh()

    # Access fields from both structures
    assert view.fwd == 23450.0
    assert view.aft == 18920.0
    assert view.instrLight == 2


@pytest.mark.integration
def test_bms_flight_data_view_attribute_error():
    """Test that BmsFlightDataView raises AttributeError for invalid fields."""
    from collector.bms_flight_data import BmsFlightData, BmsFlightDataView

    class MockSharedMemory:
        def __init__(self):
            self.buf = (ctypes.c_char * ctypes.sizeof(BmsFlightData))()
        def close(self):
            pass

    shm = MockSharedMemory()
    view = BmsFlightDataView(shm, None)

    with pytest.raises(AttributeError):
        _ = view.nonexistent_field


@pytest.mark.unit
def test_context_manager_protocol():
    """Test that BmsFlightDataView implements context manager protocol."""
    from collector.bms_flight_data import BmsFlightDataView

    # View should have __enter__ and __exit__ methods
    assert hasattr(BmsFlightDataView, '__enter__')
    assert hasattr(BmsFlightDataView, '__exit__')


# Note: Testing open_bms_flightdata() requires actual BMS running
# and is best done as a manual integration test or in CI with BMS simulation
