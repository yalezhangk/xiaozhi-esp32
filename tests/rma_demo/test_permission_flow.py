"""Exercise production permission transitions and actual local audio resources."""

from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BOARD = ROOT / "main/boards/alientek/atk-dnesp32s3"


def method(source: str, name: str, owner: str = "RmaPhase0Display") -> str:
    """Extract a production method and its nested callbacks."""
    marker = f"{owner}::{name}("
    start = source.rfind("\n", 0, source.index(marker)) + 1
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


class PermissionFlowTests(unittest.TestCase):
    def test_production_transitions_and_cleanup(self) -> None:
        compiler = ROOT / ".tmp/rma_cpp_tools/ziglang/zig.exe"
        self.assertTrue(compiler.is_file(), "RMA native Zig toolchain required")
        source = (BOARD / "rma_phase0.cc").read_text(encoding="utf-8")
        header = (BOARD / "rma_phase0.h").read_text(encoding="utf-8")
        field_marker = "    esp_timer_handle_t business_timer_"
        fields = field_marker + header.split(field_marker, 1)[1].split(
            "\n};", 1
        )[0]
        template = Path(__file__).with_name("permission_flow_probe.cc")
        harness = template.read_text(encoding="utf-8-sig")
        names = (
            "StartPermissionFlow", "PermissionTick", "FinishPermissionFlow",
            "HandleVoiceState",
        )
        methods = "\n".join(method(source, name) for name in names)
        audio = (ROOT / "main/audio/audio_service.cc").read_text(
            encoding="utf-8"
        )
        methods += "\n" + method(
            audio, "IsPlaybackDrainedLocked", "AudioService"
        ).replace("AudioService::", "Audio::")
        environment = os.environ.copy()
        environment["ZIG_GLOBAL_CACHE_DIR"] = str(ROOT / ".tmp/zig-global")
        environment["ZIG_LOCAL_CACHE_DIR"] = str(ROOT / ".tmp/zig-local")
        with tempfile.TemporaryDirectory(dir=ROOT / ".tmp") as temporary:
            folder = Path(temporary)
            translation = folder / "permission.cc"
            translation.write_text(
                harness.replace("// FIELDS", fields).replace(
                    "// METHODS", methods
                ),
                encoding="utf-8",
            )
            executable = folder / "permission.exe"
            compiled = subprocess.run(
                [
                    str(compiler), "c++", "-std=c++23", "-O0", "-g",
                    "-target", "x86-windows-gnu", str(translation),
                    "-o", str(executable),
                ],
                cwd=ROOT, env=environment, capture_output=True, text=True,
            )
            self.assertEqual(
                compiled.returncode, 0, compiled.stdout + compiled.stderr
            )
            executed = subprocess.run(
                [str(executable)], capture_output=True, text=True
            )
            self.assertEqual(
                executed.returncode, 0, executed.stdout + executed.stderr
            )

    def test_actual_rma_resources_with_production_demuxer(self) -> None:
        compiler = ROOT / ".tmp/rma_cpp_tools/ziglang/zig.exe"
        resources = BOARD / "permission_audio"
        for name in ("permission_checking.ogg", "permission_unregistered.ogg"):
            self.assertEqual(
                (ROOT / "output/tts" / name).read_bytes(),
                (resources / name).read_bytes(),
            )
        environment = os.environ.copy()
        environment["ZIG_GLOBAL_CACHE_DIR"] = str(ROOT / ".tmp/zig-global")
        environment["ZIG_LOCAL_CACHE_DIR"] = str(ROOT / ".tmp/zig-local")
        with tempfile.TemporaryDirectory(dir=ROOT / ".tmp") as temporary:
            folder = Path(temporary)
            (folder / "esp_log.h").write_text(
                "#pragma once\n#define ESP_LOGE(...) ((void)0)\n"
                "#define ESP_LOGW(...) ((void)0)\n"
                "#define ESP_LOGD(...) ((void)0)\n",
                encoding="utf-8",
            )
            executable = folder / "audio.exe"
            demux = ROOT / "main/audio/demuxer"
            fixture = Path(__file__).with_name("permission_audio_probe.cc")
            compiled = subprocess.run(
                [
                    str(compiler), "c++", "-std=c++23", "-O0",
                    "-target", "x86-windows-gnu", "-I", str(folder),
                    "-I", str(demux), str(fixture),
                    str(demux / "ogg_demuxer.cc"), "-o", str(executable),
                ],
                cwd=ROOT, env=environment, capture_output=True, text=True,
            )
            self.assertEqual(
                compiled.returncode, 0, compiled.stdout + compiled.stderr
            )
            played = subprocess.run(
                [
                    str(executable),
                    str(resources / "permission_checking.ogg"),
                    str(resources / "permission_unregistered.ogg"),
                    str(BOARD / "nameplate_auto.ogg"),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(
                played.returncode, 0, played.stdout + played.stderr
            )


if __name__ == "__main__":
    unittest.main()
