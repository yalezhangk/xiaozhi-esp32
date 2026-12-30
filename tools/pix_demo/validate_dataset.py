"""Validate PIX package integrity, time series, event semantics and shared exports."""

from __future__ import annotations

import argparse
import logging
import re
from pathlib import Path, PurePosixPath
from typing import Any

from contract import (
    MISSING,
    DemoConfig,
    Event,
    Manifest,
    Metric,
    aggregate,
    digest,
    load_config,
    month_ranges,
    read_bin,
    read_json,
    schemas,
    snapshot,
)
from generate_data import active_conditions, health, life_at

LOGGER = logging.getLogger(__name__)


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def validate_package_labels(root: Path) -> None:
    version = read_json(root / "config/settings.json")["dataset_version"]
    for path in root.rglob("*"):
        if path.suffix not in (".json", ".jsonl"):
            continue
        text = path.read_text(encoding="utf-8").replace(version, "")
        require(
            re.search(r"模拟|DEMO|simulat|synthetic|合成", text, re.IGNORECASE)
            is None,
            f"Forbidden package label in {path.relative_to(root)}",
        )


def validate_manifest(root: Path) -> tuple[Manifest, DemoConfig]:
    manifest = Manifest.model_validate_json(
        (root / "manifest.json").read_bytes()
    )
    config = load_config(root / "config" / "settings.json")
    require(
        (
            manifest.schema_version,
            manifest.dataset_version,
            manifest.device_id,
            manifest.timezone,
            manifest.history_start,
            manifest.history_end,
            manifest.sample_count_per_scene,
            manifest.scene_ids,
        )
        == (
            config.schema_version,
            config.dataset_version,
            config.device_id,
            config.timezone,
            config.start,
            config.end,
            config.count,
            list(config.scene_ids),
        ),
        "Manifest identity/window differs from settings",
    )
    actual = {
        path.relative_to(root).as_posix()
        for path in root.rglob("*")
        if path.is_file() and path != root / "manifest.json"
    }
    require(actual == set(manifest.files), "Missing or unlisted package files")
    for name, entry in manifest.files.items():
        path = PurePosixPath(name)
        require(
            not path.is_absolute()
            and ".." not in path.parts
            and "\\" not in name
            and ":" not in name,
            "Unsafe manifest path",
        )
        target = root / name
        require(
            target.resolve().is_relative_to(root.resolve()),
            "Package symlink escapes root",
        )
        require(
            target.stat().st_size == entry.bytes
            and digest(target) == entry.sha256,
            f"File size/hash mismatch: {name}",
        )
        if target.suffix == ".jsonl":
            require(
                len(target.read_bytes().splitlines()) == entry.rows,
                f"JSONL row count: {name}",
            )
    expected_schema = {
        key: [field.model_dump() for field in fields]
        for key, fields in schemas().items()
    }
    schema = read_json(root / "config" / "schema.json")
    require(
        schema["modules"] == expected_schema
        and schema["header_bytes"] == 32
        and schema["missing"] == MISSING,
        "Unsupported field/BIN schema",
    )
    points = read_json(root / "config" / "inventory.json")["points"]
    require(
        [item["id"] for item in points] == [f"T{i:02d}" for i in range(1, 13)],
        "Twelve ordered unique points required",
    )
    require(
        [item["phase"] for item in points] == list("ABC" * 4),
        "Point phase mapping",
    )
    return manifest, config


