"""BMM_RM point table, event waveform and history invariants."""

from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/rma_demo"))

from bmm_rm import (CURVES, REGISTER_FIELDS, STATUS_POINTS, action_data,
                    engineering_value, waveform)
from contract import load_config
from generate_data import breaker_at, events_for


class BmmRmTests(unittest.TestCase):
    def test_registers_and_scaled_units(self) -> None:
        self.assertEqual([REGISTER_FIELDS[key][0] for key in REGISTER_FIELDS],
                         list(range(6800, 6808)))
        self.assertTrue(all(data[1] == "INT" and data[3] == 10
                            for data in REGISTER_FIELDS.values()))
        self.assertEqual(REGISTER_FIELDS["opening_speed_deg_ms"][2], "°/ms")
        self.assertEqual(REGISTER_FIELDS["total_travel_deg"][2], "°")
        self.assertEqual(STATUS_POINTS["closed"], (2, 1758, "UINT"))
        self.assertEqual(STATUS_POINTS["charged"], (2, 1760, "UINT"))
        self.assertEqual(STATUS_POINTS["opening_count"], (3, 5756, "UINT"))
        self.assertEqual(engineering_value(415), 41.5)

    def test_curve_segments_and_action_shapes(self) -> None:
        for name, (segments, count, interval_us, unit) in CURVES.items():
            self.assertEqual(sum(length for _, length in segments), count)
            self.assertEqual(count, 330 if name == "opening_angle_deg"
                             else 300 if name == "closing_angle_deg" else 750)
            self.assertEqual(interval_us, 250 if name.endswith("angle_deg")
                             else 228 if name.startswith("opening")
                             else 456 if name.startswith("closing") else 9408)
            self.assertEqual(unit, "°" if name.endswith("angle_deg") else "mA")
        opened = action_data("open", 1)
        closed = action_data("close", 2)
        self.assertEqual((opened.breaker, opened.charged), ("open", False))
        self.assertEqual((closed.breaker, closed.charged), ("closed", True))
        self.assertEqual(closed.opening_count, opened.opening_count)
        self.assertEqual(closed.closing_count, opened.closing_count + 1)
        angle = waveform("opening_angle_deg", opened)
        coil = waveform("opening_coil_current_ma", opened)
        self.assertLess(angle[0], angle[100])
        self.assertEqual(angle[-1], 440)
        self.assertEqual((coil[0], coil[-1]), (0, 0))
        self.assertGreater(max(coil), 3000)

    def test_history_and_preview_bind_to_events(self) -> None:
        config = load_config(ROOT / "tools/rma_demo/demo_config.json")
        actions = events_for(config, "thermal")["breaker"]
        before = breaker_at(actions, actions[0]["timestamp"] - 1)
        opened = breaker_at(actions, actions[0]["timestamp"])
        closed = breaker_at(actions, actions[1]["timestamp"])
        self.assertEqual((before[0], opened[0], closed[0]), (1, 0, 1))
        self.assertEqual(before[2] + 1, opened[2])
        self.assertEqual(opened[3] + 1, closed[3])
        self.assertEqual(closed, breaker_at(actions, actions[1]["timestamp"] + 60))
        version = config.dataset_version
        baseline_path = (ROOT / "dist/rma_demo_tf/rma_demo/versions" / version /
                         "scenarios/thermal/baseline.json")
        baseline = json.loads(baseline_path.read_text(encoding="utf-8"))
        preview = baseline["bmm_rm"]["curve_preview"]
        self.assertEqual(set(preview), set(CURVES))
        self.assertTrue(all(len(samples) == 32 for samples in preview.values()))
        self.assertEqual(baseline["data"]["breaker_state"]["closing_count"],
                         baseline["bmm_rm"]["closing_count"])


if __name__ == "__main__":
    unittest.main()
