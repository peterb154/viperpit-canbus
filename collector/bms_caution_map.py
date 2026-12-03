"""
BMS lightbit masks -> caution panel light NAMES.

This is BMS-specific knowledge and lives on the BMS side of the simulator
interface. The encoder owns the other half of the mapping - light name to
physical panel position - because that is panel geometry and identical
whatever simulator is driving it.

Splitting it this way is what lets a DCS adapter light the same lamps without
inventing BMS bitfields to satisfy the encoder.

Every mask here was audited against the enums in lib/FlightData.h on
2026-08-31 and matches its BMS constant (CABIN PRESS -> CabinPress, and so
on). See test_every_caution_mask_exists_in_the_bms_header.
"""

from dataclasses import dataclass
from typing import Literal


@dataclass(frozen=True)
class BmsCautionMask:
    """One BMS condition that lights one caution lamp.

    name:   panel light name, must match CautionPanelEncoder.PANEL_BITS
    source: which BMS lightbits field to test
    mask:   the bit within that field
    """
    name: str
    source: Literal['lightBits', 'lightBits2', 'lightBits3']
    mask: int


# NOTE two positions are deliberately absent:
#
#   NUCLEAR (panel bit 18) - genuinely not modelled; no such bit exists in
#       any lightBits field in FlightData.h.
#   EEC (panel bit 21) - a real lamp on row 6, but BMS has no EEC condition.
#       It was previously driven from the SEC mask, which lit SEC and EEC
#       together. Left unmapped rather than borrowing another light's bit.
#
# Both light only in TEST MODE, which is correct behaviour.
BMS_CAUTION_MASKS: list[BmsCautionMask] = [
    # Row 1
    BmsCautionMask('FLCS FAULT',      'lightBits',  0x40000),
    BmsCautionMask('ENGINE FAULT',    'lightBits',  0x100000),
    BmsCautionMask('AVIONICS FAULT',  'lightBits',  0x800000),
    BmsCautionMask('SEAT NOT ARMED',  'lightBits2', 0x2000000),
    # Row 2
    BmsCautionMask('ELEC SYS',        'lightBits3', 0x400),
    BmsCautionMask('SEC',             'lightBits2', 0x400000),
    BmsCautionMask('EQUIP HOT',       'lightBits',  0x8),
    BmsCautionMask('NWS FAIL',        'lightBits',  0x10000000),
    # Row 3
    BmsCautionMask('PROBE HEAT',      'lightBits2', 0x1000000),
    BmsCautionMask('FUEL OIL HOT',    'lightBits2', 0x8000000),
    BmsCautionMask('RADAR ALT',       'lightBits',  0x1000000),
    BmsCautionMask('ANTI SKID',       'lightBits2', 0x10000000),
    # Row 4
    BmsCautionMask('CADC',            'lightBits3', 0x400000),
    BmsCautionMask('INLET ICING',     'lightBits3', 0x20000000),
    BmsCautionMask('IFF',             'lightBits',  0x2000000),
    BmsCautionMask('HOOK',            'lightBits',  0x8000000),
    # Row 5
    BmsCautionMask('STORES CONFIG',   'lightBits',  0x40),
    BmsCautionMask('OVERHEAT',        'lightBits',  0x200000),
    BmsCautionMask('OXY LOW',         'lightBits2', 0x800000),
    # Row 6
    BmsCautionMask('ATF NOT ENGAGED', 'lightBits3', 0x10000000),
    BmsCautionMask('CABIN PRESS',     'lightBits',  0x20000000),
    # Row 7
    BmsCautionMask('FWD FUEL LOW',    'lightBits2', 0x40000),
    BmsCautionMask('BUC',             'lightBits2', 0x4000000),
    # Row 8
    BmsCautionMask('AFT FUEL LOW',    'lightBits2', 0x80000),
]

# More active lightbits than this means the MAL & IND LTS test switch is
# pressed. BMS exposes no explicit flag, so it has to be inferred; 40 is well
# above any plausible real fault count and well below an all-bits test.
BMS_TEST_MODE_BIT_THRESHOLD = 40
