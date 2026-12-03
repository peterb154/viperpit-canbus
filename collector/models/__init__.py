"""
CAN message models for viper-pit-canbus collector.

All encoders inherit from CANEncoder base class and use DBC file
for CAN message definitions (addresses, signal layouts, validation).

To add a new panel:
1. Create encoder class in new file (inherit from CANEncoder)
2. Define DBC_MESSAGE_NAME pointing to message in DBC file
3. Implement extract_signals() to pull data from BMS
4. Add to ENCODER_CLASSES in collection.py

Example:
    from collector.models import CANEncoderCollection

    # At startup (once)
    encoders = CANEncoderCollection()

    # Every loop
    encoded_data = encoders.encode_all(bms_data)
"""

from .base import CANEncoder, db
from .caution_panel import CautionPanelEncoder
from .collection import CANEncoderCollection
from .engine import EngineEncoder
from .epu_fuel import EpuFuelEncoder
from .fuel_totalizer import FuelTotalizerEncoder
from .hydraulic_pressure import HydraulicPressureEncoder
from .lighting import LightingEncoder
from .pfl_display import PFLEncoder
from .simulator_data import SimulatorData

__all__ = [
    "CANEncoder",
    "CANEncoderCollection",
    "CautionPanelEncoder",
    "EngineEncoder",
    "EpuFuelEncoder",
    "FuelTotalizerEncoder",
    "HydraulicPressureEncoder",
    "LightingEncoder",
    "PFLEncoder",
    "SimulatorData",
    "db",  # Expose DBC database for testing
]