def read_events(
    root: Path, config: DemoConfig, scene: str
) -> dict[str, list[dict[str, Any]]]:
    result = {}
    ids: set[str] = set()
    for path in sorted(
        (root / "scenarios" / scene / "events").glob("*.jsonl")
    ):
        items = [
            Event.model_validate_json(line).model_dump()
            for line in path.read_bytes().splitlines()
        ]
        require(
            [item["timestamp"] for item in items]
            == sorted(item["timestamp"] for item in items),
            f"Unsorted events: {path}",
        )
        for item in items:
            require(
                item["id"] not in ids
                and item["scene_id"] == scene
                and item["kind"] == path.stem
                and config.start <= item["timestamp"] < config.end,
                "Invalid event identity/time",
            )
            ids.add(item["id"])
        result[path.stem] = items
    require(
        set(result)
        == {
            "breaker",
            "life",
            "protection",
            "switch",
            "alarm",
            "maintenance",
            "communication",
        },
        "Missing event stream",
    )
    actions = {item["id"]: item for item in result["breaker"]}
    require(
        len(actions) == 24,
        "Expected two open/close maintenance cycles per month",
    )
    previous = "close"
    for item in result["breaker"]:
        require(
            item["data"]["action"] != previous,
            "Breaker actions must alternate",
        )
        previous = item["data"]["action"]
    for item in result["life"]:
        action = actions.get(item["data"]["breaker_event_id"])
        require(
            action is not None
            and action["data"]["action"] == "open"
            and action["timestamp"] == item["timestamp"]
            and action["data"]["life_consumption_millipct"]
            == item["data"]["consumption_millipct"],
            "Life consumption must belong to an opening event",
        )
    require(len(result["life"]) == 12, "Life must change only on openings")
    for item in result["alarm"]:
        if item["data"]["module"] == "thermal":
            require(
                item["data"]["severity"] == "alarm",
                "Thermal threshold crossings must have alarm severity",
            )
    for item in result["protection"]:
        action = actions.get(item["data"]["breaker_event_id"])
        require(
            action is not None
            and action["data"]["short_circuit"]
            and action["timestamp"] == item["timestamp"]
            and action["data"]["break_current_a"]
            == item["data"]["fault_current_a"],
            "Protection fault/action association",
        )
    for item, action in zip(result["switch"], result["breaker"]):
        require(
            item["data"]["breaker_event_id"] == action["id"]
            and item["timestamp"] == action["timestamp"],
            "Position event/action association",
        )
    for item in result["maintenance"]:
        require(
            set(item["data"]["alarm_ids"]).issubset(ids),
            "Unknown maintenance alarm",
        )
    return result


def load_history(
    root: Path,
    config: DemoConfig,
    scene: str,
    module: str,
    fields: list[Metric],
    manifest: Manifest,
) -> list[list[int]]:
    result = []
    step = 86400 if module == "breaker_life" else 900
    for month, start, end in month_ranges(config):
        name = f"scenarios/{scene}/history/{module}-{month}.bin"
        first, interval, rows = read_bin(root / name, fields)
        require(
            (first, interval, len(rows))
            == (
                start + (85500 if module == "breaker_life" else 0),
                step,
                (end - start) // step,
            ),
            f"BIN time/index/count mismatch: {name}",
        )
        require(
            manifest.files[name].rows == len(rows),
            f"BIN manifest row count: {name}",
        )
        result.extend(rows)
    for period in ("daily", "weekly", "monthly"):
        expected = aggregate(
            result,
            fields,
            config.start + (85500 if module == "breaker_life" else 0),
            step,
            period,
        )
        if module == "breaker_life":
            for bucket in expected:
                bucket["start"] -= 85500
                bucket["end"] -= 85500
        actual = read_json(
            root
            / "scenarios"
            / scene
            / "aggregates"
            / f"{module}-{period}.json"
        )
        require(
            actual == expected,
            f"Aggregate differs from raw data: {scene}/{module}/{period}",
        )
    return result


