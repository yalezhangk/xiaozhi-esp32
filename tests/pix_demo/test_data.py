"""Schema, statistics, invalid inputs, reproducibility and offline package lifecycle."""

from __future__ import annotations

import copy
import os
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/pix_demo"))

from pydantic import ValidationError

from contract import (
    HEADER,
    MISSING,
    DemoConfig,
    aggregate,
    load_config,
    metric,
    read_bin,
    read_json,
    snapshot,
    write_bin,
    write_json,
)
from generate_data import events_for, generate, life_at
from package_tools import install, select
from validate_dataset import validate_manifest, validate_package_labels

CONFIG = load_config(ROOT / "tools/pix_demo/demo_config.json")
DATA = Path(
    os.environ.get(
        "PIX_DATASET_ROOT",
        ROOT / "dist/pix_demo_tf/pix_demo/versions" / CONFIG.dataset_version,
    )
)


class ContractTests(unittest.TestCase):
    def test_package_labels_and_legacy_flag(self) -> None:
        validate_package_labels(DATA)
        legacy = DemoConfig.model_validate(
            CONFIG.model_dump(mode="json") | {"demo": True}
        )
        self.assertNotIn("demo", legacy.model_dump())
        with tempfile.TemporaryDirectory(dir=ROOT / ".tmp") as directory:
            root = Path(directory)
            write_json(
                root / "config/settings.json", CONFIG.model_dump(mode="json")
            )
            for value in (
                {"demo": True},
                {"zh-CN": "模拟数据"},
                {"en": "Demo data"},
                {"en": "Simulated contact resistance"},
                {"summary": "synthetic PRPD"},
            ):
                with self.subTest(value=value):
                    write_json(root / "labels.json", value)
                    with self.assertRaisesRegex(
                        ValueError, "Forbidden package label"
                    ):
                        validate_package_labels(root)

    def test_display_text_has_no_simulation_labels(self) -> None:
        paths = [DATA / "assets/i18n.json", DATA / "assets/terms.json"]
        paths.extend(DATA.glob("scenarios/*/media_index.json"))
        for path in paths:
            content = read_json(path)
            if isinstance(content, dict):
                texts = [
                    text
                    for translations in content.values()
                    for text in translations.values()
                ]
            else:
                texts = [item["summary"] for item in content]
            for text in texts:
                with self.subTest(path=path, text=text):
                    self.assertNotRegex(
                        text, r"(?i)模拟|DEMO|simulat|synthetic|合成"
                    )

    def test_six_calendar_months_and_leap_year(self) -> None:
        self.assertEqual(CONFIG.count, 17568)
        value = CONFIG.model_dump(mode="json")
        value.update(
            history_start="2024-01-11T00:00:00+08:00",
            history_end="2024-07-11T00:00:00+08:00",
        )
        leap = DemoConfig.model_validate(value)
        self.assertEqual(leap.count, 182 * 96)

    def test_reject_bad_config(self) -> None:
        cases: list[dict[str, Any]] = [
            {"demo": False},
            {"seed": True},
            {"seed": -1},
            {"dataset_version": "../escape"},
            {"history_end": "2026-11-30T00:00:00+08:00"},
            {"history_start": "2026-06-01T00:00:00"},
            {"history_end": "2026-12-01T00:00:00Z"},
            {"web_base_url": "http://example.com"},
            {"web_base_url": "http://106.15.190.13:8080/nameplate/pix/other"},
            {"web_base_url": "https://user:secret@example.com"},
            {"scene_ids": ["thermal"]},
            {"unexpected": 1},
        ]
        for changes in cases:
            with (
                self.subTest(changes=changes),
                self.assertRaises(ValidationError),
            ):
                DemoConfig.model_validate(
                    CONFIG.model_dump(mode="json") | changes
                )

    def test_missing_zero_weighted_statistics_and_peaks(self) -> None:
        fields = [metric("temperature_c", "°C", 10, -500, 2000)]
        start = CONFIG.start
        values = [[0], [MISSING], [100], [900]]
        stats = aggregate(values, fields, start, 900, "daily")[0]["metrics"][
            "temperature_c"
        ]
        self.assertEqual(
            (stats["count"], stats["sum"], stats["min"], stats["max"]),
            (3, 1000, 0, 900),
        )
        self.assertEqual(stats["max_at"], start + 2700)
        missing = aggregate([[MISSING]], fields, start, 900, "daily")[0][
            "metrics"
        ]["temperature_c"]
        self.assertEqual(
            (missing["count"], missing["sum"], missing["min"]), (0, 0, None)
        )
        # Unequal valid counts: use sums/counts, never average daily means.
        days = aggregate([[0], [100], [900]], fields, start, 43200, "daily")
        self.assertEqual(
            sum(day["metrics"]["temperature_c"]["sum"] for day in days)
            / sum(day["metrics"]["temperature_c"]["count"] for day in days),
            1000 / 3,
        )

    def test_week_year_and_month_boundaries(self) -> None:
        from datetime import datetime

        start = int(
            datetime.fromisoformat("2024-12-30T00:00:00+08:00").timestamp()
        )
        fields = [metric("value", "1", 1)]
        rows = [[index] for index in range(8)]
        weekly = aggregate(rows, fields, start, 86400, "weekly")
        self.assertEqual(
            [item["period"] for item in weekly], ["2025-W01", "2025-W02"]
        )
        monthly = aggregate(rows, fields, start, 86400, "monthly")
        self.assertEqual(
            [item["period"] for item in monthly], ["2024-12", "2025-01"]
        )

    def test_bin_portability_truncation_and_bounds(self) -> None:
        fields = [metric("temperature_c", "°C", 10, -500, 2000)]
        with tempfile.TemporaryDirectory(dir=ROOT / ".tmp") as directory:
            path = Path(directory) / "test.bin"
            write_bin(
                path, fields, CONFIG.start, 900, [[-123], [0], [MISSING]]
            )
            self.assertEqual(
                path.read_bytes()[HEADER.size : HEADER.size + 4],
                b"\x85\xff\xff\xff",
            )
            self.assertEqual(
                read_bin(path, fields)[2], [[-123], [0], [MISSING]]
            )
            payload = path.read_bytes()
            for corrupt in (
                payload[:10],
                b"BADMAGIC" + payload[8:],
                payload[:-1],
                payload + b"x",
            ):
                path.write_bytes(corrupt)
                with self.assertRaises(ValueError):
                    read_bin(path, fields)
            for value in (2001, float("nan"), True):
                with self.subTest(value=value), self.assertRaises(ValueError):
                    write_bin(
                        Path(directory) / f"{value}.bin",
                        fields,
                        CONFIG.start,
                        900,
                        [[value]],
                    )

    def test_life_changes_only_on_openings(self) -> None:
        actions = events_for(CONFIG, "combined")["breaker"]
        opened, closed = actions[:2]
        before = life_at(actions, opened["timestamp"] - 1)
        after = life_at(actions, opened["timestamp"])
        after_close = life_at(actions, closed["timestamp"])
        self.assertLess(after[0], before[0])
        self.assertEqual(after[0:3], after_close[0:3])
        self.assertEqual(after_close[3], after[3] + 1)
        self.assertEqual(
            life_at(actions, closed["timestamp"] + 86400), after_close
        )

    def test_snapshot_identity_language_missing_and_bounds(self) -> None:
        baseline = read_json(DATA / "scenarios/normal/baseline.json")
        original = copy.deepcopy(baseline)
        pd = baseline["data"]["pd"]
        for suffix in ("mean_24h_pc", "peak_24h_pc"):
            self.assertEqual(
                len({pd[f"{phase}.{suffix}"] for phase in "ABC"}), 3
            )
        for phase in "ABC":
            self.assertLess(pd[f"{phase}.mean_24h_pc"],
                            pd[f"{phase}.peak_24h_pc"])
        zh = snapshot(baseline, CONFIG, 42, "zh-CN")
        en = snapshot(baseline, CONFIG, 42, "en")
        zh.pop("language")
        en.pop("language")
        self.assertEqual(zh, en)
        self.assertEqual(baseline, original)
        self.assertEqual(zh["as_of"], baseline["as_of"] + 42 * 30)
        for tick in (0, 1, 42, CONFIG.max_tick):
            current = snapshot(baseline, CONFIG, tick, "zh-CN")["data"]
            for point in range(1, 13):
                key = f"T{point:02d}.temperature_c"
                self.assertLessEqual(
                    abs(current["thermal"][key] - original["data"]["thermal"][key]),
                    8,
                )
            for field in ("ambient_c", "humidity_pct"):
                self.assertLessEqual(
                    abs(
                        current["environment"][field]
                        - original["data"]["environment"][field]
                    ),
                    8,
                )
            self.assertEqual(
                current["environment"]["ambient_c"]
                - current["environment"]["dew_point_c"],
                current["environment"]["dew_margin_k"],
            )
            for phase in "ABC":
                amplitude = f"{phase}.amplitude_pc"
                noise = f"{phase}.noise_pc"
                repetition = f"{phase}.repetition_hz"
                peak = f"{phase}.peak_24h_pc"
                pd = current["pd"]
                baseline_pd = original["data"]["pd"]
                self.assertLessEqual(abs(pd[amplitude] - baseline_pd[amplitude]), 8)
                self.assertLessEqual(abs(pd[noise] - baseline_pd[noise]), 3)
                self.assertEqual(pd[repetition], 100 + pd[amplitude] // 4)
                self.assertEqual(pd[peak], baseline_pd[peak])
                self.assertLessEqual(pd[amplitude], pd[peak])
        baseline["data"]["thermal"]["T08.temperature_c"] = MISSING
        self.assertEqual(
            snapshot(baseline, CONFIG, 42, "en")["data"]["thermal"][
                "T08.temperature_c"
            ],
            MISSING,
        )
        for tick, lang in (
            (-1, "en"),
            (True, "en"),
            (CONFIG.max_tick + 1, "en"),
            (0, "fr"),
        ):
            with self.assertRaises(ValueError):
                snapshot(baseline, CONFIG, tick, lang)

    def test_fallback_is_minimal_normal_and_separate(self) -> None:
        fallback_path = DATA.parents[3] / "pix_demo_firmware/fallback.json"
        fallback = read_json(fallback_path)
        self.assertEqual(fallback["scene_id"], "normal")
        self.assertEqual(len(fallback["temperatures_c_x10"]), 12)
        self.assertFalse(fallback["history_available"])
        self.assertEqual(fallback["status"], "fallback")
        self.assertNotIn("history", fallback)
        self.assertLess(fallback_path.stat().st_size, 8192)

    def test_nameplate_matches_confirmed_values(self) -> None:
        info = read_json(DATA / "config/device_info.json")
        fields = info["fields"]
        self.assertEqual(fields["manufacturer"]["value"], "Schneider Electric")
        self.assertNotIn("serial_number", fields)
        self.assertNotIn("dimensions_mm", fields)
        self.assertEqual(fields["cabinet_type"]["value"], "PIX")
        self.assertEqual(fields["power_frequency_withstand_kv"]["value"], 42)
        self.assertEqual(fields["short_time_withstand_ka"]["value"], 25)
        self.assertEqual(fields["short_time_duration_s"]["value"], 3)
        self.assertEqual(fields["ip"]["value"], "IP4X")
        self.assertFalse({"iac", "lsc", "partition_class"} & fields.keys())
        self.assertTrue(all(set(field) == {"value"} for field in fields.values()))
        fallback = read_json(DATA.parents[3] / "pix_demo_firmware/fallback.json")
        self.assertEqual(fallback["nameplate"], info)

    def test_reproducibility_copy_update_rollback_and_corruption(self) -> None:
        with tempfile.TemporaryDirectory(dir=ROOT / ".tmp") as directory:
            work = Path(directory)
            # Re-run generation independently, then compare every byte via manifests.
            tf, web = generate(CONFIG, work / "repeat")
            self.assertEqual(
                read_json(tf / "manifest.json"),
                read_json(DATA / "manifest.json"),
            )
            self.assertEqual(
                read_json(web / "manifest.json"),
                read_json(
                    DATA.parents[3]
                    / "pix_demo_web/versions"
                    / CONFIG.dataset_version
                    / "manifest.json"
                ),
            )
            card = work / "card/pix_demo"
            other = card.parent / "unrelated.txt"
            other.parent.mkdir(parents=True)
            other.write_text("preserve me", encoding="utf-8")
            installed = install(tf, card)
            select(
                card, CONFIG.dataset_version, web, True
            )  # Synthetic local test, no actual ECS.
            self.assertEqual(
                (card / "CURRENT").read_text().strip(), CONFIG.dataset_version
            )
            with self.assertRaises(ValueError):
                install(tf, card)
            config2 = DemoConfig.model_validate(
                CONFIG.model_dump(mode="json")
                | {
                    "dataset_version": "pix-demo-host-test-v2",
                    "seed": CONFIG.seed + 1,
                }
            )
            tf2, web2 = generate(config2, work / "update")
            installed2 = install(tf2, card)
            select(card, config2.dataset_version, web2, True)
            self.assertEqual(
                (card / "CURRENT").read_text().strip(), config2.dataset_version
            )
            select(card, CONFIG.dataset_version, web, True)
            self.assertEqual(
                (card / "CURRENT").read_text().strip(), CONFIG.dataset_version
            )
            bad = installed2 / "scenarios/normal/baseline.json"
            bad.write_bytes(bad.read_bytes() + b" ")
            with self.assertRaises(ValueError):
                select(card, config2.dataset_version, web2, True)
            self.assertEqual(
                (card / "CURRENT").read_text().strip(), CONFIG.dataset_version
            )
            with self.assertRaises(ValueError):
                select(card, CONFIG.dataset_version, web, False)
            with self.assertRaises(ValueError):
                select(card, "../escape", web, True)
            (installed / "unlisted.json").write_text("{}", encoding="utf-8")
            with self.assertRaises(ValueError):
                validate_manifest(installed)
            self.assertEqual(other.read_text(encoding="utf-8"), "preserve me")


if __name__ == "__main__":
    unittest.main()
