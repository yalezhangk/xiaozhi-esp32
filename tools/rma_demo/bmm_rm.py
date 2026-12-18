"""BMM_RM point definitions and deterministic demonstration action data.

Register addresses describe the source table; this module does not read Modbus.
All thresholds and waveform shapes below are demonstration choices, not ratings.
"""

from __future__ import annotations

import math
from typing import Literal

from pydantic import BaseModel, ConfigDict, Field, model_validator

REGISTER_FIELDS: dict[str, tuple[int, str, str, int]] = {
    "opening_speed_deg_ms": (6800, "INT", "°/ms", 10),
    "closing_speed_deg_ms": (6801, "INT", "°/ms", 10),
    "opening_time_ms": (6802, "INT", "ms", 10),
    "closing_time_ms": (6803, "INT", "ms", 10),
    "gap_deg": (6804, "INT", "°", 10),
    "opening_overshoot_deg": (6805, "INT", "°", 10),
    "opening_rebound_deg": (6806, "INT", "°", 10),
    "total_travel_deg": (6807, "INT", "°", 10),
}

STATUS_POINTS: dict[str, tuple[int, int, str]] = {
    "closed": (2, 1758, "UINT"),
    "open": (2, 1759, "UINT"),
    "charged": (2, 1760, "UINT"),
    "uncharged": (2, 1761, "UINT"),
    "device_type_code": (3, 4300, "UINT"),
    "rated_motor_voltage_code": (3, 4301, "UINT"),
    "motor_count": (3, 5750, "INT"),
    "motor_duration_ms": (3, 5751, "INT"),
    "motor_average_ma": (3, 5752, "INT"),
    "motor_maximum_ma": (3, 5753, "INT"),
    "charging_count": (3, 5755, "UINT"),
    "opening_count": (3, 5756, "UINT"),
    "closing_count": (3, 5757, "UINT"),
    "opening_coil_count": (3, 6750, "INT"),
    "opening_coil_duration_ms": (3, 6751, "INT"),
    "opening_coil_average_ma": (3, 6752, "INT"),
    "opening_coil_maximum_ma": (3, 6753, "INT"),
    "closing_coil_count": (3, 7750, "INT"),
    "closing_coil_duration_ms": (3, 7751, "INT"),
    "closing_coil_average_ma": (3, 7752, "INT"),
    "closing_coil_maximum_ma": (3, 7753, "INT"),
}

DEVICE_TYPES = {1: "RM AirSeT V", 2: "RM AirSeT C", 3: "RM6SeT B",
                4: "RM6 SeT I", 5: "RM6 B", 6: "RM6 I"}
RATED_MOTOR_VOLTAGES = {1: "DC24V", 2: "DC48V", 3: "DC110V",
                        4: "DC220V", 5: "AC110V", 6: "AC220V"}

# Demonstration scenario switch only; the point table supplies no alarm limit.
DEMO_BREAKER_CLOSE_WARNING_MS = 55.0
DEMO_DEVICE_TYPE_CODE = 1
DEMO_RATED_MOTOR_VOLTAGE_CODE = 3

CURVES: dict[str, tuple[tuple[tuple[int, int], ...], int, int, str]] = {
    "motor_current_ma": (((5000, 90), (5090, 110), (5200, 110),
                          (5310, 110), (5420, 110), (5530, 110),
                          (5640, 110)), 750, 9408, "mA"),
    "opening_coil_current_ma": (((6000, 100), (6100, 100), (6200, 110),
                                 (6310, 110), (6420, 110), (6530, 110),
                                 (6640, 110)), 750, 228, "mA"),
    "closing_coil_current_ma": (((7000, 100), (7100, 100), (7200, 110),
                                 (7310, 110), (7420, 110), (7530, 110),
                                 (7640, 110)), 750, 456, "mA"),
    "opening_angle_deg": (((7770, 110), (7880, 110), (7990, 110)),
                          330, 250, "°"),
    "closing_angle_deg": (((8100, 100), (8200, 100), (8300, 100)),
                          300, 250, "°"),
}


