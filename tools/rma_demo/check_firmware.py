"""Check the built app contains the exact minimal fallback, not RMA BIN headers."""

from __future__ import annotations

import argparse
import logging
from pathlib import Path

from contract import HEADER, MAGIC, digest, read_json, write_json
from validate_dataset import require

LOGGER = logging.getLogger(__name__)


def contains_history_header(app: bytes) -> bool:
    """Allow the reader's magic constant; reject an actual schema-1 BIN header."""
    offset = 0
    while (offset := app.find(MAGIC, offset)) >= 0:
        if len(app) - offset >= HEADER.size:
            _, version, width, size, start, interval, count = (
                HEADER.unpack_from(app, offset)
            )
            if (
                version == 1
                and width in (5, 6, 7, 15, 18, 30, 120)
                and size == width * 4
                and start > 0
                and interval in (900, 86400)
                and 0 < count < 20000
            ):
                return True
        offset += len(MAGIC)
    return False


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", type=Path, required=True)
    parser.add_argument("--fallback", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        app = args.app.read_bytes()
        fallback = args.fallback.read_bytes().strip()
        data = read_json(args.fallback)
        require(
            data["scene_id"] == "normal"
            and data["status"] == "fallback"
            and data["history_available"] is False
            and len(data["temperatures_c_x10"]) == 3,
            "Not a minimal normal fallback",
        )
        require(
            fallback in app, "Exact fallback JSON is absent from app binary"
        )
        require(
            not contains_history_header(app),
            "RMA history BIN header found in app binary",
        )
        report = {
            "app_bytes": len(app),
            "app_sha256": digest(args.app),
            "fallback_bytes": len(fallback),
            "fallback_present": True,
            "rma_bin_header_present": False,
            "parser_magic_constants": app.count(MAGIC),
            "hardware_test": "NOT RUN",
        }
        write_json(args.output, report)
        LOGGER.info(
            "PASS: exact %d-byte fallback linked, no RMA history BIN header; app=%d bytes",
            len(fallback),
            len(app),
        )
    except (OSError, ValueError, KeyError):
        LOGGER.exception("Firmware resource check failed")
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s"
    )
    raise SystemExit(main())
