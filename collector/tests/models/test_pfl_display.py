"""
Unit tests for PFLEncoder business logic.

Tests focus on text truncation, encoding, padding, and reserved message handling.
cantools encoding functionality and DBC structure are not tested (handled by cantools/DBC file).
"""
import pytest

from collector.models import PFLEncoder
from collector.tests.conftest import MockFlightData


@pytest.mark.unit
def test_pfl_text_encoding():
    """Test PFL text is correctly encoded in messages."""
    # Create mock data with specific PFL text (will be padded to 24 chars)
    test_text = "TEST LINE ABCDEFGHIJK"
    pfl_lines = [
        list(test_text.encode("ascii")) + [0] * (26 - len(test_text)),
        [0] * 26,
        [0] * 26,
        [0] * 26,
        [0] * 26,
    ]

    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=pfl_lines,
    )

    encoder = PFLEncoder()
    encoded_dict = encoder.encode_all(mock_data)

    # Decode line 1 messages back to text
    line1_text = b""
    for i in range(3):  # Only first 3 messages contain text
        msg_bytes = encoded_dict[0x620 + i]
        # Extract the text from the encoded message
        # The Text signal is the full 8 bytes as little-endian integer
        text_int = int.from_bytes(msg_bytes, byteorder='little')
        text_chunk = text_int.to_bytes(8, byteorder='little')
        line1_text += text_chunk

    # Decode and verify (should be padded to 24 chars)
    decoded_text = line1_text.decode("ascii")
    assert decoded_text == test_text.ljust(24)


@pytest.mark.unit
def test_pfl_empty_lines():
    """Test handling of empty PFL lines."""
    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,  # All empty lines
    )

    encoder = PFLEncoder()
    encoded_dict = encoder.encode_all(mock_data)

    # Should still generate all 20 messages
    assert len(encoded_dict) == 20

    # All text messages should contain spaces (padding)
    for line in range(5):
        base_addr = 0x620 + (line * 4)
        for i in range(3):  # First 3 messages have text
            msg_bytes = encoded_dict[base_addr + i]
            text_int = int.from_bytes(msg_bytes, byteorder='little')
            text_chunk = text_int.to_bytes(8, byteorder='little')
            decoded = text_chunk.decode("ascii")
            assert decoded == " " * 8  # Should be all spaces


@pytest.mark.unit
def test_pfl_truncation():
    """Test PFL text is correctly truncated to 24 characters."""
    # Create text longer than 24 chars
    long_text = "THIS IS A VERY LONG TEST LINE THAT EXCEEDS LIMIT"
    pfl_lines = [
        list(long_text[:26].encode("ascii")),  # First 26 chars
        [0] * 26,
        [0] * 26,
        [0] * 26,
        [0] * 26,
    ]

    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=pfl_lines,
    )

    encoder = PFLEncoder()
    encoded_dict = encoder.encode_all(mock_data)

    # Decode line 1 and verify truncation
    line1_text = b""
    for i in range(3):
        msg_bytes = encoded_dict[0x620 + i]
        text_int = int.from_bytes(msg_bytes, byteorder='little')
        text_chunk = text_int.to_bytes(8, byteorder='little')
        line1_text += text_chunk

    decoded_text = line1_text.decode("ascii")
    assert len(decoded_text) == 24
    assert decoded_text == long_text[:24]


@pytest.mark.unit
def test_pfl_reserved_message():
    """Test that 4th message of each line is reserved (zeros)."""
    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )

    encoder = PFLEncoder()
    encoded_dict = encoder.encode_all(mock_data)

    # Check all 4th messages (indices 3, 7, 11, 15, 19)
    for line in range(5):
        reserved_addr = 0x620 + (line * 4) + 3
        reserved_msg = encoded_dict[reserved_addr]
        # Should be all zeros
        assert reserved_msg == b"\x00" * 8


@pytest.mark.unit
def test_pfl_extract_signals():
    """Test extract_signals returns empty dict (not used for PFL)."""
    encoder = PFLEncoder()
    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )

    signals = encoder.extract_signals(mock_data)
    assert signals == {}


@pytest.mark.unit
def test_pfl_all_five_lines():
    """Test encoding all 5 lines with different text."""
    test_lines = [
        "LINE 1 ABCDEFGHIJKLMNO",  # Will be padded to 24 chars
        "LINE 2 PQRSTUVWXYZ12345",
        "LINE 3 67890!@#$%^&*()_",
        "LINE 4 +-=[]{}|;:',.<>?",
        "LINE 5 /~`ABCDEFGHIJKLMN",
    ]

    pfl_lines = [
        list(line.encode("ascii")) + [0] * (26 - len(line)) for line in test_lines
    ]

    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=pfl_lines,
    )

    encoder = PFLEncoder()
    encoded_dict = encoder.encode_all(mock_data)

    # Verify each line (should be padded to 24 chars)
    for line_num, expected_text in enumerate(test_lines):
        base_addr = 0x620 + (line_num * 4)
        line_text = b""

        # Combine first 3 messages
        for i in range(3):
            msg_bytes = encoded_dict[base_addr + i]
            text_int = int.from_bytes(msg_bytes, byteorder='little')
            text_chunk = text_int.to_bytes(8, byteorder='little')
            line_text += text_chunk

        decoded = line_text.decode("ascii")
        assert decoded == expected_text.ljust(24)