class Action(BaseModel):
    model_config = ConfigDict(extra="forbid")

    action: Literal["open", "close"]
    device_type_code: int = Field(ge=1, le=6)
    device_type: str
    rated_motor_voltage_code: int = Field(ge=1, le=6)
    rated_motor_voltage: str
    configuration_source: Literal["DEMO_UNCONFIRMED"]
    breaker: Literal["open", "closed"]
    charged: bool
    opening_count: int = Field(ge=0)
    closing_count: int = Field(ge=0)
    charging_count: int = Field(ge=0)
    opening_coil_count: int = Field(ge=0)
    closing_coil_count: int = Field(ge=0)
    motor_count: int = Field(ge=0)
    mechanical: dict[str, float]
    currents: dict[str, dict[str, float | int]]

    @model_validator(mode="after")
    def consistent(self) -> Action:
        if self.breaker != ("open" if self.action == "open" else "closed"):
            raise ValueError("Action and breaker state differ")
        if self.opening_count != self.opening_coil_count:
            raise ValueError("Opening action and coil counts differ")
        if self.closing_count != self.closing_coil_count:
            raise ValueError("Closing action and coil counts differ")
        if self.charging_count != self.motor_count:
            raise ValueError("Charging action and motor counts differ")
        return self


def engineering_value(raw: int) -> float:
    """Convert a register marked ×10 to its engineering value once."""
    return raw / 10


def action_data(action: Literal["open", "close"], number: int,
                abnormal: bool = False) -> Action:
    openings = 600 + (number + 1) // 2
    closings = 600 + number // 2
    raw = {
        "opening_speed_deg_ms": 13,
        "closing_speed_deg_ms": 9 if abnormal else 12,
        "opening_time_ms": 340,
        "closing_time_ms": 610 if abnormal else 410,
        "gap_deg": 420,
        "opening_overshoot_deg": 18,
        "opening_rebound_deg": 12 if abnormal else 5,
        "total_travel_deg": 440,
    }
    mechanical = {key: engineering_value(value) for key, value in raw.items()}
    currents = {
        "opening_coil": {"count": openings, "duration_ms": 62,
                         "average_ma": 1680, "maximum_ma": 3200},
        "closing_coil": {"count": closings, "duration_ms": 86,
                         "average_ma": 1850, "maximum_ma": 3700 if abnormal else 3500},
        "motor": {"count": closings, "duration_ms": 2800,
                  "average_ma": 1250, "maximum_ma": 2400},
    }
    return Action(action=action, device_type_code=DEMO_DEVICE_TYPE_CODE,
                  device_type=DEVICE_TYPES[DEMO_DEVICE_TYPE_CODE],
                  rated_motor_voltage_code=DEMO_RATED_MOTOR_VOLTAGE_CODE,
                  rated_motor_voltage=RATED_MOTOR_VOLTAGES[
                      DEMO_RATED_MOTOR_VOLTAGE_CODE],
                  configuration_source="DEMO_UNCONFIRMED",
                  breaker="open" if action == "open" else "closed",
                  charged=action == "close", opening_count=openings,
                  closing_count=closings, charging_count=closings,
                  opening_coil_count=openings, closing_coil_count=closings,
                  motor_count=closings, mechanical=mechanical, currents=currents)


def waveform(kind: str, action: Action) -> list[int]:
    """Generate smooth, event-bound samples in the point table's native units."""
    _, count, interval_us, _ = CURVES[kind]
    samples: list[int] = []
    for index in range(count):
        time_ms = index * interval_us / 1000
        if kind.endswith("angle_deg"):
            duration = action.mechanical[
                "opening_time_ms" if action.action == "open" else "closing_time_ms"
            ]
            progress = min(1.0, time_ms / duration)
            smooth = progress * progress * (3 - 2 * progress)
            angle = action.mechanical["total_travel_deg"] * smooth
            if kind == "opening_angle_deg" and progress > 0.9:
                angle += action.mechanical["opening_overshoot_deg"] * math.sin(
                    math.pi * (progress - 0.9) / 0.1) ** 2
            samples.append(round(angle * 10))
        else:
            channel = "motor" if kind.startswith("motor") else (
                "opening_coil" if kind.startswith("opening") else "closing_coil")
            duration = float(action.currents[channel]["duration_ms"])
            peak = float(action.currents[channel]["maximum_ma"])
            progress = time_ms / duration
            envelope = math.sin(math.pi * min(1.0, progress)) ** 2 if progress < 1 else 0
            samples.append(round(peak * envelope))
    return samples
