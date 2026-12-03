"""
Engine instrument cluster encoder.

CAN Address: 0x501 (ENGINE) - from DBC
Format: 8 bytes, four uint16 signals

Drives the four engine gauges: RPM, FTIT, nozzle position and oil pressure.

WHY ONE MESSAGE FOR FOUR GAUGES
All four are intended to share a single ESP32, so one frame means one atomic
update and one handler. A panel that later drives only one of them can still
read just its own signal, so this does not lock the gauges together - the
same pattern HYDRAULIC_PRESSURE already uses for its two needles.

UNITS ON THE WIRE ARE PHYSICAL, NOT NEEDLE POSITIONS
The DBC carries real engineering units: percent for RPM, nozzle and oil,
degrees C for FTIT. Converting those to stepper steps is the panel firmware's
job, exactly as the hydraulic gauge receives PSI and owns its own scaling.

That matters most for FTIT. The other three are linear percentages, but the
real FTIT dial is NONLINEAR - compressed at the low end and expanded through
the operating band - so its firmware needs a curve, not the single
multiply that EPU and hydraulic use. Putting that curve here instead would
bake one gauge face into the protocol and break the moment a face changes.
"""

from typing import TYPE_CHECKING

from .base import CANEncoder

if TYPE_CHECKING:
    from .simulator_data import SimulatorData


class EngineEncoder(CANEncoder):
    """
    Engine instrument encoder.

    DBC Message: ENGINE
    Signals:
      - Rpm:         engine RPM, percent (BMS reports 0-103, not 0-100)
      - Ftit:        Forward Turbine Inlet Temp, degrees C
      - NozzlePos:   nozzle open, percent
      - OilPressure: oil pressure, percent (BMS reports percent, NOT psi,
                     despite the real gauge being marked in psi)

    Multi-Simulator Support:
    - BMS: rpm / ftit / nozzlePos / oilPressure in FlightData
    - DCS: (future) TBD

    NOTE the *2 variants (rpm2, ftit2 ...) in FlightData2 are for twin-engine
    aircraft in BMS and do not apply to the Viper. Do not fall back to them.
    """

    DBC_MESSAGE_NAME = "ENGINE"

    # Clamp to the DBC signal ranges. cantools raises on out-of-range values,
    # which would take the whole collector down rather than pegging a needle.
    RPM_MAX = 103.0        # BMS documents 0-103, so full scale is past 100%
    FTIT_MAX = 1200.0
    NOZZLE_MAX = 100.0
    OIL_MAX = 100.0

    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """Extract the four engine gauges in physical units.

        Clamped because cantools raises on a signal outside its DBC range,
        which would drop the whole collector rather than peg one needle.
        """
        def clamp(value: float, high: float) -> float:
            return max(0.0, min(high, float(value)))

        return {
            "Rpm": round(clamp(sim_data.engine_rpm_pct, self.RPM_MAX), 1),
            "Ftit": int(clamp(sim_data.engine_ftit_c, self.FTIT_MAX)),
            "NozzlePos": round(clamp(sim_data.engine_nozzle_pct, self.NOZZLE_MAX), 1),
            "OilPressure": round(clamp(sim_data.engine_oil_pressure_pct, self.OIL_MAX), 1),
        }
