"""Validate the phase-0 fixture or capture allowlisted serial evidence without reset."""

from __future__ import annotations

import argparse
import logging
import time
from pathlib import Path
from typing import Literal

import serial
from pydantic import BaseModel, ConfigDict, Field, ValidationError

LOGGER = logging.getLogger(__name__)


class Fixture(BaseModel):
    model_config = ConfigDict(extra="forbid", strict=True, allow_inf_nan=False)

    schema_version: Literal[1]
    dataset_version: Literal["phase0-01"]
    device_id: Literal["RM AirSet-AH01"]
    scene_id: Literal["thermal"]
    snapshot_id: Literal["phase0-fixed"]
    demo: Literal[True]
    point_id: Literal["T03"]
    as_of: int = Field(ge=1, le=4102444800)
    temperature_c: float = Field(ge=-50, le=200)
    ambient_c: float = Field(ge=-50, le=100)


class CaptureConfig(BaseModel):
    port: str = Field(pattern=r"^COM[1-9][0-9]*$")
    seconds: int = Field(ge=1, le=55)


def validate_fixture(path: Path) -> Fixture:
    payload = path.read_bytes()
    if not 0 < len(payload) <= 2048:
        raise ValueError("Fixture must be 1..2048 bytes")
    return Fixture.model_validate_json(payload)


def capture(config: CaptureConfig, destination: Path) -> None:
    # Set modem lines before open; never send reset sequences or serial commands.
    port = serial.Serial()
    port.port = config.port
    port.baudrate = 115200
    port.timeout = 1
    port.dtr = False
    port.rts = False
    allowed = ("Application:", "SystemInfo:", "AudioService:", "MCP:", "RmaPhase0:")
    count = 0
    try:
        port.open()
        deadline = time.monotonic() + config.seconds
        with destination.open("x", encoding="utf-8") as evidence:
            evidence.write(f"port={config.port} baud=115200 seconds={config.seconds}\n")
            while time.monotonic() < deadline:
                line = port.readline().decode("utf-8", errors="replace").strip()
                if not any(tag in line for tag in allowed):
                    continue
                if any(word in line.lower() for word in ("token", "password", "authorization")):
                    continue
                evidence.write(line + "\n")
                evidence.flush()
                count += 1
    finally:
        port.close()
    LOGGER.info("Captured %d allowlisted lines to %s", count, destination)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    fixture = commands.add_parser("validate")
    fixture.add_argument("path", type=Path)
    recorder = commands.add_parser("capture")
    recorder.add_argument("--port", default="COM11")
    recorder.add_argument("--seconds", type=int, default=55)
    recorder.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == "validate":
            data = validate_fixture(args.path)
            LOGGER.info("Valid DEMO fixture: %s %.1f C, rise %.1f K, snapshot=%s",
                        data.point_id, data.temperature_c,
                        data.temperature_c - data.ambient_c, data.snapshot_id)
        else:
            capture(CaptureConfig(port=args.port, seconds=args.seconds), args.output)
    except (OSError, ValueError, ValidationError, serial.SerialException):
        LOGGER.exception("Phase-0 probe failed")
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    raise SystemExit(main())