def validate_semantics(
    config: DemoConfig,
    scene: str,
    rows: dict[str, list[list[int]]],
    baseline: dict[str, Any],
    events: dict[str, list[dict[str, Any]]],
) -> None:
    require(
        baseline["scene_id"] == scene
        and baseline["dataset_version"] == config.dataset_version
        and baseline["as_of"] == config.end - 900,
        "Baseline identity/window",
    )
    fields = schemas()
    for module, values in rows.items():
        require(
            baseline["data"][module]
            == dict(zip([field.name for field in fields[module]], values[-1])),
            f"Baseline differs from last history record: {module}",
        )
    previous_energy = (0, 0)
    action_index = 0
    mechanical = events["breaker"][0]["data"]["mechanical"]
    segments: dict[str, list[list[Any]]] = {}
    active_segments: dict[str, list[Any]] = {}
    for index, thermal in enumerate(rows["thermal"]):
        timestamp = config.start + index * 900
        while (
            action_index < len(events["breaker"])
            and events["breaker"][action_index]["timestamp"] <= timestamp
        ):
            mechanical = events["breaker"][action_index]["data"]["mechanical"]
            action_index += 1
        env, electrical, pd = (
            rows[key][index] for key in ("environment", "electrical", "pd")
        )
        require(env[3] == env[0] - env[2], "Dew margin")
        require(
            electrical[11] >= previous_energy[0]
            and electrical[12] >= previous_energy[1],
            "Energy must not decrease",
        )
        previous_energy = electrical[11], electrical[12]
        for point in range(12):
            (
                temperature,
                ambient,
                rise,
                expected,
                threshold,
                deviation,
                rate,
                current,
                load,
                online,
            ) = thermal[point * 10 : point * 10 + 10]
            require(
                ambient == env[0]
                and rise == temperature - ambient
                and deviation == temperature - expected
                and threshold == expected + 120
                and current == electrical[point % 3]
                and load == electrical[13]
                and online == 1,
                "Thermal units/model/cross-module association",
            )
            if index:
                require(
                    rate
                    == (temperature - rows["thermal"][index - 1][point * 10])
                    * 4,
                    "Thermal rate is not K/h",
                )
        for phase in range(3):
            amplitudes = [
                item[phase * 6]
                for item in rows["pd"][max(0, index - 95) : index + 1]
            ]
            require(
                pd[phase * 6 + 3] == round(sum(amplitudes) / len(amplitudes)),
                "24-hour PD mean",
            )
            require(pd[phase * 6 + 4] == max(amplitudes), "24-hour PD peak")
        data = {
            key: dict(
                zip([field.name for field in fields[key]], rows[key][index])
            )
            for key in ("thermal", "environment", "pd", "electrical")
        }
        conditions_at_time = active_conditions(data, mechanical)
        for module in list(active_segments):
            if module not in conditions_at_time:
                active_segments.pop(module)[2] = timestamp
        for module, evidence in conditions_at_time.items():
            if module not in active_segments:
                segment = [timestamp, timestamp, None, evidence]
                segments.setdefault(module, []).append(segment)
                active_segments[module] = segment
            active_segments[module][1] = timestamp
            active_segments[module][3] = evidence
    recorded: dict[str, list[list[Any]]] = {}
    for item in events["alarm"]:
        data = item["data"]
        recorded.setdefault(data["module"], []).append(
            [
                item["timestamp"],
                data["last_observed_at"],
                data["recovered_at"],
                (data["value"], data["threshold"], data["field"]),
            ]
        )
    require(
        recorded == segments,
        "Historical alarm onset/recovery/evidence differ from raw records",
    )
    for day, row in enumerate(rows["breaker_life"]):
        require(
            row
            == life_at(events["breaker"], config.start + day * 86400 + 85500),
            "Daily electrical life/counters differ from opening events",
        )
    conditions = active_conditions(baseline["data"], baseline["mechanical"])
    require(baseline["health"] == health(), "Fixed health display mismatch")
    active = [
        item for item in events["alarm"] if item["data"]["status"] == "active"
    ]
    require(
        set(baseline["active_alarm_ids"]) == {item["id"] for item in active},
        "Active alarm IDs",
    )
    require(
        set(conditions) == {item["data"]["module"] for item in active},
        "Active alarms inconsistent",
    )
    for item in events["alarm"]:
        data = item["data"]
        require(
            item["timestamp"] <= data["last_observed_at"] < config.end,
            "Alarm evidence time",
        )
        require(
            data["recovered_at"] is None
            if data["status"] == "active"
            else item["timestamp"] < data["recovered_at"] < config.end,
            "Alarm recovery",
        )
    for item in active:
        value, threshold, field = conditions[item["data"]["module"]]
        require(
            (
                item["data"]["value"],
                item["data"]["threshold"],
                item["data"]["field"],
            )
            == (value, threshold, field),
            "Alarm evidence differs from current measurements",
        )
    expected = {
        "normal": set(),
        "thermal": {"thermal"},
        "humid": {"environment"},
        "breaker": {"breaker"},
        "pd": {"pd"},
        "combined": {"thermal", "environment", "breaker", "pd"},
    }
    require(
        set(conditions) == expected[scene],
        "Fault scenario contamination or missing anomaly",
    )
    if scene in ("thermal", "combined"):
        values = baseline["data"]["thermal"]
        hottest = max(
            range(1, 13), key=lambda p: values[f"T{p:02d}.temperature_c"]
        )
        require(hottest == 8, "Thermal demonstration must identify T08")


