"""
CAN encoder collection for serialization and transmission.

Creates and manages all CAN encoders, providing a single interface
for encoding all panels from simulator data.
"""

from typing import TYPE_CHECKING

from .caution_panel import CautionPanelEncoder
from .engine import EngineEncoder
from .epu_fuel import EpuFuelEncoder
from .fuel_totalizer import FuelTotalizerEncoder
from .hydraulic_pressure import HydraulicPressureEncoder
from .lighting import LightingEncoder
from .pfl_display import PFLEncoder

if TYPE_CHECKING:
    from .simulator_data import SimulatorData


class CANEncoderCollection:
    """
    Collection of CAN encoders - created ONCE at startup.

    This class instantiates all encoder objects at initialization time,
    performing DBC lookups once. The encoders are then reused for every
    loop iteration.

    Unified Interface: ALL encoders return dict[int, bytes] from encode_all(),
    including PFL which returns 20 messages.

    Usage:
        # At startup
        encoders = CANEncoderCollection()

        # Every loop - get only changed messages
        changed_messages = encoders.encode_changed(sim_data)

        # Periodic sync - get all messages
        all_messages = encoders.encode_all(sim_data)

    To add a new panel:
    1. Create encoder class (inherit from CANEncoder)
    2. Add to ENCODER_CLASSES list below

    That's it! Everything else is automatic.
    """

    # List of encoder classes to instantiate
    # Add new encoders here!
    ENCODER_CLASSES = [
        FuelTotalizerEncoder,
        EpuFuelEncoder,
        EngineEncoder,
        HydraulicPressureEncoder,
        CautionPanelEncoder,
        LightingEncoder,
        PFLEncoder,
    ]

    def __init__(self):
        """
        Initialize all encoders at startup.

        Performs DBC lookups and caches message definitions.
        This is called ONCE when the collector starts.
        """
        print("Initializing CAN encoders from DBC...")
        self._encoders = [encoder_class() for encoder_class in self.ENCODER_CLASSES]

        print(f"OK: {len(self._encoders)} encoders ready")

        # Log encoder details
        for encoder in self._encoders:
            if encoder.can_address is not None:
                # Single-message encoder
                print(f"  - 0x{encoder.can_address:03X}: {encoder.message_name}")
            else:
                # Multi-message encoder (like PFL)
                print(f"  - {encoder.__class__.__name__} (multi-message)")

    def encode_all(self, sim_data: "SimulatorData") -> dict[int, bytes]:
        """
        Encode all CAN messages from simulator data.

        This runs every loop iteration - but encoders are already initialized!

        Args:
            sim_data: Simulator data (BMS, DCS, etc.)

        Returns:
            Dictionary of {can_address: encoded_bytes}
        """
        messages = {}
        for encoder in self._encoders:
            # ALL encoders use encode_all() now - uniform interface!
            messages.update(encoder.encode_all(sim_data))

        return messages

    def encode_changed(self, sim_data: "SimulatorData") -> dict[int, bytes]:
        """
        Encode only messages that changed since last call.

        Encoders handle change detection internally via state management.

        Args:
            sim_data: Simulator data structure

        Returns:
            Dictionary of {can_address: encoded_bytes} for changed messages only
        """
        changed = {}
        for encoder in self._encoders:
            changed.update(encoder.encode_changed(sim_data))

        return changed

    def debug_lines(self, sim_data: "SimulatorData", filter_address: int | None = None) -> list[str]:
        """
        Generate debug output for all encoders.

        Args:
            sim_data: Simulator data structure
            filter_address: Only show this address (or None for all)

        Returns:
            List of formatted debug strings
        """
        lines = []
        for encoder in self._encoders:
            if filter_address is None or encoder.can_address == filter_address:
                lines.append(encoder.debug_string(sim_data))
        return lines

    def __len__(self) -> int:
        """Number of encoders."""
        return len(self._encoders)
