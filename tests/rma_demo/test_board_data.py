"""Execute the firmware C++ data layer against real version packages on Windows."""

from __future__ import annotations

import contextlib
import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from typing import Any, Iterator

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/rma_demo"))

from contract import (
    HEADER,
    MISSING,
    json_bytes,
    load_config,
    read_bin,
    read_json,
    schemas,
)
from package_tools import install
from check_firmware import contains_history_header
from contract import write_json
from generate_data import generate
from contract import DemoConfig, snapshot

CONFIG = load_config(ROOT / "tools/rma_demo/demo_config.json")
SOURCE = Path(os.environ.get(
    "RMA_DATASET_ROOT",
    ROOT / "dist/rma_demo_tf/rma_demo/versions" / CONFIG.dataset_version,
))
PROBE = Path(
    os.environ.get("RMA_DATA_PROBE", ROOT / ".tmp/rma_data_probe.exe")
)


class Probe:
    def __init__(self, root: Path, fast: bool = False,
                 rolling: bool = False) -> None:
        self.calls = 0
        self.max_raw_bytes = 0
        self.max_wrapped_bytes = 0
        self.timings: dict[str, float] = {}
        self.process = subprocess.Popen(
            [str(PROBE), str(root),
             *(["--fast"] if fast else ["--rolling"] if rolling else [])],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            bufsize=1,
        )

    def query(self, tool: str, **parameters: Any) -> dict[str, Any]:
        assert self.process.stdin is not None
        assert self.process.stdout is not None
        start = time.perf_counter()
        self.process.stdin.write(
            json.dumps({"tool": tool} | parameters) + "\n"
        )
        self.process.stdin.flush()
        result = self.process.stdout.readline()
        if not result:
            raise RuntimeError(f"C++ runner exited with {self.process.poll()}")
        if len(result.encode("utf-8")) > 6145:
            raise AssertionError("C++ result exceeds the MCP payload budget")
        self.calls += 1
        self.max_raw_bytes = max(
            self.max_raw_bytes, len(result.rstrip("\n").encode("utf-8"))
        )
        wrapped = {
            "content": [{"type": "text", "text": result.rstrip("\n")}],
            "isError": False,
        }
        self.max_wrapped_bytes = max(
            self.max_wrapped_bytes, len(json_bytes(wrapped))
        )
        self.timings[tool] = max(
            self.timings.get(tool, 0), time.perf_counter() - start
        )
        return json.loads(result)

    def close(self) -> None:
        if self.process.stdin:
            self.process.stdin.close()
        self.process.wait(timeout=10)
        if self.process.stdout:
            self.process.stdout.close()
        if self.process.stderr:
            error = self.process.stderr.read()
            self.process.stderr.close()
            if self.process.returncode:
                raise RuntimeError(error)


