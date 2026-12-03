"""
Unit tests for CANEncoderCollection model.
"""
import pytest

from collector.models import CANEncoderCollection
from collector.tests.conftest import MockFlightData


@pytest.mark.unit
def test_collection_creation():
    """Test encoder collection initialization."""
    collection = CANEncoderCollection()

    assert collection is not None
    # Fuel, EPU, Engine, Hydraulic, Caution, Lighting, PFL. Update when an
    # encoder is added - a drop here means a panel goes quiet.
    assert len(collection) == 7


@pytest.mark.unit
def test_collection_encode_all(mock_flight_data):
    """Test encoding all messages from BMS data."""
    collection = CANEncoderCollection()
    messages = collection.encode_all(mock_flight_data)

    assert isinstance(messages, dict)
    assert len(messages) > 0

    # All keys should be integers (CAN addresses)
    for addr in messages:
        assert isinstance(addr, int)

    # All values should be bytes
    for addr, data in messages.items():
        assert isinstance(data, bytes), f"Address 0x{addr:03X} has invalid type {type(data)}"


@pytest.mark.unit
def test_collection_contains_expected_messages(mock_flight_data):
    """Test that collection includes all expected panel messages."""
    collection = CANEncoderCollection()
    messages = collection.encode_all(mock_flight_data)

    # Verify expected message types are present
    assert 0x100 in messages  # Caution panel
    assert 0x415 in messages  # Fuel totalizer
    assert 0x700 in messages  # Lighting
    assert 0x413 in messages  # EPU fuel
    assert 0x414 in messages  # Hydraulic pressure
    assert 0x501 in messages  # Engine cluster

    # PFL messages (0x620-0x633, 20 messages total)
    for addr in range(0x620, 0x634):
        assert addr in messages, f"PFL address 0x{addr:03X} missing"


@pytest.mark.unit
def test_collection_debug_lines(mock_flight_data):
    """Test debug output generation."""
    collection = CANEncoderCollection()
    lines = collection.debug_lines(mock_flight_data)

    assert isinstance(lines, list)
    assert len(lines) > 0

    # Each line should be a string with address formatting
    for line in lines:
        assert isinstance(line, str)
        assert "0x" in line  # Should contain hex address


@pytest.mark.unit
def test_collection_debug_lines_filtered(mock_flight_data):
    """Test debug output filtering by address."""
    collection = CANEncoderCollection()

    # Filter for fuel totalizer only
    lines = collection.debug_lines(mock_flight_data, filter_address=0x415)

    assert isinstance(lines, list)
    # Should only have fuel totalizer line
    assert len(lines) == 1
    assert "0x415" in lines[0]


@pytest.mark.unit
def test_collection_reusable():
    """Test that collection can be reused across multiple calls."""
    collection = CANEncoderCollection()

    # Create mock data with different fuel values
    mock_data1 = MockFlightData(
        fwd=10000.0,
        aft=5000.0,
        total=1500,
        instrLight=2,
        lightBits=0x03,  # FLCS + ENGINE
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[ord(c) for c in "Line 1".ljust(26, ' ')]] * 5,
    )

    mock_data2 = MockFlightData(
        fwd=20000.0,
        aft=15000.0,
        total=3500,
        instrLight=1,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[ord(c) for c in "Line 2".ljust(26, ' ')]] * 5,
    )

    # Encode with first data
    messages1 = collection.encode_all(mock_data1)
    assert messages1[0x415]  # Should have fuel data

    # Encode with second data (reuse same collection)
    messages2 = collection.encode_all(mock_data2)
    assert messages2[0x415]  # Should have different fuel data

    # Values should be different
    assert messages1[0x415] != messages2[0x415]


@pytest.mark.unit
def test_collection_encode_changed():
    """Test that encode_changed returns only changed messages."""
    collection = CANEncoderCollection()

    mock_data = MockFlightData(
        fwd=10000.0,
        aft=5000.0,
        total=1500,
        instrLight=2,
        lightBits=0x03,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[ord(c) for c in "Test Line".ljust(26, ' ')]] * 5,
    )

    # First call - all messages should be new
    changed1 = collection.encode_changed(mock_data)
    assert len(changed1) > 0

    # Second call with same data - no changes
    changed2 = collection.encode_changed(mock_data)
    assert len(changed2) == 0

    # Third call with different data - should detect changes
    mock_data.fwd = 20000.0  # Change fuel
    changed3 = collection.encode_changed(mock_data)
    assert len(changed3) > 0
    # Should include fuel totalizer address
    assert 0x415 in changed3


@pytest.mark.unit
def test_collection_encoder_classes():
    """Test that ENCODER_CLASSES list is properly defined."""
    from collector.models import (
        CautionPanelEncoder,
        EngineEncoder,
        EpuFuelEncoder,
        FuelTotalizerEncoder,
        HydraulicPressureEncoder,
        LightingEncoder,
        PFLEncoder,
    )

    assert hasattr(CANEncoderCollection, 'ENCODER_CLASSES')
    assert len(CANEncoderCollection.ENCODER_CLASSES) == 7

    # Check expected encoder types
    assert FuelTotalizerEncoder in CANEncoderCollection.ENCODER_CLASSES
    assert CautionPanelEncoder in CANEncoderCollection.ENCODER_CLASSES
    assert LightingEncoder in CANEncoderCollection.ENCODER_CLASSES
    assert PFLEncoder in CANEncoderCollection.ENCODER_CLASSES  # No longer special!
    assert EpuFuelEncoder in CANEncoderCollection.ENCODER_CLASSES
    assert HydraulicPressureEncoder in CANEncoderCollection.ENCODER_CLASSES
    assert EngineEncoder in CANEncoderCollection.ENCODER_CLASSES
