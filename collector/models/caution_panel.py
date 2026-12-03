"""
Caution panel encoder.

CAN Address: 0x100 (CAUTION_PANEL) - from DBC
Format: 32-bit bitfield, one bit per panel position plus TEST mode

Drives 159 WS2812B LEDs arranged as 32 caution positions in an 8x4 grid.

WHAT THIS FILE OWNS - AND WHAT IT DOES NOT

It owns PANEL GEOMETRY: which light name sits at which physical position.
That is a property of the cockpit and is identical whatever simulator is
running.

It does NOT own how a simulator represents those lights. BMS packs them into
three bitfields with its own masks; DCS exposes them completely differently.
That decoding lives behind SimulatorData - see collector/bms_caution_map.py -
so this encoder just asks which lamps are lit, by name.

Splitting it here is what lets a DCS adapter light the same lamps without
fabricating BMS bitfields to satisfy this code.
"""

from typing import TYPE_CHECKING

from .base import CANEncoder

if TYPE_CHECKING:
    from .simulator_data import SimulatorData


class CautionPanelEncoder(CANEncoder):
    """
    Caution panel encoder.

    DBC Message: CAUTION_PANEL
    Signals: 32 positions, bit 31 is TEST mode
    """

    DBC_MESSAGE_NAME = "CAUTION_PANEL"

    # Physical panel layout, 8 rows x 4 columns (1A-8D).
    #
    # Two positions have no simulator source and light only in TEST MODE:
    #   NUCLEAR (18) - not modelled by BMS at all
    #   EEC (21)     - a real lamp, but BMS has no EEC condition. It was once
    #                  driven from the SEC mask, which lit SEC and EEC
    #                  together. It stays unmapped rather than borrowing
    #                  another light's bit.
    #
    # Bits 22, 26, 27, 29, 30 are blanks - no legend, but they do have LEDs,
    # so they light in TEST MODE too.
    PANEL_BITS: dict[str, int] = {
        # Row 1
        'FLCS FAULT': 0, 'ENGINE FAULT': 1, 'AVIONICS FAULT': 2, 'SEAT NOT ARMED': 3,
        # Row 2
        'ELEC SYS': 4, 'SEC': 5, 'EQUIP HOT': 6, 'NWS FAIL': 7,
        # Row 3
        'PROBE HEAT': 8, 'FUEL OIL HOT': 9, 'RADAR ALT': 10, 'ANTI SKID': 11,
        # Row 4
        'CADC': 12, 'INLET ICING': 13, 'IFF': 14, 'HOOK': 15,
        # Row 5
        'STORES CONFIG': 16, 'OVERHEAT': 17, 'NUCLEAR': 18, 'OXY LOW': 19,
        # Row 6
        'ATF NOT ENGAGED': 20, 'EEC': 21, 'CABIN PRESS': 23,
        # Row 7
        'FWD FUEL LOW': 24, 'BUC': 25,
        # Row 8
        'AFT FUEL LOW': 28,
    }

    # Panel bit -> DBC signal name. Reserved/blank bits are absent because the
    # DBC has no signal for them.
    BIT_TO_SIGNAL: dict[int, str] = {
        0: "FLCS_FAULT", 1: "ENGINE_FAULT", 2: "AVIONICS_FAULT", 3: "SEAT_NOT_ARMED",
        4: "ELEC_SYS", 5: "SEC", 6: "EQUIP_HOT", 7: "NWS_FAIL",
        8: "PROBE_HEAT", 9: "FUEL_OIL_HOT", 10: "RADAR_ALT", 11: "ANTI_SKID",
        12: "CADC", 13: "INLET_ICING", 14: "IFF", 15: "HOOK",
        16: "STORES_CONFIG", 17: "OVERHEAT", 18: "NUCLEAR", 19: "OXY_LOW",
        20: "ATF_NOT_ENGAGED", 21: "EEC", 23: "CABIN_PRESS",
        24: "FWD_FUEL_LOW", 25: "BUC", 28: "AFT_FUEL_LOW",
        31: "TEST_MODE",
    }

    TEST_MODE_BIT = 31

    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """
        Build the 32-bit caution bitfield from the lit lamp names.

        In TEST MODE only bit 31 is set - the panel firmware lights every
        position itself, including blanks and the two lamps with no simulator
        source. Sending individual bits as well would be redundant and would
        still miss those two.
        """
        caution_bits = 0

        if sim_data.caution_test_mode:
            caution_bits |= (1 << self.TEST_MODE_BIT)
        else:
            for name in sim_data.caution_lights:
                bit = self.PANEL_BITS.get(name)
                if bit is None:
                    # A simulator reporting a lamp this panel does not have is
                    # a mapping bug worth surfacing, not silently dropping.
                    raise KeyError(
                        f"Simulator reported unknown caution light {name!r}; "
                        f"known lights: {sorted(self.PANEL_BITS)}"
                    )
                caution_bits |= (1 << bit)

        return {
            signal: bool(caution_bits & (1 << bit))
            for bit, signal in self.BIT_TO_SIGNAL.items()
        }