@unittest.skipUnless(PROBE.exists(), "Build the native C++ data runner first")
class BoardDataTests(unittest.TestCase):
    def test_maintenance_advice_returns_current_alarm_and_separate_records(self) -> None:
        for scene in CONFIG.scene_ids:
            for language in ("zh-CN", "en"):
                with self.subTest(scene=scene, language=language):
                    alarms = self.probe.query(
                        "get_alarms", scene=scene, language=language,
                        status="active", tick=5,
                    )
                    advice = self.probe.query(
                        "get_alarms", section="maintenance", scene=scene,
                        language=language, tick=5,
                    )
                    self.assertEqual(advice["status"], "ok", advice)
                    data = advice["data"]
                    self.assertEqual(data["events"], alarms["data"]["events"])
                    self.assertEqual(data["health"], {"index": 97 if scene == "thermal" else 98,
                                                       "status": "normal"})
                    self.assertEqual(len(data["operation_events"]), 2)
                    self.assertTrue(all(
                        item["kind"] == "maintenance"
                        for item in data["maintenance_records"]["events"]
                    ))
                    if scene == "thermal":
                        event = data["events"][0]
                        self.assertEqual(event["kind"], "alarm")
                        self.assertEqual(event["data"]["severity"], "warning")
                        self.assertEqual(event["data"]["field"], "C.mean_24h_pc")
                        self.assertTrue(event["data"]["recommendation"])
                        specific = self.probe.query(
                            "get_alarms", section="maintenance", event_id=event["id"],
                            language=language, tick=5,
                        )
                        self.assertEqual(specific["status"], "ok", specific)
                        self.assertEqual(specific["data"]["events"], [event])

    def test_maintenance_advice_preserves_alarm_filters_and_pagination(self) -> None:
        for status in ("active", "recovered", "all"):
            for cursor in (0, 1):
                with self.subTest(status=status, cursor=cursor):
                    extra = {"status": status, "cursor": cursor, "limit": 1,
                             "module": "thermal", "tick": 5}
                    alarms = self.probe.query("get_alarms", **extra)
                    advice = self.probe.query(
                        "get_alarms", section="maintenance", **extra
                    )
                    self.assertEqual(advice["status"], "ok", advice)
                    self.assertEqual(advice["data"]["events"], alarms["data"]["events"])
                    self.assertEqual(advice["data"]["next_cursor"],
                                     alarms["data"]["next_cursor"])

    def test_solution_returns_six_confirmed_categories_without_models(self) -> None:
        expected = {
            "thermal", "environment", "gas", "breaker", "pd", "electrical"
        }
        for scene in CONFIG.scene_ids:
            for language in ("zh-CN", "en"):
                with self.subTest(scene=scene, language=language):
                    result = self.probe.query(
                        "get_asset", section="solution", scene=scene,
                        language=language,
                    )
                    self.assertEqual(result["status"], "ok", result)
                    modules = result["data"]["modules"]
                    self.assertEqual(len(modules), 6)
                    self.assertEqual({item["id"] for item in modules}, expected)
                    for module in modules:
                        self.assertEqual(module["selection_status"], "CONFIRMED")
                        for field in (
                            "suggested_model", "installation_status", "installed_model"
                        ):
                            self.assertNotIn(field, module)
                    thermal = next(item for item in modules if item["id"] == "thermal")
                    self.assertEqual(thermal["zh-CN"], "测温监测")
                    self.assertEqual(thermal["en"], "Temperature monitoring")

    def test_pd_warning_matches_live_event_in_both_languages(self) -> None:
        history = self.probe.query("get_history", module="pd", period="24h")["data"]
        self.assertEqual(history["series"][0]["metric"], "C.mean_24h_pc")
        self.assertGreater(history["series"][0]["mean"], 200)
        for language in ("zh-CN", "en"):
            for tick in (0, 1, 42, 100, 500, CONFIG.max_tick):
                pd = self.probe.query("get_pd", tick=tick, language=language)["data"]
                overview = self.probe.query("get_overview", tick=tick, language=language)["data"]
                events = self.probe.query("get_alarms", status="active", tick=tick, language=language)["data"]["events"]
                self.assertEqual(len(events), 1)
                event = events[0]["data"]
                self.assertEqual((event["field"], event["severity"], event["unit"]),
                                 ("C.mean_24h_pc", "warning", "pC"))
                self.assertEqual(event["value"], pd["C.mean_24h_pc"])
                self.assertEqual(event["threshold"], pd["mean_warning_threshold_pc"])
                baseline = read_json(SOURCE / "scenarios/thermal/baseline.json")
                self.assertEqual(event["last_observed_at"], baseline["as_of"] + tick * CONFIG.tick_seconds)
                self.assertEqual(overview["active_alarms"][0]["value"], event["value"])
                self.assertEqual((overview["active_warning_count"], overview["active_alarm_count"]), (1, 0))
                self.assertEqual(overview["operating_status"], "normal")
                self.assertEqual(overview["health"], {"index": 97, "status": "normal"})
                self.assertEqual([pd[f"{phase}.mean_status"] for phase in "ABC"],
                                 ["normal", "normal", "warning"])

    def test_overall_status_preserves_non_normal_health(self) -> None:
        relative = "scenarios/thermal/baseline.json"
        baseline = read_json(SOURCE / relative)
        for status, index in (("warning", 85), ("alarm", 70), ("severe", 60)):
            with self.subTest(status=status):
                baseline["health"] = {"index": index, "status": status}
                with self.change(relative, json_bytes(baseline), rehash=True):
                    self.assertTrue(self.probe.query("__reload")["ready"])
                    overview = self.probe.query(
                        "get_overview", scene="thermal", tick=4
                    )
                    self.assertEqual(overview["status"], "ok", overview)
                    data = overview["data"]
                    self.assertEqual(data["operating_status"], status)
                    self.assertEqual(data["health"], baseline["health"])
                    self.assertEqual(data["active_warning_count"], 1)
                    self.assertEqual(data["active_alarm_count"], 0)
                    self.assertEqual(
                        data["active_alarms"][0]["field"], "C.mean_24h_pc"
                    )

    def test_three_cable_points_match_overview_and_pd_warning(self) -> None:
        overview = self.probe.query("get_overview", scene="thermal", tick=42)
        thermal = self.probe.query("get_thermal", scene="thermal", point="all", tick=42)
        alarms = self.probe.query("get_alarms", scene="thermal", status="active", tick=42)
        history = self.probe.query(
            "get_history", scene="thermal", module="thermal",
            metric="temperature_c", point="cable", period="24h",
        )
        self.assertEqual([item["point_id"] for item in thermal["data"]["points"]],
                         ["T01", "T02", "T03"])
        self.assertEqual(thermal["data"]["highest_point_id"], overview["data"]["highest_point_id"])
        self.assertTrue(all(point["status"] == "normal" for point in thermal["data"]["points"]))
        self.assertEqual(overview["data"]["active_alarm_count"], 0)
        self.assertEqual(overview["data"]["active_warning_count"], 1)
        self.assertEqual(overview["data"]["health"], {"index": 97, "status": "normal"})
        self.assertEqual(
            {item["data"]["severity"] for item in alarms["data"]["events"]},
            {"warning"},
        )
        self.assertEqual(
            {item["data"]["field"] for item in alarms["data"]["events"]},
            {"C.mean_24h_pc"},
        )
        self.assertEqual(
            {item["data"]["unit"] for item in alarms["data"]["events"]},
            {"pC"},
        )
        self.assertTrue(all(item["data"]["possible_cause"] for item in alarms["data"]["events"]))
        self.assertEqual(len(history["data"]["series"]), 3)

    @classmethod
    def setUpClass(cls) -> None:
        cls.temporary = tempfile.TemporaryDirectory(dir=ROOT / ".tmp")
        cls.card = Path(cls.temporary.name) / "rma_demo"
        cls.version = install(SOURCE, cls.card)
        (cls.card / "CURRENT").write_text(
            CONFIG.dataset_version + "\n", encoding="ascii"
        )
        cls.probe = Probe(cls.card)

    @classmethod
    def tearDownClass(cls) -> None:
        write_json(
            ROOT / ".tmp/rma-phase2-native-metrics.json",
            {
                "native_windows_only": True,
                "calls": cls.probe.calls,
                "max_result_bytes": cls.probe.max_raw_bytes,
                "max_mcp_content_bytes": cls.probe.max_wrapped_bytes,
                "maximum_seconds_by_tool": cls.probe.timings,
                "hardware_timing_and_memory": "NOT RUN",
            },
        )
        cls.probe.close()
        cls.temporary.cleanup()

    @contextlib.contextmanager
    def change(
        self, relative: str, data: bytes, rehash: bool = False
    ) -> Iterator[None]:
        target = self.version / relative
        original = target.read_bytes()
        manifest_file = self.version / "manifest.json"
        manifest_bytes = manifest_file.read_bytes()
        target.write_bytes(data)
        if rehash and relative != "manifest.json":
            manifest = json.loads(manifest_bytes)
            manifest["files"][relative].update(
                sha256=hashlib.sha256(data).hexdigest(),
                bytes=len(data),
            )
            manifest_file.write_bytes(json_bytes(manifest))
        try:
            yield
        finally:
            target.write_bytes(original)
            manifest_file.write_bytes(manifest_bytes)
            self.assertTrue(self.probe.query("__reload")["ready"])

    def test_fast_start_checks_home_before_background_package(self) -> None:
        probe = Probe(self.card, fast=True)
        try:
            initial = probe.query("__validation")
            self.assertTrue(initial["ready"])
            self.assertTrue(initial["pending"])
            self.assertLess(initial["hash_calls"], 10)
            self.assertEqual(probe.query("get_overview")["status"], "ok")
            while probe.query("__validation")["pending"]:
                self.assertTrue(probe.query("__validation", step=True)["ready"])
            self.assertFalse(probe.query("__validation")["pending"])
        finally:
            probe.close()

    def test_01_current_five_modules_and_two_scenes(self) -> None:
        for scene in CONFIG.scene_ids:
            baseline = read_json(
                SOURCE / "scenarios" / scene / "baseline.json"
            )
            for language in ("zh-CN", "en"):
                overview = self.probe.query(
                    "get_overview", scene=scene, language=language
                )
                self.assertEqual(overview["status"], "ok", overview)
                self.assertEqual(
                    overview["data"]["health"], baseline["health"]
                )
                self.assertEqual(
                    overview["data"]["operating_status"], baseline["health"]["status"]
                )
                self.assertEqual(
                    overview["data"]["positions"], baseline["positions"]
                )
                self.assertEqual(
                    overview["passport"]["status"], "static_entry"
                )
                self.assertEqual(
                    overview["passport"]["url"],
                    "http://106.15.190.13:8080/nameplate/rma/",
                )
                for tool, module, extra in (
                    ("get_environment", "environment", {}),
                    ("get_pd", "pd", {}),
                    ("get_protection", "electrical", {}),
                ):
                    result = self.probe.query(
                        tool, scene=scene, language=language, **extra
                    )
                    self.assertEqual(result["status"], "ok", result)
                    if tool == "get_protection":
                        self.assertEqual(
                            result["data"]["configured_functions"],
                            ["50/51", "50N/51N"],
                        )
                        self.assertTrue(result["data"]["read_only"])
                    for metric in schemas()[module]:
                        expected = (
                            baseline["data"][module][metric.name]
                            / metric.scale
                        )
                        self.assertAlmostEqual(
                            result["data"][metric.name], expected, places=8
                        )
                        self.assertEqual(
                            result["data"]["units"][metric.name], metric.unit
                        )
            for tick in (1, 42, CONFIG.max_tick):
                expected = snapshot(baseline, CONFIG, tick, "zh-CN")
                for tool, module in (("get_environment", "environment"),
                                     ("get_pd", "pd")):
                    result = self.probe.query(tool, scene=scene, tick=tick)
                    self.assertEqual(result["status"], "ok", result)
                    for metric in schemas()[module]:
                        self.assertAlmostEqual(
                            result["data"][metric.name],
                            expected["data"][module][metric.name] / metric.scale,
                            places=8,
                        )
            phase_b = self.probe.query("get_pd", scene=scene, point="B", tick=42)
            self.assertEqual(phase_b["status"], "ok", phase_b)
            self.assertIn("B.mean_24h_pc", phase_b["data"])
            self.assertIn("B.peak_24h_pc", phase_b["data"])
            self.assertNotIn("A.mean_24h_pc", phase_b["data"])
            self.assertNotIn("C.mean_24h_pc", phase_b["data"])

    def test_gas_tool_matches_overview_and_history(self) -> None:
        baseline = read_json(SOURCE / "scenarios/normal/baseline.json")
        for tick in (0, 42, CONFIG.max_tick):
            expected = snapshot(baseline, CONFIG, tick, "zh-CN")["data"]["gas"]
            gas = self.probe.query("get_gas_pressure_status", scene="normal", tick=tick)
            overview = self.probe.query("get_overview", scene="normal", tick=tick)
            self.assertEqual(gas["status"], "ok", gas)
            self.assertEqual(gas["data"], overview["data"]["gas"])
            self.assertEqual(gas["data"]["gas_status"], "normal")
            for field in schemas()["gas"][:-1]:
                self.assertAlmostEqual(
                    gas["data"][field.name], expected[field.name] / field.scale
                )
        history = self.probe.query(
            "get_history", scene="normal", module="gas",
            metric="gas_pressure_p20", period="24h"
        )
        self.assertEqual(history["status"], "ok", history)

    def test_bmm_rm_sections_share_event_bound_values(self) -> None:
        baseline = read_json(SOURCE / "scenarios/normal/baseline.json")
        for language in ("zh-CN", "en"):
            mechanical = self.probe.query("get_breaker", section="mechanical",
                                          scene="normal", language=language)
            coils = self.probe.query("get_breaker", section="coils",
                                     scene="normal", language=language)
            status = self.probe.query("get_breaker", section="status",
                                      scene="normal", language=language)
            self.assertEqual(mechanical["status"], "ok")
            self.assertEqual(coils["status"], "ok")
            self.assertEqual(status["status"], "ok")
            self.assertEqual(mechanical["data"]["bmm_rm"], coils["data"])
            self.assertEqual(status["data"]["bmm_rm"], coils["data"])
            self.assertEqual(mechanical["data"]["gap_deg"], 42.0)
            self.assertEqual(mechanical["data"]["opening_speed_deg_ms"], 1.3)
            self.assertEqual(coils["data"]["device_type_code"], 1)
            self.assertEqual(coils["data"]["device_type"], "RM AirSeT V")
            self.assertEqual(coils["data"]["rated_motor_voltage_code"], 3)
            self.assertEqual(coils["data"]["rated_motor_voltage"], "DC110V")
            self.assertEqual(coils["data"]["configuration_source"],
                             "DEMO_UNCONFIRMED")
            self.assertEqual(coils["data"]["closing_count"],
                             baseline["bmm_rm"]["closing_count"])
            self.assertNotIn("remaining_pct", mechanical["data"])
            self.assertNotIn("remaining_pct", coils["data"])
            self.assertEqual(self.probe.query("get_breaker", section="life")
                             ["error"], "INVALID_SECTION")

    def test_old_algorithm_marker_is_rejected_without_reinterpreting_history(self) -> None:
        relative = "config/settings.json"
        settings = read_json(self.version / relative)
        settings["algorithm_version"] = "demo-model-4"
        with self.change(relative, json_bytes(settings), rehash=True):
            self.assertFalse(self.probe.query("__reload")["ready"])
            result = self.probe.query("get_breaker", section="mechanical")
            self.assertEqual(result["error"], "FULL_DATA_UNAVAILABLE")

    def test_02_all_thermal_golden_vectors(self) -> None:
        vectors = read_json(SOURCE / "golden_vectors.json")
        for vector in vectors:
            for group in ("all", "cable", "T01", "T02", "T03"):
                result = self.probe.query(
                    "get_thermal",
                    scene=vector["scene_id"],
                    language=vector["language"],
                    tick=vector["snapshot_id"],
                    point=group,
                )
                self.assertEqual(result["status"], "ok", result)
                self.assertEqual(result["as_of"], vector["as_of"])
                for point in result["data"]["points"]:
                    point_id = point["point_id"]
                    for field in schemas()["thermal"]:
                        prefix = point_id + "."
                        if field.name.startswith(prefix):
                            self.assertAlmostEqual(
                                point[field.name[len(prefix) :]],
                                vector["data"]["thermal"][field.name]
                                / field.scale,
                            )
        result = self.probe.query("get_thermal", point="highest")
        self.assertEqual(result["data"]["points"][0]["point_id"], self.probe.query("get_overview")["data"]["highest_point_id"])
        self.assertEqual(
            len(
                self.probe.query("get_thermal", point="all")["data"]["points"]
            ),
            3,
        )

    def test_03_half_year_stats_and_peaks_match_raw_python(self) -> None:
        rows = []
        for path in sorted(
            (SOURCE / "scenarios/thermal/history").glob("thermal-*.bin")
        ):
            rows.extend(read_bin(path, schemas()["thermal"])[2])
        for point in ("T01", "T02", "T03"):
            result = self.probe.query(
                "get_history", module="thermal", point=point, period="6m"
            )
            self.assertEqual(result["status"], "ok", result)
            series = result["data"]["series"][0]
            index = (int(point[1:]) - 1) * 10
            values = [row[index] / 10 for row in rows]
            self.assertEqual(series["valid_count"], CONFIG.count)
            self.assertEqual(series["min"], min(values))
            self.assertEqual(series["max"], max(values))
            self.assertAlmostEqual(
                series["mean"], sum(values) / len(values), places=8
            )
            self.assertIn([series["max_at"], series["max"]], series["trend"])
            self.assertLessEqual(len(series["trend"]), 32)
        three = self.probe.query(
            "get_history", module="thermal", point="cable"
        )
        self.assertEqual(len(three["data"]["series"]), 3)

    def test_04_periods_custom_windows_and_other_modules(self) -> None:
        for period, count in (
            ("24h", 96),
            ("7d", 672),
            ("30d", 2880),
            ("3m", 91 * 96),
            ("6m", CONFIG.count),
        ):
            result = self.probe.query("get_history", period=period)
            self.assertEqual(result["status"], "ok", result)
            self.assertEqual(result["data"]["series"][0]["valid_count"], count)
            self.assertEqual(result["data"]["source_sampling_seconds"], 900)
        result = self.probe.query(
            "get_history",
            from_epoch=str(CONFIG.start + 10 * 86400),
            to_epoch=str(CONFIG.start + 20 * 86400),
        )
        self.assertEqual(result["data"]["series"][0]["valid_count"], 960)
        for module, metric, points in (
            ("environment", "humidity_pct", ""),
            ("pd", "amplitude_pc", "ABC"),
            ("electrical", "active_kw", ""),
            ("breaker_state", "opening_count", ""),
        ):
            result = self.probe.query(
                "get_history", module=module, metric=metric, point=points
            )
            self.assertEqual(result["status"], "ok", result)
            count = 183 if module == "breaker_state" else CONFIG.count
            self.assertEqual(result["data"]["series"][0]["valid_count"], count)

    def test_05_events_pagination_specific_mechanical_and_protection(
        self,
    ) -> None:
        seen = []
        cursor = 0
        while cursor is not None:
            result = self.probe.query(
                "get_breaker", scene="thermal", section="events", cursor=cursor
            )
            self.assertEqual(result["status"], "ok", result)
            seen.extend(result["data"]["events"])
            cursor = result["data"]["next_cursor"]
        self.assertEqual(len(seen), 24)
        self.assertEqual(len({event["id"] for event in seen}), 24)
        for action in (seen[0], seen[-1]):
            result = self.probe.query(
                "get_breaker",
                scene="thermal",
                section="mechanical",
                event_id=action["id"],
            )
            self.assertEqual(result["data"]["event_id"], action["id"])
            self.assertEqual(
                result["data"]["closing_time_ms"],
                action["data"]["mechanical"]["closing_time_ms"],
            )
        result = self.probe.query(
            "get_protection", scene="thermal", section="events"
        )
        self.assertEqual(result["status"], "ok", result)
        self.assertEqual(result["data"]["events"], [])

    def test_06_alarm_units_translations_and_scene_isolation(self) -> None:
        for language in ("zh-CN", "en"):
            result = self.probe.query(
                "get_alarms",
                scene="thermal",
                language=language,
                status="active",
            )
            event = result["data"]["events"][0]["data"]
            self.assertEqual(event["unit"], "pC")
            self.assertEqual(event["scale"], 1)
            self.assertGreater(event["value"], event["threshold"])
            self.assertTrue(event["possible_cause"])
            self.assertTrue(event["recommendation"])
        normal = self.probe.query(
            "get_alarms", scene="normal", status="active"
        )
        self.assertEqual(normal["data"]["events"], [])
        normal_overview = self.probe.query("get_overview", scene="normal")
        self.assertEqual(normal_overview["data"]["active_alarm_count"], 0)
        self.assertEqual(normal_overview["data"]["active_alarms"], [])
        thermal = self.probe.query(
            "get_alarms", scene="thermal", status="active", limit=5
        )
        self.assertEqual(thermal["status"], "ok", thermal)
        self.assertEqual(len(thermal["data"]["events"]), 1)
        overview = self.probe.query("get_overview", scene="thermal")
        self.assertEqual(overview["data"]["active_alarm_count"], 0)
        self.assertEqual(overview["data"]["active_warning_count"], 1)
        self.assertCountEqual(overview["data"]["active_alarms"], [
            {key: event["data"][key] for key in (
                "module", "point_id", "field", "severity", "value", "threshold", "unit"
            )}
            for event in thermal["data"]["events"]
        ])
        self.assertEqual(
            {event["data"]["field"] for event in thermal["data"]["events"]},
            {"C.mean_24h_pc"},
        )

    def test_06_alarm_pagination_is_active_first_and_time_ordered(self) -> None:
        events = []
        cursor = 0
        while cursor is not None:
            result = self.probe.query(
                "get_alarms", scene="thermal", status="all", limit=1,
                cursor=cursor,
            )
            self.assertEqual(result["status"], "ok", result)
            events.extend(result["data"]["events"])
            cursor = result["data"]["next_cursor"]
        self.assertEqual(len(events), 3)
        self.assertEqual(len({event["id"] for event in events}), 3)
        order = [
            (event["data"]["status"] != "active", -event["timestamp"])
            for event in events
        ]
        self.assertEqual(order, sorted(order))

    def test_rolling_time_matches_history_and_alarm_events(self) -> None:
        rolling = Probe(self.card, rolling=True)
        try:
            offset = (1797408900 // 900 * 900) - CONFIG.end
            fixed_history = self.probe.query(
                "get_history", module="environment", period="24h"
            )["data"]
            history = rolling.query(
                "get_history", module="environment", period="24h"
            )["data"]
            self.assertEqual(history["end"], 1797408900)
            self.assertEqual(history["start"], 1797408900 - 86400)
            self.assertEqual(history["series"][0]["mean"],
                             fixed_history["series"][0]["mean"])
            self.assertEqual(history["series"][0]["trend"][0][0],
                             fixed_history["series"][0]["trend"][0][0]
                             + offset)
            custom = rolling.query(
                "get_history", module="environment",
                from_epoch=str(history["start"]),
                to_epoch=str(history["end"]),
            )
            self.assertEqual(custom["status"], "ok", custom)
            self.assertEqual(custom["data"]["start"], history["start"])
            fixed_alarm = self.probe.query(
                "get_alarms", scene="thermal", status="all"
            )["data"]["events"][0]
            alarm = rolling.query(
                "get_alarms", scene="thermal", status="all"
            )["data"]["events"][0]
            self.assertEqual(alarm["timestamp"],
                             fixed_alarm["timestamp"] + offset)
            self.assertEqual(alarm["data"]["status"],
                             fixed_alarm["data"]["status"])
        finally:
            rolling.close()

    def test_07_reports_match_fixed_summary_statistics(self) -> None:
        selected = {
            "thermal": "T03.temperature_c",
            "environment": "humidity_pct",
            "pd": "C.mean_24h_pc",
            "electrical": "active_kw",
            "breaker_state": "opening_count",
            "gas": "gas_pressure_p20",
        }
        for scene in CONFIG.scene_ids:
            reports = read_json(
                SOURCE / "scenarios" / scene / "reports/report_summary.json"
            )
            for original in (reports[0], reports[6], *reports[7:]):
                period = original["id"][len(scene) + 1 :]
                result = self.probe.query(
                    "get_report", scene=scene, period=period
                )
                self.assertEqual(result["status"], "ok", result)
                data = result["data"]
                self.assertEqual(
                    (data["start"], data["end"]),
                    (original["start"], original["end"]),
                )
                self.assertNotIn("health_statistics", data)
                self.assertNotIn("health_statistics", original)
                self.assertEqual(
                    data["mechanical_statistics"],
                    original["mechanical_statistics"],
                )
                self.assertEqual(
                    data["event_counts"],
                    {
                        kind: len(ids)
                        for kind, ids in original["event_ids"].items()
                    },
                )
                for module, metric in selected.items():
                    values = [
                        bucket["metrics"][metric]
                        for bucket in original["statistics"][module]
                    ]
                    count, total = (
                        sum(v["count"] for v in values),
                        sum(v["sum"] for v in values),
                    )
                    scale = next(
                        field.scale
                        for field in schemas()[module]
                        if field.name == metric
                    )
                    summary = data["module_summaries"][module]
                    self.assertEqual(summary["valid_count"], count)
                    self.assertAlmostEqual(
                        summary["mean"], total / count / scale, places=8
                    )
                    self.assertEqual(
                        summary["max"], max(v["max"] for v in values) / scale
                    )

    def test_08_media_and_asset_only_return_summaries(self) -> None:
        for tool, section in (
            ("get_breaker", "waveform_summary"),
            ("get_pd", "prpd_summary"),
        ):
            result = self.probe.query(tool, scene="thermal", section=section)
            self.assertEqual(result["status"], "ok", result)
            self.assertTrue(result["data"])
            self.assertNotIn('"samples"', json.dumps(result))
        for section in ("nameplate", "solution"):
            result = self.probe.query("get_asset", section=section)
            self.assertEqual(result["status"], "ok", result)
        fields = self.probe.query("get_asset", section="nameplate")["data"]["fields"]
        self.assertTrue(all("approval_status" not in field for field in fields.values()))
        self.assertEqual(fields["rated_voltage_kv"]["value"], 12)
        self.assertEqual(fields["rated_current_a"]["value"], 630)
        self.assertEqual(fields["short_circuit_breaking_current_ka"]["value"], 20)
        self.assertEqual(fields["rated_frequency_hz"]["value"], 50)
        self.assertEqual(fields["short_time_withstand_ka"]["value"], 20)
        self.assertEqual(fields["power_frequency_withstand_kv"]["value"], "42/48")
        self.assertEqual(fields["short_time_duration_s"]["value"], 4)
        self.assertNotIn("serial_number", fields)
        self.assertEqual(fields["ip"]["value"], "IP4X")
        self.assertTrue(all(set(field) == {"value"} for field in fields.values()))
        passport = self.probe.query("get_overview", ui_page="passport_fixed")
        self.assertEqual(
            {
                key: field["value"]
                for key, field in passport["data"]["nameplate"]["fields"].items()
            },
            {key: field["value"] for key, field in fields.items()},
        )
        self.assertEqual(passport["passport"]["url"],
                         "http://106.15.190.13:8080/nameplate/rma/")
        solution = self.probe.query("get_asset", section="solution")["data"]
        self.assertEqual(solution["nameplate"]["fields"], fields)
        modules = solution["modules"]
        names = {item["id"]: item["zh-CN"] for item in modules}
        self.assertEqual(names["electrical"], "保护及电气")
        self.assertEqual(names["breaker"], "断路器机械、线圈及储能")

    def test_09_invalid_inputs(self) -> None:
        cases = [
            ("get_thermal", {"point": "../T08"}),
            ("get_thermal", {"point": "T13"}),
            ("get_thermal", {"point": "T08"}),
            ("get_thermal", {"point": "lower"}),
            ("get_overview", {"scene": "evil"}),
            ("get_overview", {"scene": "breaker"}),
            ("get_overview", {"scene": "combined"}),
            ("get_overview", {"tick": 2880}),
            ("get_overview", {"language": "fr"}),
            ("get_history", {"metric": "evil"}),
            ("get_history", {"point": "T01,T02,T03,T04"}),
            ("get_history", {"period": "8m"}),
            (
                "get_history",
                {
                    "from_epoch": str(CONFIG.start - 900),
                    "to_epoch": str(CONFIG.end),
                },
            ),
            ("get_history", {"max_points": 10000}),
            ("get_pd", {"point": "Z"}),
            ("get_breaker", {"section": "control"}),
            ("get_protection", {"section": "trip"}),
            ("get_breaker", {"section": "events", "event_id": "unknown"}),
            ("get_alarms", {"status": "evil"}),
            ("get_alarms", {"limit": 100}),
            ("get_report", {"period": "2020-01"}),
            ("trip_breaker", {}),
        ]
        for tool, arguments in cases:
            with self.subTest(tool=tool, arguments=arguments):
                result = self.probe.query(tool, **arguments)
                self.assertEqual(result["status"], "error", result)
                self.assertTrue(result["error"])

    def test_10_corrupt_file_after_boot_is_detected_and_falls_back(
        self,
    ) -> None:
        relative = "scenarios/thermal/history/thermal-2026-11.bin"
        payload = bytearray((SOURCE / relative).read_bytes())
        payload[-1] ^= 1
        with self.change(relative, bytes(payload)):
            result = self.probe.query("get_history", period="24h")
            self.assertEqual(result["status"], "error")
            fallback = self.probe.query("get_overview", scene="thermal")
            self.assertEqual(fallback["status"], "fallback")
            self.assertEqual(fallback["scene_id"], "normal")
            self.assertFalse(fallback["history_available"])
            backup_nameplate = self.probe.query("get_asset", scene="thermal")
            self.assertEqual(backup_nameplate["status"], "fallback")
            self.assertTrue(all(
                "approval_status" not in field
                for field in backup_nameplate["nameplate"]["fields"].values()
            ))
            self.assertEqual(
                backup_nameplate["nameplate"]["fields"]
                ["short_circuit_breaking_current_ka"]["value"], 20
            )
            self.assertEqual(
                self.probe.query("get_history")["error"],
                "FULL_DATA_UNAVAILABLE",
            )

    def test_11_bin_header_and_value_contract_reject_rehashed_bad_data(
        self,
    ) -> None:
        relative = "scenarios/thermal/history/thermal-2026-11.bin"
        original = (SOURCE / relative).read_bytes()
        bad = bytearray(original)
        bad[:8] = b"BADMAGIC"
        with self.change(relative, bytes(bad), rehash=True):
            self.assertTrue(self.probe.query("__reload")["ready"])
            self.assertEqual(
                self.probe.query("get_history", period="24h")["error"],
                "INVALID_BIN_HEADER",
            )
        bad = bytearray(original)
        count = HEADER.unpack(original[: HEADER.size])[-1]
        record_size = HEADER.unpack(original[: HEADER.size])[3]
        field_index = next(
            index for index, field in enumerate(schemas()["thermal"])
            if field.name == "T03.temperature_c"
        )
        offset = HEADER.size + (count - 1) * record_size + field_index * 4
        bad[offset : offset + 4] = struct.pack("<i", 2001)
        with self.change(relative, bytes(bad), rehash=True):
            self.assertTrue(self.probe.query("__reload")["ready"])
            self.assertEqual(
                self.probe.query("get_history", period="24h")["error"],
                "INVALID_HISTORY_VALUE",
            )

    def test_12_missing_vs_zero_and_snapshot_missing_preservation(
        self,
    ) -> None:
        relative = "scenarios/thermal/baseline.json"
        value = read_json(SOURCE / relative)
        value["data"]["thermal"]["T02.temperature_c"] = MISSING
        value["data"]["thermal"]["T02.rise_k"] = MISSING
        value["data"]["thermal"]["T02.deviation_k"] = MISSING
        value["data"]["thermal"]["T02.online"] = 0
        value["data"]["thermal"]["T01.temperature_c"] = 0
        value["data"]["thermal"]["T01.rise_k"] = -value["data"]["thermal"][
            "T01.ambient_c"
        ]
        value["data"]["thermal"]["T01.deviation_k"] = -value["data"][
            "thermal"
        ]["T01.expected_c"]
        with self.change(relative, json_bytes(value), rehash=True):
            self.assertTrue(self.probe.query("__reload")["ready"])
            points = self.probe.query("get_thermal", point="cable", tick=0)[
                "data"
            ]["points"]
            self.assertIsNone(points[1]["temperature_c"])
            self.assertEqual(points[1]["online"], 0)
            self.assertEqual(points[0]["temperature_c"], 0)
            shifted = self.probe.query("get_thermal", point="T02", tick=42)
            self.assertIsNone(shifted["data"]["points"][0]["temperature_c"])
        for point in range(1, 4):
            for field in ("temperature_c", "rise_k", "deviation_k"):
                value["data"]["thermal"][f"T{point:02d}.{field}"] = MISSING
            value["data"]["thermal"][f"T{point:02d}.online"] = 0
        with self.change(relative, json_bytes(value), rehash=True):
            self.assertTrue(self.probe.query("__reload")["ready"])
            self.assertEqual(
                self.probe.query("get_thermal", point="highest")["error"],
                "NO_VALID_POINTS",
            )

    def test_13_bad_current_manifest_schema_and_missing_package(self) -> None:
        current = self.card / "CURRENT"
        content = current.read_bytes()
        try:
            for invalid in ("../escape", "", "unknown-version"):
                current.write_text(invalid, encoding="ascii")
                self.assertFalse(self.probe.query("__reload")["ready"])
                self.assertEqual(
                    self.probe.query("get_thermal", point="T03")["status"],
                    "fallback",
                )
        finally:
            current.write_bytes(content)
            self.assertTrue(self.probe.query("__reload")["ready"])
        manifest = read_json(self.version / "manifest.json")
        manifest["schema_version"] = 99
        with self.change("manifest.json", json_bytes(manifest)):
            self.assertFalse(self.probe.query("__reload")["ready"])
        schema = read_json(self.version / "config/schema.json")
        schema["modules"]["thermal"][0]["scale"] = 100
        with self.change(
            "config/schema.json", json_bytes(schema), rehash=True
        ):
            result = self.probe.query("__reload")
            self.assertFalse(result["ready"])
            self.assertEqual(result["error"], "UNSUPPORTED_SCHEMA")

    def test_14_cancelled_query_does_not_invalidate_good_package(self) -> None:
        result = self.probe.query("__cancel")
        self.assertEqual(result["status"], "error")
        self.assertEqual(result["error"], "QUERY_CANCELLED_OR_TIMEOUT")
        resumed = self.probe.query("__resume")
        self.assertEqual(resumed["status"], "ok", resumed)

    def test_15_reply_language_manual_display_and_ambiguous_words(
        self,
    ) -> None:
        self.assertEqual(
            self.probe.query("__language", language="en")["reply"], "en"
        )
        self.assertEqual(
            self.probe.query("__language", reply="T08 RMA HVX")["reply"], "en"
        )
        self.assertEqual(
            self.probe.query(
                "__language", reply="请查看当前断路器的温度和运行状态。"
            )["reply"],
            "zh-CN",
        )
        result = self.probe.query(
            "__language",
            reply="Your equipment is operating normally today.",
            display="zh-CN",
        )
        self.assertEqual(result, {"reply": "en", "display": "zh-CN"})
        self.assertEqual(
            self.probe.query("__language", display="auto")["display"], "en"
        )
        mixed = self.probe.query(
            "__language",
            reply="The equipment called 蓝色海豚 is operating normally today.",
        )
        self.assertEqual(mixed["reply"], "en")

    def test_15a_chinese_speech_keeps_display_chinese_when_tool_requests_english(
        self,
    ) -> None:
        result = self.probe.query(
            "__language", language="en", user="现在最高温度是多少？"
        )
        self.assertEqual(result, {"reply": "en", "display": "zh-CN"})
        self.assertEqual(
            self.probe.query(
                "__language", reply="Your equipment is operating normally today."
            )["display"],
            "zh-CN",
        )
        self.assertEqual(
            self.probe.query("__language", display="en")["display"], "en"
        )
        self.assertEqual(
            self.probe.query("__language", display="auto")["display"], "zh-CN"
        )

    def test_15b_explicit_language_sync_replaces_previous_speech(self) -> None:
        self.probe.query(
            "__language", user="What can you help me with today?", language="en"
        )
        self.assertEqual(
            self.probe.query(
                "__language", language="zh-CN", display="auto", sync=True
            ),
            {"reply": "zh-CN", "display": "zh-CN"},
        )
        self.probe.query("__language", display="en")
        self.assertEqual(
            self.probe.query(
                "__language", language="zh-CN", display="auto", sync=True
            )["display"],
            "zh-CN",
        )

    def test_16_firmware_history_check_allows_decoder_constant(self) -> None:
        self.assertFalse(
            contains_history_header(b"reader RMABIN1\0 schema decoder")
        )
        for module in schemas():
            with self.subTest(module=module):
                history = next(
                    (SOURCE / "scenarios/normal/history").glob(f"{module}-*.bin")
                )
                self.assertTrue(
                    contains_history_header(b"firmware" + history.read_bytes()[:64])
                )

    def test_17_compatible_new_window_version_seed_and_rollback(self) -> None:
        config2 = DemoConfig.model_validate(
            CONFIG.model_dump(mode="json")
            | {
                "dataset_version": "rma-demo-phase2-host-v2",
                "seed": CONFIG.seed + 1,
                "history_start": "2026-09-11T00:00:00+08:00",
                "history_end": "2027-03-11T00:00:00+08:00",
            }
        )
        tf, _ = generate(config2, Path(self.temporary.name) / "update")
        install(tf, self.card)
        selector = self.card / "CURRENT"
        original = selector.read_bytes()
        try:
            selector.write_text(
                config2.dataset_version + "\n", encoding="ascii"
            )
            self.assertTrue(self.probe.query("__reload")["ready"])
            baseline = read_json(tf / "scenarios/thermal/baseline.json")
            expected = snapshot(baseline, config2, 42, "en")
            result = self.probe.query(
                "get_thermal", language="en", point="T03", tick=42
            )
            self.assertEqual(
                result["dataset_version"], config2.dataset_version
            )
            self.assertEqual(result["as_of"], expected["as_of"])
            self.assertEqual(
                result["data"]["points"][0]["temperature_c"],
                expected["data"]["thermal"]["T03.temperature_c"] / 10,
            )
            history = self.probe.query("get_history", period="3m")
            self.assertEqual(
                history["data"]["series"][0]["valid_count"], 90 * 96
            )
        finally:
            selector.write_bytes(original)
            self.assertTrue(self.probe.query("__reload")["ready"])
        self.assertEqual(
            self.probe.query("get_overview")["dataset_version"],
            CONFIG.dataset_version,
        )

    def test_19_thermal_deviation_is_not_threshold_excess(self) -> None:
        for language in ("zh-CN", "en"):
            result = self.probe.query(
                "get_thermal", point="T03", tick=0, language=language
            )
            point = result["data"]["points"][0]
            self.assertAlmostEqual(
                point["deviation_k"], point["temperature_c"] - point["expected_c"]
            )
            self.assertAlmostEqual(
                point["threshold_excess_k"], max(0, point["temperature_c"] - point["threshold_c"])
            )
            self.assertEqual(point["threshold_excess_k"], 0)
            self.assertEqual(
                result["data"]["units"]["threshold_excess_k"], "K"
            )

    def test_20_same_group_followup_preserves_history_unless_current_explicit(
        self,
    ) -> None:
        self.probe.query(
            "__context_remember",
            module="thermal",
            point="T03",
            metric="temperature_c",
            period="6m",
        )
        result = self.probe.query("__resolve_thermal", point="same_group")
        self.assertEqual(result["resolved_tool"], "get_history")
        self.assertEqual(result["resolved_period"], "6m")
        self.assertEqual(result["resolved_points"], "cable")
        self.assertEqual(len(result["data"]["series"]), 3)
        current = self.probe.query(
            "__resolve_thermal", point="same_group", section="current"
        )
        self.assertEqual(current["resolved_tool"], "get_thermal")
        self.assertIn("points", current["data"])
        self.probe.query("__context_reset")

    def test_21_history_decodes_the_verified_stream_once(self) -> None:
        result = self.probe.query("get_history", point="cable", period="6m")
        self.assertEqual(result["status"], "ok", result)
        io = self.probe.query("__io")
        files = list(
            (SOURCE / "scenarios/thermal/history").glob("thermal-*.bin")
        )
        self.assertEqual(
            io["streamed_bytes"], sum(path.stat().st_size for path in files)
        )
        self.assertLessEqual(io["streamed_reads"], sum(
            (path.stat().st_size + 16383) // 16384 for path in files
        ))

    def test_18_custom_window_and_point_survive_language_change_then_reset(
        self,
    ) -> None:
        start, end = str(CONFIG.start + 86400), str(CONFIG.start + 7 * 86400)
        self.probe.query(
            "__context_remember",
            module="thermal",
            point="T03",
            metric="temperature_c",
            from_epoch=start,
            to_epoch=end,
        )
        self.probe.query("__language", language="en")
        inherited = self.probe.query("__context_inherit")
        self.assertEqual(
            (
                inherited["points"],
                inherited["from_epoch"],
                inherited["to_epoch"],
            ),
            ("T03", start, end),
        )
        explicit = self.probe.query("__context_inherit", period="30d")
        self.assertEqual(
            (explicit["period"], explicit["from_epoch"], explicit["to_epoch"]),
            ("30d", "", ""),
        )
        reset = self.probe.query("__context_reset")
        self.assertEqual(
            (reset["period"], reset["from_epoch"], reset["to_epoch"]),
            ("6m", "", ""),
        )


if __name__ == "__main__":
    unittest.main()
