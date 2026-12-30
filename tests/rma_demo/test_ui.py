"""Test the firmware UI model with real C++ query envelopes, without ESP hardware."""

from __future__ import annotations

import subprocess
import tempfile
import unittest
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from test_board_data import CONFIG, PROBE, ROOT, SOURCE, Probe, install
from contract import write_json

RENDER = ROOT / ".tmp/rma_ui_render/build/rma_ui_render.exe"
FONT = ROOT / "managed_components/78__xiaozhi-fonts/cbin/font_noto_sans_common_20_4.bin"


@unittest.skipUnless(PROBE.exists(), "Build the native C++ data runner first")
class UiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.temporary = tempfile.TemporaryDirectory(dir=ROOT / ".tmp")
        cls.card = Path(cls.temporary.name) / "rma_demo"
        install(SOURCE, cls.card)
        (cls.card / "CURRENT").write_text(
            CONFIG.dataset_version + "\n", encoding="ascii"
        )

    @classmethod
    def tearDownClass(cls) -> None:
        cls.temporary.cleanup()

    def setUp(self) -> None:
        self.probe = Probe(self.card)

    def tearDown(self) -> None:
        self.probe.close()

    @unittest.skipUnless(RENDER.exists(), "Build the production LVGL renderer first")
    def test_alarm_advice_renders_warning_instead_of_maintenance_placeholders(self) -> None:
        for language in ("zh-CN", "en"):
            for scene in CONFIG.scene_ids:
                with self.subTest(language=language, scene=scene):
                    result = self.probe.query(
                        "get_alarms", section="maintenance", status="active",
                        scene=scene, language=language, tick=5,
                    )
                    self.assertEqual(result["status"], "ok", result)
                    result["ui_page"] = "alarms"
                    stem = self.card.parent / f"advice-{scene}-{language}"
                    result["render_reject_text"] = "--"
                    result["render_expect_text"] = (
                        ("预警" if language == "zh-CN" else "Warning")
                        if scene == "thermal" else
                        ("无告警记录" if language == "zh-CN" else "No alarm records")
                    )
                    write_json(stem.with_suffix(".json"), result)
                    rendered = subprocess.run(
                        [str(RENDER), str(stem.with_suffix(".json")),
                         str(stem.with_suffix(".bmp")), str(FONT), language, "alarms"],
                        capture_output=True, text=True, encoding="utf-8", check=False,
                    )
                    self.assertEqual(
                        rendered.returncode, 0, rendered.stdout + rendered.stderr
                    )

    def test_chain_forward_back_and_query_parameters(self) -> None:
        state = self.probe.query("__ui", action="next")
        self.assertEqual(state["page"], "overview")
        state = self.probe.query("__ui", action="next")
        self.assertEqual(
            (state["page"], state["query_point"]), ("thermal", "all")
        )
        state = self.probe.query("__ui", action="next")
        self.assertEqual(
            state["page"], "environment"
        )
        state = self.probe.query("__ui", action="next")
        self.assertEqual(state["page"], "gas")
        self.assertEqual(state["query_tool"], "get_gas_pressure_status")
        state = self.probe.query("__ui", action="next")
        self.assertEqual(state["page"], "breaker")
        self.assertEqual(
            self.probe.query("__ui", action="back")["page"], "gas"
        )

    def test_all_business_routes_and_snapshot_context(self) -> None:
        routes = {
            "environment": "get_environment",
            "gas": "get_gas_pressure_status",
            "breaker": "get_breaker",
            "breaker_event": "get_breaker",
            "breaker_geometry": "get_breaker",
            "breaker_coils": "get_breaker",
            "pd": "get_pd",
            "pd_detail": "get_pd",
            "protection": "get_protection",
            "electrical_detail": "get_protection",
            "history": "get_history",
            "alarms": "get_alarms",
            "alarm_detail": "get_alarms",
            "asset": "get_overview",
            "asset_ratings": "get_overview",
            "asset_safety": "get_overview",
            "inventory": "get_overview",
            "passport": "get_overview",
        }
        for page, tool in routes.items():
            with self.subTest(page=page):
                state = self.probe.query("__ui", action="select", page=page)
                self.assertEqual(state["query_tool"], tool)
                if page in ("asset", "asset_ratings", "asset_safety", "inventory"):
                    self.assertEqual(state["page"], "passport")
        result = self.probe.query("get_environment", tick=0)
        result["ui_page"] = "environment"
        result["passport"] = {"url": "https://example.invalid/rma/"}
        self.probe.query("__ui", action="accept", payload=result)
        state = self.probe.query("__ui", action="select", page="passport")
        parsed = urlsplit(state["url"])
        self.assertEqual(state["url"], "http://106.15.190.13:8080/nameplate/rma/")
        self.assertNotIn("p", parse_qs(parsed.query))

    def test_full_button_chain_wraps_and_is_reversible(self) -> None:
        self.probe.query("__ui", action="select", page="overview")
        seen = ["overview"]
        for _ in range(9):
            state = self.probe.query("__ui", action="next")
            self.assertNotIn(state["page"], seen)
            seen.append(state["page"])
        self.assertEqual(seen, ["overview", "thermal", "environment", "gas", "breaker",
                                "breaker_coils", "protection", "pd", "alarms", "passport"])
        self.assertEqual(seen[-1], "passport")
        self.assertEqual(
            self.probe.query("__ui", action="next")["page"], "overview"
        )
        for expected in reversed(seen):
            self.assertEqual(
                self.probe.query("__ui", action="back")["page"], expected
            )

    def test_alarm_health_matches_same_scene_baseline(self) -> None:
        for scene in CONFIG.scene_ids:
            overview = self.probe.query("get_overview", scene=scene, tick=0)
            alarms = self.probe.query(
                "get_alarms",
                scene=scene,
                tick=0,
                section="overview",
                status="active",
                limit=5,
            )
            self.assertEqual(alarms["status"], "ok")
            self.assertEqual(
                alarms["data"]["health"], overview["data"]["health"]
            )
            self.assertTrue(
                all(
                    event["data"]["status"] == "active"
                    for event in alarms["data"]["events"]
                )
            )

    def test_normal_health_and_c_phase_pd_warning_are_present_together(self) -> None:
        overview = self.probe.query("get_overview", scene="thermal", tick=0)
        thermal = self.probe.query(
            "get_thermal", scene="thermal", point="T03", tick=0
        )
        alarms = self.probe.query(
            "get_alarms", scene="thermal", status="active", tick=0
        )
        self.assertEqual(overview["data"]["health"], {"index": 97, "status": "normal"})
        self.assertEqual(overview["data"]["operating_status"], "normal")
        point = thermal["data"]["points"][0]
        self.assertEqual(point["point_id"], "T03")
        self.assertLess(point["temperature_c"], point["threshold_c"])
        self.assertLess(point["rise_k"], point["rise_threshold_k"])
        self.assertEqual(overview["data"]["active_warning_count"], 1)
        self.assertEqual(overview["data"]["active_alarm_count"], 0)
        self.assertEqual(len(alarms["data"]["events"]), 1)
        self.assertEqual(
            {event["data"]["field"] for event in alarms["data"]["events"]},
            {"C.mean_24h_pc"},
        )
        thermal["ui_page"] = "thermal_detail"
        self.assertEqual(
            self.probe.query("__ui", action="accept", payload=thermal)["page"],
            "thermal_detail",
        )

    def test_environment_history_stays_with_environment(self) -> None:
        history = self.probe.query(
            "get_history", module="environment", metric="ambient_c",
            period="24h", tick=0,
        )
        self.assertEqual(history["status"], "ok")
        history["ui_page"] = "history"
        history["ui_module"] = "environment"
        history["ui_period"] = "24h"
        state = self.probe.query("__ui", action="accept", payload=history)
        self.assertEqual(state["history_module"], "environment")
        self.assertEqual(state["history_metric"], "ambient_c")
        self.assertEqual(state["query_module"], "environment")
        self.assertEqual(state["query_metric"], "ambient_c")
        self.assertEqual(state["query_point"], "")
        self.assertEqual(self.probe.query("__ui", action="next")["page"], "gas")

    def test_gas_history_keeps_gas_metric_and_navigation(self) -> None:
        history = self.probe.query(
            "get_history", module="gas", metric="gas_pressure_p20",
            period="24h", tick=0,
        )
        self.assertEqual(history["status"], "ok")
        history["ui_page"] = "history"
        history["ui_module"] = "gas"
        history["ui_period"] = "24h"
        state = self.probe.query("__ui", action="accept", payload=history)
        self.assertEqual(state["history_module"], "gas")
        self.assertEqual(state["history_metric"], "gas_pressure_p20")
        self.assertEqual(state["query_module"], "gas")
        self.assertEqual(state["query_metric"], "gas_pressure_p20")
        self.assertEqual(state["query_point"], "")
        self.assertEqual(self.probe.query("__ui", action="next")["page"], "breaker")

    def test_mechanical_events_keep_mechanics_navigation(self) -> None:
        state = self.probe.query("__ui", action="select", page="breaker_event")
        self.assertEqual(state["query_tool"], "get_breaker")
        self.assertEqual(state["query_section"], "events")
        self.assertEqual(self.probe.query("__ui", action="next")["page"],
                         "breaker_coils")

    def test_pending_replaces_visible_values_and_scene_clears_passport(
        self,
    ) -> None:
        result = self.probe.query("get_thermal", point="T03", tick=0)
        result["ui_page"] = "thermal_detail"
        self.probe.query("__ui", action="accept", payload=result)
        pending = {"ui_page": "history", "status": "pending"}
        state = self.probe.query("__ui", action="accept", payload=pending)
        self.assertTrue(state["loading"])
        self.assertEqual(state["status"], "pending")
        self.assertEqual(state["url"], "")
        error = {
            "status": "error",
            "scene_id": "normal",
            "error": "SCENE_CHANGED_DATA_PENDING",
            "ui_page": "overview",
        }
        self.probe.query("__ui", action="accept", payload=error)
        state = self.probe.query("__ui", action="select", page="passport")
        self.assertEqual(state["url"], "")

    def test_pending_on_same_page_keeps_completed_values(self) -> None:
        result = self.probe.query("get_environment", tick=0)
        result["ui_page"] = "environment"
        self.probe.query("__ui", action="accept", payload=result)
        state = self.probe.query(
            "__ui", action="accept",
            payload={"ui_page": "environment", "status": "pending"},
        )
        self.assertTrue(state["loading"])
        self.assertEqual(state["status"], "ok")

    def test_snapshot_language_and_history_passport_context(self) -> None:
        result = self.probe.query(
            "get_history", point="T03", period="6m", tick=42
        )
        result["ui_page"], result["ui_period"] = "history", "6m"
        result["passport"] = {"url": "https://example.invalid/rma/?v=ignored"}
        self.probe.query("__ui", action="accept", payload=result)
        self.probe.query("__ui", action="select", page="passport")
        result["ui_page"] = "passport"
        state = self.probe.query(
            "__ui", action="accept", payload=result, language="en"
        )
        parsed = urlsplit(state["url"])
        query = parse_qs(parsed.query)
        self.assertEqual(
            (query["k"], query["lang"], query["p"], query["t"]),
            (["42"], ["en"], ["T03"], ["6m"]),
        )
        self.assertEqual(parsed.fragment, "history")
        self.assertEqual(state["snapshot_id"], 42)
        result["ui_fixed"] = True
        state = self.probe.query("__ui", action="accept", payload=result)
        self.assertEqual(
            state["url"], "http://106.15.190.13:8080/nameplate/rma/"
        )

    def test_unconfigured_and_unsafe_link_produce_no_qr(self) -> None:
        result = self.probe.query("get_thermal", point="T03")
        result["ui_page"] = "passport"
        result.pop("passport", None)
        state = self.probe.query("__ui", action="accept", payload=result)
        self.assertEqual(state["url"], "")
        for url in (
            "http://example.invalid/",
            "javascript:alert(1)",
            "https://bad host/",
        ):
            result["passport"] = {"url": url}
            state = self.probe.query("__ui", action="accept", payload=result)
            self.assertEqual(state["url"], "")

    def test_confirmed_static_passport_entry_is_exact(self) -> None:
        entry = "http://106.15.190.13:8080/nameplate/rma/"
        for language in ("zh-CN", "en"):
            with self.subTest(language=language):
                result = self.probe.query(
                    "get_overview", language=language, tick=42
                )
                result["ui_page"] = "passport"
                result["ui_fixed"] = True
                state = self.probe.query(
                    "__ui", action="accept", payload=result, language=language
                )
                self.assertEqual(state["url"], entry)
                result["ui_fixed"] = False
                state = self.probe.query(
                    "__ui", action="accept", payload=result, language=language
                )
                self.assertEqual(state["url"], "")

    def test_confirmed_fixed_entry_survives_tf_fallback(self) -> None:
        state = self.probe.query(
            "__ui", action="accept",
            payload={"ui_page": "passport", "ui_fixed": True,
                     "status": "fallback"},
        )
        self.assertEqual(
            state["url"], "http://106.15.190.13:8080/nameplate/rma/"
        )

    def test_legacy_asset_pages_use_the_single_fixed_passport(self) -> None:
        result = self.probe.query("get_asset", section="nameplate")
        for page in ("asset", "asset_ratings", "asset_safety", "inventory"):
            with self.subTest(page=page):
                result["ui_page"] = page
                state = self.probe.query("__ui", action="accept", payload=result)
                self.assertEqual(state["page"], "passport")
                self.assertEqual(
                    state["url"], "http://106.15.190.13:8080/nameplate/rma/"
                )

    def test_passport_keeps_all_three_history_points(self) -> None:
        result = self.probe.query("get_history", point="cable", period="6m")
        result["ui_page"], result["ui_period"] = "history", "6m"
        result["passport"] = {"url": "https://example.invalid/rma/"}
        self.probe.query("__ui", action="accept", payload=result)
        state = self.probe.query("__ui", action="select", page="passport")
        query = parse_qs(urlsplit(state["url"]).query)
        self.assertEqual(query["p"], ["T01,T02,T03"])


if __name__ == "__main__":
    unittest.main()
