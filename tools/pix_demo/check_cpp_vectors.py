"""Use the existing cross compiler to evaluate snapshot vectors at compile time."""

from __future__ import annotations

import argparse
import logging
import shutil
import subprocess
from pathlib import Path

from contract import ROOT, read_json

LOGGER = logging.getLogger(__name__)


def check(root: Path, compiler: str, output: Path) -> None:
    config = read_json(root / "config/settings.json")
    fields = [
        item["name"]
        for item in read_json(root / "config/schema.json")["modules"][
            "thermal"
        ]
    ]
    vectors = read_json(root / "golden_vectors.json")
    header = ROOT / "main/boards/alientek/atk-dnesp32s3/pix_snapshot.h"
    source = [
        f'#include "{header.as_posix()}"',
        "#include <array>",
        "constexpr bool Check(std::array<int32_t, 120> input,",
        "                     std::array<int32_t, 120> expected, unsigned seed, unsigned tick) {",
        "  if (!pix_demo::ApplyThermalTick(input.data(), input.size(), seed, tick)) return false;",
        "  for (unsigned i = 0; i < 120; ++i) if (input[i] != expected[i]) return false;",
        "  return true;",
        "}",
    ]
    for vector in vectors:
        baseline = read_json(
            root / "scenarios" / vector["scene_id"] / "baseline.json"
        )
        before = ",".join(
            str(baseline["data"]["thermal"][key]) for key in fields
        )
        after = ",".join(str(vector["data"]["thermal"][key]) for key in fields)
        source.append(
            f"static_assert(Check({{{before}}}, {{{after}}}, "
            f'{config["seed"]}U, {vector["snapshot_id"]}U), "snapshot mismatch");'
        )
    source.extend(
        [
            "constexpr bool Missing() {",
            "  int32_t input[120] = {};",
            "  input[0] = INT32_MIN; input[2] = INT32_MIN; input[5] = INT32_MIN;",
            "  return pix_demo::ApplyThermalTick(input, 120, 2147483647U, 65535U)",
            "    && input[0] == INT32_MIN && input[2] == INT32_MIN && input[5] == INT32_MIN",
            "    && !pix_demo::ApplyThermalTick(input, 120, 1U, 65536U)",
            "    && !pix_demo::ApplyThermalTick(input, 119, 1U, 0U);",
            "}",
            'static_assert(Missing(), "missing/boundary mismatch");',
        ]
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("\n".join(source) + "\n", encoding="utf-8")
    subprocess.run(
        [
            compiler,
            "-std=c++17",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsyntax-only",
            str(output),
        ],
        check=True,
    )
    LOGGER.info(
        "PASS: %d C++ compile-time thermal vectors, missing and boundaries; not hardware execution",
        len(vectors),
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument(
        "--compiler", default=shutil.which("xtensa-esp32s3-elf-g++")
    )
    parser.add_argument(
        "--output", type=Path, default=ROOT / ".tmp/pix_cpp_vectors.cc"
    )
    args = parser.parse_args()
    try:
        if not args.compiler:
            raise ValueError(
                "Source the existing ESP-IDF environment or provide --compiler"
            )
        check(args.root, args.compiler, args.output)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError):
        LOGGER.exception("C++ snapshot check failed")
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s"
    )
    raise SystemExit(main())
