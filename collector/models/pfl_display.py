"""
PFL (Pilot Fault List) panel encoder.

Extracts PFL text data from BMS shared memory and formats it for transmission
over CAN bus to the PFL display panel.

CAN Protocol (5 lines × 4 messages each = 20 total messages):
- Each line uses 4 CAN messages:
  - Message 1 (0x620, 0x624, etc.): chars 0-7
  - Message 2 (0x621, 0x625, etc.): chars 8-15
  - Message 3 (0x622, 0x626, etc.): chars 16-23
  - Message 4 (0x623, 0x627, etc.): Reserved (future: chars 24-25 + invert flags)

BMS provides:
- PFLLines[5][26]: 5 lines of text (25 usable characters + null terminator)
- PFLInvert[5][26]: Character inversion flags (future use)

DBC Integration:
- Uses DBC for all 20 messages (PFL_LINE1_TEXT1 through LINE5_TEXT4)
- Each message has a single "Text" signal (8 bytes / 64 bits)
- Text is encoded as raw bytes (ASCII characters)
"""

from typing import TYPE_CHECKING

import cantools

from .base import CANEncoder

if TYPE_CHECKING:
    from .simulator_data import SimulatorData


class PFLEncoder(CANEncoder):
    """
    PFL encoder.

    Multi-message encoder that generates 20 CAN messages (5 lines × 4 messages).
    Uses DBC for message encoding and address management.

    CAN Addresses (from DBC):
    - Line 1: 0x620-0x623 (PFL_LINE1_TEXT1-4)
    - Line 2: 0x624-0x627 (PFL_LINE2_TEXT1-4)
    - Line 3: 0x628-0x62B (PFL_LINE3_TEXT1-4)
    - Line 4: 0x62C-0x62F (PFL_LINE4_TEXT1-4)
    - Line 5: 0x630-0x633 (PFL_LINE5_TEXT1-4)
    """

    # Multi-message encoder - no single DBC_MESSAGE_NAME
    DBC_MESSAGE_NAME = None

    # Number of lines and messages per line
    NUM_LINES = 5
    MESSAGES_PER_LINE = 4
    CHARS_PER_LINE = 24

    def __init__(self):
        """Initialize PFL encoder with DBC messages."""
        # Don't call super().__init__() since we handle multiple messages
        self._db = cantools.database.load_file('viper-pit-canbus.dbc')

        # Multi-message encoder doesn't have a single CAN address
        self._can_address = None
        self._dbc_message = None
        self._previous_messages = {}  # Track previous messages for change detection

        # Cache all 20 DBC message objects
        self._dbc_messages = []
        for line in range(1, self.NUM_LINES + 1):
            for text_part in range(1, self.MESSAGES_PER_LINE + 1):
                msg_name = f"PFL_LINE{line}_TEXT{text_part}"
                self._dbc_messages.append(self._db.get_message_by_name(msg_name))

    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """
        Extract PFL display data from simulator data.

        Not used directly - encode_all() processes text data instead.

        Args:
            sim_data: Simulator data (BMS, DCS, etc.)

        Returns:
            Empty dict (PFL uses text encoding, not signal extraction)
        """
        return {}

    def encode_all(self, sim_data: "SimulatorData") -> dict[int, bytes]:
        """
        Encode all 5 PFL lines to 20 CAN messages using DBC.

        Unified interface - returns dict just like single-message encoders.
        Currently supports BMS only. DCS implementation TBD.

        Args:
            sim_data: Simulator data structure

        Returns:
            Dictionary of {can_address: encoded_bytes} for all 20 messages

        Simulator-agnostic: takes plain strings from SimulatorData, so
        whatever a sim stores natively (BMS uses a null-padded char[5][26])
        is decoded behind the interface.
        """
        lines = sim_data.pfl_lines
        messages = {}
        for line_num in range(self.NUM_LINES):
            text = lines[line_num] if line_num < len(lines) else ""
            messages.update(self._encode_line(text, line_num))
        return messages

    def _encode_line(self, text: str, line_index: int) -> dict[int, bytes]:
        """
        Encode a single PFL line from BMS data to 4 CAN messages using DBC.

        Args:
            sim_data: BMS flight data
            line_index: Line number (0-4)

        Returns:
            Dictionary with 4 CAN messages for this line
        """
        # PFL shows 24 columns; BMS supplies 25-26. Truncate then pad, so a
        # short line clears the rest of the row instead of leaving stale text.
        text = text[:self.CHARS_PER_LINE]

        # Pad to exactly 24 characters
        padded_text = text.ljust(self.CHARS_PER_LINE, " ")

        # Get DBC messages for this line (4 messages per line)
        msg_offset = line_index * self.MESSAGES_PER_LINE
        messages = {}

        # Split into 3 chunks of 8 characters + 1 reserved message
        for i in range(self.MESSAGES_PER_LINE):
            dbc_msg = self._dbc_messages[msg_offset + i]

            if i < 3:
                # Messages 0-2: chars 0-7, 8-15, 16-23
                text_chunk = padded_text[i * 8:(i + 1) * 8]
                text_bytes = text_chunk.encode("ascii")
            else:
                # Message 3: Reserved (future: chars 24-25 + invert flags)
                text_bytes = b"\x00" * 8

            # Use DBC to encode - Text signal is 64 bits (8 bytes)
            # We treat it as raw bytes, but DBC manages the message format
            # Note: cantools expects an integer for the Text signal
            # Convert bytes to integer (little-endian)
            text_int = int.from_bytes(text_bytes, byteorder='little')
            encoded = dbc_msg.encode({"Text": text_int})
            messages[dbc_msg.frame_id] = encoded

        return messages

    def debug_string(self, sim_data: "SimulatorData") -> str:
        """
        Generate debug output for PFL display.

        Args:
            sim_data: Simulator data structure

        Returns:
            Formatted debug string showing all 5 lines
        """
        source = sim_data.pfl_lines

        lines = []
        for line_num in range(self.NUM_LINES):
            text = (source[line_num] if line_num < len(source) else "")[:self.CHARS_PER_LINE]

            # Get address range from DBC messages for this line
            msg_offset = line_num * self.MESSAGES_PER_LINE
            base_addr = self._dbc_messages[msg_offset].frame_id
            end_addr = self._dbc_messages[msg_offset + 3].frame_id
            lines.append(f"0x{base_addr:03X}-0x{end_addr:03X} PFL Line {line_num+1}: '{text}'")

        return "\n".join(lines)
