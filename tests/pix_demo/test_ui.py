"""Test the firmware UI model with real C++ query envelopes, without ESP hardware."""

from __future__ import annotations

import unittest
from urllib.parse import parse_qs, urlsplit

from test_board_data import PROBE, ROOT, Probe


@unittest.skipUnless(PROBE.exists(), "Build the native C++ data runner first")
class UiTests(unittest.TestCase):
    def setUp(self) -> None:
        self.probe = Probe(ROOT / "dist/pix_demo_phase2_dev/pix_demo")

    def tearDown(self) -> None:
        self.probe.close()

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
        self.assertEqual(state["page"], "breaker")
        self.assertEqual(
            self.probe.query("__ui", action="back")["page"], "environment"
        )

    def test_all_business_routes_and_snapshot_context(self) -> None:
        routes = {
            "environment": "get_environment",
            "breaker": "get_breaker",
            "breaker_event": "get_breaker",
            "breaker_geometry": "get_breaker",
            "breaker_life": "get_breaker",
            "pd": "get_pd",
            "pd_detail": "get_pd",
            "protection": "get_protection",
            "electrical_detail": "get_protection",
            "history": "get_history",
            "alarms": "get_alarms",
            "alarm_detail": "get_alarms",
            "asset": "get_asset",
            "asset_ratings": "get_asset",
            "asset_safety": "get_asset",
            "inventory": "get_asset",
            "passport": "get_overview",
        }
        for page, tool in routes.items():
            with self.subTest(page=page):
                state = self.probe.query("__ui", action="select", page=page)
                self.assertEqual(state["query_tool"], tool)
        result = self.probe.query("get_environment", tick=0)
        result["ui_page"] = "environment"
        result["passport"] = {"url": "https://example.invalid/pix/"}
        self.probe.query("__ui", action="accept", payload=result)
        state = self.probe.query("__ui", action="select", page="passport")
        parsed = urlsplit(state["url"])
        self.assertEqual(parsed.fragment, "environment")
        self.assertNotIn("p", parse_qs(parsed.query))

    def test_full_button_chain_wraps_and_is_reversible(self) -> None:
        self.probe.query("__ui", action="select", page="overview")
        seen = ["overview"]
        for _ in range(8):
            state = self.probe.query("__ui", action="next")
            self.assertNotIn(state["page"], seen)
            seen.append(state["page"])
        self.assertEqual(seen, ["overview", "thermal", "environment", "breaker",
                                "breaker_life", "protection", "pd", "alarms", "passport"])
        self.assertEqual(seen[-1], "passport")
        self.assertEqual(
            self.probe.query("__ui", action="next")["page"], "overview"
        )
        for expected in reversed(seen):
            self.assertEqual(
                self.probe.query("__ui", action="back")["page"], expected
            )

    def test_alarm_health_matches_same_scene_baseline(self) -> None:
        for scene in (
            "normal",
            "thermal",
            "humid",
            "breaker",
            "pd",
            "combined",
        ):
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
        self.assertEqual(self.probe.query("__ui", action="next")["page"], "breaker")

    def test_mechanical_events_keep_mechanics_navigation(self) -> None:
        state = self.probe.query("__ui", action="select", page="breaker_event")
        self.assertEqual(state["query_tool"], "get_breaker")
        self.assertEqual(state["query_section"], "events")
        self.assertEqual(self.probe.query("__ui", action="next")["page"],
                         "breaker_life")

    def test_pending_replaces_visible_values_and_scene_clears_passport(
        self,
    ) -> None:
        result = self.probe.query("get_thermal", point="T08", tick=0)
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
            "get_history", point="T08", period="6m", tick=42
        )
        result["ui_page"], result["ui_period"] = "history", "6m"
        result["passport"] = {"url": "https://example.invalid/pix/?v=ignored"}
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
            (["42"], ["en"], ["T08"], ["6m"]),
        )
        self.assertEqual(parsed.fragment, "history")
        self.assertEqual(state["snapshot_id"], 42)
        result["ui_fixed"] = True
        state = self.probe.query("__ui", action="accept", payload=result)
        self.assertEqual(
            parse_qs(urlsplit(state["url"]).query), {"lang": ["zh-CN"]}
        )

    def test_unconfigured_and_unsafe_link_produce_no_qr(self) -> None:
        result = self.probe.query("get_thermal", point="T08")
        result["ui_page"] = "passport"
        result.pop("passport")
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
        entry = "http://106.15.190.13:8080/nameplate/pix/"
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
            state["url"], "http://106.15.190.13:8080/nameplate/pix/"
        )

    def test_passport_keeps_all_three_history_points(self) -> None:
        result = self.probe.query("get_history", point="lower", period="6m")
        result["ui_page"], result["ui_period"] = "history", "6m"
        result["passport"] = {"url": "https://example.invalid/pix/"}
        self.probe.query("__ui", action="accept", payload=result)
        state = self.probe.query("__ui", action="select", page="passport")
        query = parse_qs(urlsplit(state["url"]).query)
        self.assertEqual(query["p"], ["T07,T08,T09"])


if __name__ == "__main__":
    unittest.main()
