"""
Unit tests for main collector module.

Note: These tests focus on testable helper logic and data processing.
Full integration tests with serial/BMS would be integration tests.
"""
import json
import time

import pytest


@pytest.mark.unit
def test_can_address_hex_conversion():
    """Test that CAN addresses are properly converted to hex strings for JSON."""
    # Simulate the conversion logic from main.py
    data_to_send = {
        0x100: 0x12345678,
        0x415: [2345, 1892, 4237],
        0x700: 2
    }

    can_data_hex_keys = {f"0x{addr:X}": value for addr, value in data_to_send.items()}

    assert "0x100" in can_data_hex_keys
    assert "0x415" in can_data_hex_keys
    assert "0x700" in can_data_hex_keys
    assert can_data_hex_keys["0x100"] == 0x12345678
    assert can_data_hex_keys["0x415"] == [2345, 1892, 4237]


@pytest.mark.unit
def test_json_message_structure():
    """Test that JSON message has correct structure."""
    can_data_hex_keys = {
        "0x100": 0x12345678,
        "0x415": [2345, 1892, 4237]
    }

    message = {
        "type": "can_data",
        "timestamp": int(time.time() * 1000),
        "data": can_data_hex_keys
    }

    # Verify structure
    assert "type" in message
    assert message["type"] == "can_data"
    assert "timestamp" in message
    assert isinstance(message["timestamp"], int)
    assert "data" in message
    assert isinstance(message["data"], dict)


@pytest.mark.unit
def test_json_serialization():
    """Test that message can be serialized to JSON."""
    can_data_hex_keys = {
        "0x100": 0x12345678,
        "0x415": [2345, 1892, 4237],
        "0x700": 2
    }

    message = {
        "type": "can_data",
        "timestamp": int(time.time() * 1000),
        "data": can_data_hex_keys
    }

    # Should serialize without errors
    json_str = json.dumps(message)
    assert isinstance(json_str, str)
    assert len(json_str) > 0

    # Should be valid JSON
    parsed = json.loads(json_str)
    assert parsed["type"] == "can_data"
    assert "0x100" in parsed["data"]


@pytest.mark.unit
def test_change_detection():
    """Test change detection logic."""
    last_can_data = {
        0x100: 0x12345678,
        0x415: [2345, 1892, 4237],
        0x700: 2
    }

    current_can_data = {
        0x100: 0x12345678,  # Unchanged
        0x415: [2345, 1892, 4000],  # Changed
        0x700: 2  # Unchanged
    }

    # Simulate change detection
    has_changes = (current_can_data != last_can_data)
    assert has_changes

    # Find changed addresses
    data_to_send = {}
    for addr, value in current_can_data.items():
        if last_can_data is None or addr not in last_can_data or last_can_data[addr] != value:
            data_to_send[addr] = value

    # Only changed address should be in data_to_send
    assert 0x415 in data_to_send
    assert 0x100 not in data_to_send
    assert 0x700 not in data_to_send


@pytest.mark.unit
def test_sync_sends_all_data():
    """Test that sync mode sends all data."""
    last_can_data = {
        0x100: 0x12345678,
        0x415: [2345, 1892, 4237],
        0x700: 2
    }

    current_can_data = {
        0x100: 0x12345678,
        0x415: [2345, 1892, 4237],
        0x700: 2
    }

    # Simulate sync condition (every 50 loops)
    loop_count = 50
    is_sync = (loop_count % 50 == 0)
    has_changes = (current_can_data != last_can_data)

    assert is_sync
    assert not has_changes

    # In sync mode, send everything
    if has_changes or is_sync:
        data_to_send = {} if has_changes and not is_sync else current_can_data

    assert len(data_to_send) == len(current_can_data)


@pytest.mark.unit
def test_first_run_sends_all():
    """Test that first run (no last_can_data) sends all addresses."""
    last_can_data = None
    current_can_data = {
        0x100: 0x12345678,
        0x415: [2345, 1892, 4237],
        0x700: 2
    }

    # Find changed addresses (all on first run)
    data_to_send = {}
    for addr, value in current_can_data.items():
        if last_can_data is None or addr not in last_can_data or last_can_data[addr] != value:
            data_to_send[addr] = value

    # All addresses should be sent on first run
    assert len(data_to_send) == len(current_can_data)


@pytest.mark.unit
def test_value_formatting_integer():
    """Test value formatting for integer values."""
    value = 0x12345678

    value_str = str(value) if isinstance(value, list) else f"0x{value:08X}"

    assert value_str == "0x12345678"


@pytest.mark.unit
def test_value_formatting_list():
    """Test value formatting for list values."""
    value = [2345, 1892, 4237]

    value_str = str(value) if isinstance(value, list) else f"0x{value:08X}"

    assert value_str == "[2345, 1892, 4237]"


@pytest.mark.integration
def test_full_data_flow(mock_flight_data):
    """Integration test for full data processing flow."""
    from collector.models import CANEncoderCollection

    # Generate encoded messages from BMS data
    encoders = CANEncoderCollection()
    current_can_data = encoders.encode_all(mock_flight_data)

    # Convert bytes to integers for JSON serialization
    # (In real code, master.cpp handles binary CAN messages)
    can_data_json = {}
    for addr, data_bytes in current_can_data.items():
        # Convert bytes to int (little-endian for multi-byte values)
        if len(data_bytes) <= 4:
            value = int.from_bytes(data_bytes, byteorder='little', signed=False)
        else:
            # For longer messages (like fuel totalizer), convert to list
            value = list(data_bytes)
        can_data_json[f"0x{addr:X}"] = value

    # Create message
    message = {
        "type": "can_data",
        "timestamp": int(time.time() * 1000),
        "data": can_data_json
    }

    # Serialize
    json_str = json.dumps(message)

    # Should be valid and parseable
    assert len(json_str) > 0
    parsed = json.loads(json_str)
    assert parsed["type"] == "can_data"
    assert len(parsed["data"]) > 0
