"""Capture bounded, allowlisted PIX evidence; optional reset captures startup."""

from __future__ import annotations

import argparse
import logging
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path

import serial
from pydantic import BaseModel, Field

LOGGER = logging.getLogger(__name__)


class CaptureConfig(BaseModel):
    port: str = Field(pattern=r"^COM[1-9][0-9]*$")
    seconds: int = Field(ge=1, le=900)
    reset: bool = False


def capture(config: CaptureConfig, destination: Path) -> None:
    markers = (
        "PixUI:",
        "PixData:",
        "PixPhase0:",
        "app_init:",
        "Loaded app from partition",
        "MCP:",
        "SystemInfo:",
        "Application: STATE:",
        "StateMachine:",
        "WifiBoard: Starting WiFi connection attempt",
        "WifiBoard: WiFi connection timeout",
        "WifiBoard: EnterWifiConfigMode called",
        "WifiBoard: WiFi config mode entered",
        "WifiBoard: WiFi config mode exited",
        "WifiBoard: DHCP",
        "WifiStation: No AP",
        "WifiStation: No more AP",
        "WifiStation: Scanning",
        "WifiStation: Saved-channel scan failed",
        "WifiStation: WiFi disconnected, reason:",
        "WifiStation: Found AP:",
        "WifiStation: Got IP",
        "Application: >>",
        "Application: <<",
        "Guru Meditation",
        "Backtrace:",
        "stack overflow",
        "Stack overflow",
        "abort() was called",
    )
    port = serial.Serial(port=None, baudrate=115200, timeout=0.25)
    port.port, port.dtr, port.rts = config.port, False, False
    count = 0
    try:
        with destination.open("x", encoding="utf-8") as output:
            started = datetime.now(timezone(timedelta(hours=8))).isoformat()
            output.write(
                f"start={started} port={config.port} baud=115200 reset={config.reset}\n"
            )
            port.open()
            if config.reset:
                port.rts = True
                time.sleep(0.12)
                port.reset_input_buffer()
                port.rts = False
            deadline = time.monotonic() + config.seconds
            pending = b""
            while time.monotonic() < deadline:
                pending += port.read(min(max(port.in_waiting, 1), 4096))
                while b"\n" in pending:
                    raw, pending = pending.split(b"\n", 1)
                    line = raw.decode("utf-8", errors="replace").strip()
                    # Keep event evidence without exposing private network identifiers.
                    if "WifiStation: Found AP:" in line:
                        line = (
                            line.split("Found AP:", 1)[0]
                            + "Found AP: <REDACTED>"
                        )
                    if "WifiStation: Got IP" in line:
                        line = line.split("Got IP", 1)[0] + "Got IP <REDACTED>"
                    if not any(marker in line for marker in markers):
                        continue
                    if any(
                        word in line.lower()
                        for word in (
                            "password",
                            "token",
                            "authorization",
                            "secret",
                        )
                    ):
                        continue
                    output.write(line + "\n")
                    output.flush()
                    count += 1
                if len(pending) > 8192:
                    pending = b""
                    LOGGER.warning(
                        "Discarded oversized unterminated serial line"
                    )
    finally:
        port.close()
    LOGGER.info("Captured %d allowlisted lines to %s", count, destination)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="COM11")
    parser.add_argument("--seconds", type=int, default=55)
    parser.add_argument("--reset", action="store_true")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        capture(
            CaptureConfig(
                port=args.port, seconds=args.seconds, reset=args.reset
            ),
            args.output,
        )
    except (OSError, ValueError, serial.SerialException):
        LOGGER.exception("PIX capture failed")
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO)
    raise SystemExit(main())