def validate_reports(
    root: Path,
    config: DemoConfig,
    scene: str,
    rows: dict[str, list[list[int]]],
    events: dict[str, Any],
) -> None:
    reports = read_json(
        root / "scenarios" / scene / "reports" / "report_summary.json"
    )
    require(
        len(reports) == (7 if scene == "normal" else 8),
        "Missing report summaries",
    )
    for report in reports:
        start, end = report["start"], report["end"]
        require(
            config.start <= start < end <= config.end
            and report["scene_id"] == scene
            and report["dataset_version"] == config.dataset_version,
            "Report identity/window",
        )
        for module, fields in schemas().items():
            step = 86400 if module == "breaker_life" else 900
            first = (start - config.start) // step
            last = (end - config.start) // step
            expected = aggregate(
                rows[module][first:last],
                fields,
                start + (85500 if module == "breaker_life" else 0),
                step,
                "daily" if report["id"].endswith("-abnormal") else "monthly",
            )
            if module == "breaker_life":
                for bucket in expected:
                    bucket["start"] -= 85500
                    bucket["end"] -= 85500
            require(
                report["statistics"][module] == expected,
                "Report statistics differ from history",
            )
        for kind, items in events.items():
            require(
                report["event_ids"][kind]
                == [
                    item["id"]
                    for item in items
                    if start <= item["timestamp"] < end
                ],
                "Report event window",
            )
        for action, statistics in report["mechanical_statistics"].items():
            selected = [
                item
                for item in events["breaker"]
                if start <= item["timestamp"] < end
                and item["data"]["action"] == action
            ]
            for field, actual in statistics.items():
                values = [
                    item["data"]["mechanical"][field] for item in selected
                ]
                require(
                    actual
                    == {
                        "count": len(values),
                        "sum": round(sum(values), 6),
                        "min": min(values) if values else None,
                        "max": max(values) if values else None,
                    },
                    "Report mechanical statistics",
                )


def validate_pair(tf: Path, web: Path) -> None:
    tf_manifest, config = validate_manifest(tf)
    web_manifest, web_config = validate_manifest(web)
    validate_package_labels(tf)
    validate_package_labels(web)
    require(
        tf_manifest.package == "tf" and web_manifest.package == "web",
        "Package roles",
    )
    require(
        config == web_config
        and tf_manifest.source_sha256 == web_manifest.source_sha256,
        "TF and Web do not share configuration/source",
    )
    for name, entry in tf_manifest.files.items():
        require(
            name in web_manifest.files and entry == web_manifest.files[name],
            f"TF/Web divergence: {name}",
        )
    require(
        not any(name.startswith("media/") for name in tf_manifest.files),
        "Full media in TF",
    )
    vectors = read_json(tf / "golden_vectors.json")
    require(
        len(vectors) == 16, "Expected two scenes x four ticks x two languages"
    )
    for scene in config.scene_ids:
        LOGGER.info("Validating raw records, statistics and events: %s", scene)
        rows = {
            module: load_history(
                tf, config, scene, module, fields, tf_manifest
            )
            for module, fields in schemas().items()
        }
        events = read_events(tf, config, scene)
        baseline = read_json(tf / "scenarios" / scene / "baseline.json")
        validate_semantics(config, scene, rows, baseline, events)
        validate_reports(tf, config, scene, rows, events)
        expected = [
            snapshot(baseline, config, tick, lang)
            for tick in (0, 1, 42, config.max_tick)
            for lang in ("zh-CN", "en")
        ]
        require(
            [item for item in vectors if item["scene_id"] == scene]
            == expected,
            "Snapshot golden vectors differ from specification",
        )
        index = read_json(tf / "scenarios" / scene / "media_index.json")
        ids = {item["id"] for item in index}
        require(
            all(
                item["data"]["waveform_id"] in ids
                for item in events["breaker"]
            ),
            "Unknown waveform reference",
        )
        for item in index:
            path = item["web_path"]
            require(path in web_manifest.files, f"Missing Web media: {path}")
            data = read_json(web / path)
            require(
                data["kind"] == item["kind"],
                "Media metadata",
            )
            if item["kind"] == "waveform":
                require(
                    len(data["channels"]) == 3
                    and data["event_ids"]
                    and all(
                        len(channel["samples"]) == item["sample_count"]
                        for channel in data["channels"]
                    ),
                    "Waveform samples",
                )
            else:
                require(
                    len(data["points"]) == item["point_count"], "PRPD samples"
                )
    LOGGER.info(
        "PASS: integrity, normal and thermal scenes, history, aggregates, events, reports and snapshots"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tf", type=Path, required=True)
    parser.add_argument("--web", type=Path, required=True)
    args = parser.parse_args()
    try:
        validate_pair(args.tf, args.web)
    except (OSError, ValueError, KeyError, TypeError):
        LOGGER.exception("PIX dataset validation failed")
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s"
    )
    raise SystemExit(main())
