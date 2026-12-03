"""
Base CAN encoder class for all panel types.

This module provides the abstract base class for all CAN encoders.
Each encoder is instantiated ONCE at startup and reused for every loop iteration.
"""

from abc import ABC, abstractmethod
from pathlib import Path
from typing import TYPE_CHECKING

import cantools

if TYPE_CHECKING:
    from typing import Any

    from .simulator_data import SimulatorData


# Load DBC file once at module import time
_DBC_PATH = Path(__file__).parent.parent.parent / "viper-pit-canbus.dbc"
db = cantools.database.load_file(str(_DBC_PATH))


class CANEncoder(ABC):
    """
    Base encoder class for CAN messages.

    Each encoder represents one panel/gauge/indicator and is instantiated
    ONCE at startup. The encoder caches the DBC message definition and
    is reused for every loop iteration.

    Pattern:
    1. Instantiate encoder at startup (does DBC lookup)
    2. Call encode(data) every loop (fast path - no lookups)

    Subclasses must implement:
    - DBC_MESSAGE_NAME: Name of message in DBC file
    - extract_signals(): Extract signal values from BMS/DCS data
    """

    # Subclass must define this
    DBC_MESSAGE_NAME: str = None

    def __init__(self):
        """
        Initialize encoder - called ONCE at startup.

        Performs DBC lookup and caches the message definition.
        """
        if self.DBC_MESSAGE_NAME is None:
            raise ValueError(f"{self.__class__.__name__} must define DBC_MESSAGE_NAME")

        # DBC lookup happens once here
        self._dbc_message = db.get_message_by_name(self.DBC_MESSAGE_NAME)
        self._can_address = self._dbc_message.frame_id

        # Track previous messages for change detection
        self._previous_messages: dict[int, bytes] = {}

    @property
    def can_address(self) -> int:
        """CAN address (cached from DBC)."""
        return self._can_address

    @property
    def message_name(self) -> str:
        """DBC message name."""
        return self.DBC_MESSAGE_NAME

    @abstractmethod
    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """
        Extract signal values from simulator data.

        This method runs every loop iteration - keep it fast!

        Args:
            sim_data: whatever simulator is driving the pit, via SimulatorData

        Returns:
            Dictionary of {signal_name: value} for cantools encoding
        """
        ...

    def encode(self, sim_data: "SimulatorData") -> bytes:
        """
        Encode BMS data to CAN frame.

        Called every loop iteration. Uses cached DBC message definition.

        Args:
            sim_data: simulator data, via the SimulatorData interface

        Returns:
            Encoded CAN frame bytes (cantools handles bit packing, validation)
        """
        signals = self.extract_signals(sim_data)
        return self._dbc_message.encode(signals)

    def debug_string(self, sim_data: "SimulatorData") -> str:
        """
        Generate debug output string for this encoder.

        Args:
            sim_data: simulator data, via the SimulatorData interface

        Returns:
            Formatted debug string with address, message name, and signals
        """
        signals = self.extract_signals(sim_data)
        signal_str = ", ".join(f"{k}={v}" for k, v in signals.items())
        return f"0x{self.can_address:03X} {self.message_name}: {signal_str}"

    def encode_all(self, sim_data: "Any") -> dict[int, bytes]:
        """
        Encode all messages for this encoder.

        Default implementation for single-message encoders.
        Multi-message encoders (like PFL) should override this.

        Args:
            sim_data: Simulator data structure

        Returns:
            Dictionary of {can_address: encoded_bytes}
        """
        signals = self.extract_signals(sim_data)
        encoded = self._dbc_message.encode(signals)
        return {self.can_address: encoded}

    def encode_changed(self, sim_data: "Any") -> dict[int, bytes]:
        """
        Encode only messages that changed since last call.

        Generic implementation that works for all encoders (single and multi-message).
        Uses encode_all() and compares bytes to detect changes.

        Args:
            sim_data: Simulator data structure

        Returns:
            Dictionary of {can_address: encoded_bytes} for changed messages only
        """
        # Get all current messages
        current_messages = self.encode_all(sim_data)

        # Find what changed
        changed = {}
        for address, data in current_messages.items():
            if address not in self._previous_messages or self._previous_messages[address] != data:
                changed[address] = data
                self._previous_messages[address] = data

        return changed

    @classmethod
    def from_dcs(cls, dcs_data: "Any") -> dict:  # noqa: ARG003
        """
        Extract signal values from DCS-BIOS data (future implementation).

        Args:
            dcs_data: DCS-BIOS data structure

        Returns:
            Dictionary of {signal_name: value}

        Raises:
            NotImplementedError: DCS support not yet implemented
        """
        raise NotImplementedError("DCS support coming soon")
