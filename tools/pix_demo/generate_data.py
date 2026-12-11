"""Generate and validate independent, immutable PIX TF and Web version packages."""

from __future__ import annotations

import argparse
import hashlib
import logging
import math
import shutil
from collections import deque
from pathlib import Path
from typing import Any

from contract import (
    ROOT,
    DemoConfig,
    Event,
    aggregate,
    digest,
    json_bytes,
    load_config,
    month_ranges,
    schemas,
    snapshot,
    write_bin,
    write_json,
)

LOGGER = logging.getLogger(__name__)
MODULES = ("thermal", "environment", "breaker", "pd", "electrical")
GROUPS = (
    ("busbar", "主母线搭接", "Main busbar joint"),
    ("upper", "断路器上触臂", "Circuit breaker upper contact arm"),
    ("lower", "断路器下触臂", "Circuit breaker lower contact arm"),
    ("cable", "电缆搭接", "Cable joint"),
)


def inventory() -> dict[str, Any]:
    points = []
    for index in range(12):
        group, zh, en = GROUPS[index // 3]
        points.append(
            {
                "id": f"T{index + 1:02d}",
                "group": group,
                "phase": "ABC"[index % 3],
                "zh-CN": zh,
                "en": en,
                "source": "DEMO",
                "sensor_id": f"TH-{index + 1:02d}",
            }
        )
    names = (
        (
            "thermal",
            "TH110-Y",
            "测温及动态温升",
            "Temperature and dynamic rise",
        ),
        ("environment", "CL110-Y", "环境监测", "Environmental monitoring"),
        (
            "breaker",
            "EvoPacT HVX / BM100 / MC110 / VI110",
            "断路器及电寿命",
            "Circuit breaker and electrical life",
        ),
        ("pd", "PD100", "局部放电", "Partial discharge"),
        ("electrical", "P3/P5", "保护及电气", "Protection and electrical"),
    )
    return {
        "points": points,
        "modules": [
            {
                "id": key,
                "suggested_model": model,
                "zh-CN": zh,
                "en": en,
                "source": "DEMO",
                "selection_status": "UNVERIFIED",
                "online": True,
            }
            for key, model, zh, en in names
        ],
    }


def device_info(config: DemoConfig) -> dict[str, Any]:
    # No approved nameplate/BOM is available. Every illustrative value is labeled.
    values = {
        "manufacturer": "Schneider Electric (identity pending approval)",
        "cabinet_type": "PIX",
        "serial_number": "DEMO-PIX-AH01",
        "manufactured_on": "2026-01-01",
        "commissioned_on": "2026-06-01",
        "rated_voltage_kv": 12,
        "rated_current_a": 1250,
        "rated_frequency_hz": 50,
        "short_time_withstand_ka": 25,
        "short_time_duration_s": 3,
        "power_frequency_withstand_kv": 28,
        "lightning_impulse_withstand_kv": 75,
        "ip": "PENDING",
        "iac": "PENDING",
        "lsc": "PENDING",
        "partition_class": "PENDING",
        "dimensions_mm": None,
    }
    return {
        "device_id": config.device_id,
        "demo": True,
        "fields": {
            key: {
                "value": value,
                "source": "DEMO",
                "approval_status": "UNVERIFIED",
            }
            for key, value in values.items()
        },
        "approved_documents": [],
        "real_control_supported": False,
    }


def event(
    config: DemoConfig,
    scene: str,
    kind: str,
    timestamp: int,
    number: int,
    data: dict[str, Any],
) -> dict[str, Any]:
    value = Event(
        id=f"{scene}-{kind}-{number:04d}",
        timestamp=timestamp,
        scene_id=scene,
        kind=kind,
        data=data,
    )
    return value.model_dump()


def events_for(
    config: DemoConfig, scene: str
) -> dict[str, list[dict[str, Any]]]:
    result: dict[str, list[dict[str, Any]]] = {
        key: []
        for key in (
            "breaker",
            "life",
            "protection",
            "switch",
            "alarm",
            "maintenance",
            "communication",
        )
    }
    number = 0
    for month, start, _ in month_ranges(config):
        for day in (5, 25):
            opened = start + (day - 1) * 86400 + 10 * 3600
            fault = (
                scene == "combined"
                and month == list(month_ranges(config))[-1][0]
                and day == 25
            )
            for action, timestamp in (
                ("open", opened),
                ("close", opened + 900),
            ):
                number += 1
                bad = (
                    scene in ("breaker", "combined")
                    and timestamp >= config.end - 14 * 86400
                    and action == "close"
                )
                current = 6000 if fault else 480 + number * 2
                mechanical = {
                    "opening_time_ms": 33.0,
                    "closing_time_ms": 78.0 if bad else 48.0,
                    "opening_speed_m_s": 1.3,
                    "closing_speed_m_s": 0.8 if bad else 1.1,
                    "travel_mm": 12.0,
                    "rebound_mm": 1.5 if bad else 0.5,
                    "overtravel_abc_mm": [3.1, 3.0, 3.2],
                    "gap_abc_mm": [11.9, 12.0, 12.1],
                    "synchronism_ms": 3.5 if bad else 1.0,
                    "coil_peak_a": 7.5 if bad else 4.5,
                    "motor_peak_a": 3.2,
                    "charging_time_s": 8.0,
                }
                action_event = event(
                    config,
                    scene,
                    "breaker",
                    timestamp,
                    number,
                    {
                        "action": action,
                        "mechanical": mechanical,
                        "break_current_a": current
                        if action == "open"
                        else None,
                        "short_circuit": fault and action == "open",
                        "life_consumption_millipct": (500 if fault else 2)
                        if action == "open"
                        else 0,
                        "waveform_id": f"{scene}-{'abnormal' if bad else 'normal'}-{action}",
                    },
                )
                result["breaker"].append(action_event)
                result["switch"].append(
                    event(
                        config,
                        scene,
                        "switch",
                        timestamp,
                        number,
                        {
                            "breaker": "open"
                            if action == "open"
                            else "closed",
                            "truck": "service",
                            "earth_switch": "open",
                            "interlock_ok": True,
                            "breaker_event_id": action_event["id"],
                        },
                    )
                )
                if action == "open":
                    result["life"].append(
                        event(
                            config,
                            scene,
                            "life",
                            timestamp,
                            number,
                            {
                                "breaker_event_id": action_event["id"],
                                "consumption_millipct": action_event["data"][
                                    "life_consumption_millipct"
                                ],
                                "break_current_a": current,
                                "short_circuit": fault,
                            },
                        )
                    )
                    if fault:
                        result["protection"].append(
                            event(
                                config,
                                scene,
                                "protection",
                                timestamp,
                                number,
                                {
                                    "function": "50/51",
                                    "fault_type": "simulated_overcurrent",
                                    "fault_current_a": current,
                                    "breaker_event_id": action_event["id"],
                                    "cleared_at": timestamp + 900,
                                },
                            )
                        )
    result["communication"].append(
        event(
            config,
            scene,
            "communication",
            config.start,
            1,
            {"module_ids": list(MODULES), "online": True, "quality": "valid"},
        )
    )
    result["maintenance"].append(
        event(
            config,
            scene,
            "maintenance",
            config.start + 86400,
            1,
            {
                "type": "simulated_inspection",
                "alarm_ids": [],
                "recommendation_id": "QUALIFIED_INSPECTION",
                "status": "completed",
            },
        )
    )
    return result


def life_at(actions: list[dict[str, Any]], timestamp: int) -> list[int]:
    happened = [item for item in actions if item["timestamp"] <= timestamp]
    openings = [item for item in happened if item["data"]["action"] == "open"]
    remaining = 90000 - sum(
        item["data"]["life_consumption_millipct"] for item in openings
    )
    return [
        remaining,
        remaining * 10000 // 100000,
        remaining * 30 // 100000,
        1200 + len(happened),
        2 + sum(item["data"]["short_circuit"] for item in openings),
        int(openings[-1]["data"]["break_current_a"] * 10) if openings else 0,
    ]


def active_conditions(
    data: dict[str, dict[str, int]], mechanical: dict[str, Any]
) -> dict[str, tuple[int, int, str]]:
    t, env, pd = data["thermal"], data["environment"], data["pd"]
    result = {}
    if t["T08.temperature_c"] > t["T08.threshold_c"]:
        result["thermal"] = (
            t["T08.temperature_c"],
            t["T08.threshold_c"],
            "T08.temperature_c",
        )
    if env["humidity_pct"] >= 850:
        result["environment"] = (env["humidity_pct"], 850, "humidity_pct")
    if mechanical["closing_time_ms"] > 65:
        result["breaker"] = (
            round(mechanical["closing_time_ms"] * 10),
            650,
            "closing_time_ms",
        )
    if pd["B.amplitude_pc"] > 1000:
        result["pd"] = (pd["B.amplitude_pc"], 1000, "B.amplitude_pc")
    if data["electrical"]["protection_active"]:
        result["electrical"] = (1, 0, "protection_active")
    return result


def health(conditions: dict[str, Any]) -> dict[str, Any]:
    scores = {
        module: 60 if module in conditions else 100 for module in MODULES
    }
    score = sum(scores.values()) // 5
    status = "severe" if score < 70 else "alarm" if conditions else "normal"
    return {
        "index": score,
        "status": status,
        "modules": scores,
        "rule": "demo-model-1: equal weights; active module=60, otherwise=100",
    }


def histories(
    config: DemoConfig, scene: str, events: dict[str, list[dict[str, Any]]]
) -> tuple[dict[str, list[list[int]]], dict[str, Any]]:
    definitions = schemas()
    rows: dict[str, list[list[int]]] = {key: [] for key in definitions}
    energy, reactive = 100000.0, 40000.0
    previous: list[int] | None = None
    pd_window: list[deque[tuple[int, int]]] = [deque() for _ in range(3)]
    alarms: dict[str, dict[str, Any]] = {}
    last_data: dict[str, dict[str, int]] = {}
    mechanical = events["breaker"][0]["data"]["mechanical"]
    action_index = 0
    latest_action: dict[str, Any] | None = None
    for index in range(config.count):
        timestamp = config.start + index * 900
        while (
            action_index < len(events["breaker"])
            and events["breaker"][action_index]["timestamp"] <= timestamp
        ):
            latest_action = events["breaker"][action_index]
            mechanical = latest_action["data"]["mechanical"]
            action_index += 1
        day = index // 96
        angle = 2 * math.pi * (index % 96) / 96
        seasonal = 4 * math.sin(2 * math.pi * day / 365)
        ambient = round((24 + seasonal + 2 * math.sin(angle)) * 10)
        load = round(
            560 + 120 * math.sin(angle - 0.8) + (config.seed + day * 19) % 31
        )
        progress = max(
            0.0, (timestamp - (config.end - 14 * 86400)) / (14 * 86400 - 900)
        )
        humid = scene in ("humid", "combined")
        humidity = round(
            550 + 35 * math.sin(angle) + (390 * progress if humid else 0)
        )
        rh = humidity / 10
        gamma = math.log(rh / 100) + 17.62 * (ambient / 10) / (
            243.12 + ambient / 10
        )
        dew = round(243.12 * gamma / (17.62 - gamma) * 10)
        margin = ambient - dew
        environment = [
            ambient,
            humidity,
            dew,
            margin,
            2
            if humidity >= 850 and margin <= 30
            else 1
            if humidity >= 800
            else 0,
            1,
            950 - day // 20,
        ]
        currents = [
            round(1250 * load / 1000 * factor * 10)
            for factor in (0.99, 1.01, 1.0)
        ]
        apparent = math.sqrt(3) * 12 * sum(currents) / 30
        active, kvar = apparent * 0.94, apparent * math.sqrt(1 - 0.94**2)
        # Stored cumulative energies include this interval's consumption.
        energy += active / 4
        reactive += kvar / 4
        protection_active = int(
            any(
                item["timestamp"] <= timestamp < item["data"]["cleared_at"]
                for item in events["protection"]
            )
        )
        electrical = [
            *currents,
            12000,
            11990,
            12010,
            50000,
            round(active * 10),
            round(kvar * 10),
            round(apparent * 10),
            940,
            round(energy),
            round(reactive),
            load,
            10,
            1,
            1,
            protection_active,
        ]
        thermal = []
        for point in range(12):
            expected = (
                ambient + 70 + (load * load * (20 + point // 3)) // 100000
            )
            deviation = ((config.seed + point * 13 + index // 16) % 7) - 3
            if point == 7 and scene in ("thermal", "combined"):
                deviation += round(250 * progress)
            temperature = expected + deviation
            rate = (
                0
                if previous is None
                else (temperature - previous[point * 10]) * 4
            )
            thermal.extend(
                [
                    temperature,
                    ambient,
                    temperature - ambient,
                    expected,
                    expected + 120,
                    deviation,
                    rate,
                    currents[point % 3],
                    load,
                    1,
                ]
            )
        previous = thermal
        pd_values = []
        for phase in range(3):
            amplitude = 180 + ((config.seed + index * 3 + phase * 7) % 41)
            if phase == 1 and scene in ("pd", "combined"):
                amplitude += round(1650 * progress)
            window = pd_window[phase]
            while window and window[0][0] <= index - 96:
                window.popleft()
            while window and window[-1][1] <= amplitude:
                window.pop()
            window.append((index, amplitude))
            pd_values.extend(
                [
                    amplitude,
                    80 + phase * 5,
                    100 + amplitude // 4,
                    window[0][1],
                    int(amplitude > 1000),
                ]
            )
        for key, values in (
            ("thermal", thermal),
            ("environment", environment),
            ("electrical", electrical),
            ("pd", pd_values),
        ):
            rows[key].append(values)
        if index % 96 == 95:
            rows["breaker_life"].append(life_at(events["breaker"], timestamp))
        last_data = {
            key: dict(
                zip([field.name for field in definitions[key]], rows[key][-1])
            )
            for key in ("thermal", "environment", "electrical", "pd")
        }
        conditions = active_conditions(last_data, mechanical)
        for module in list(alarms):
            if module not in conditions:
                alarms.pop(module)["data"].update(
                    status="recovered", recovered_at=timestamp
                )
        for module, (value, threshold, field) in conditions.items():
            if module not in alarms:
                alarm = event(
                    config,
                    scene,
                    "alarm",
                    timestamp,
                    len(events["alarm"]) + 1,
                    {
                        "module": module,
                        "device_id": config.device_id,
                        "point_id": "T08" if module == "thermal" else None,
                        "field": field,
                        "value": value,
                        "threshold": threshold,
                        "scale": 10 if module != "electrical" else 1,
                        "severity": "warning",
                        "status": "active",
                        "recovered_at": None,
                        "last_observed_at": timestamp,
                        "evidence": "synthetic_threshold_crossing",
                        "cause_id": f"CAUSE_{module.upper()}",
                        "recommendation_id": "QUALIFIED_INSPECTION",
                    },
                )
                events["alarm"].append(alarm)
                alarms[module] = alarm
            alarms[module]["data"].update(
                value=value, threshold=threshold, last_observed_at=timestamp
            )
    life = life_at(events["breaker"], config.end - 900)
    last_data["breaker_life"] = dict(
        zip([field.name for field in definitions["breaker_life"]], life)
    )
    conditions = active_conditions(last_data, mechanical)
    baseline = {
        "schema_version": 1,
        "dataset_version": config.dataset_version,
        "device_id": config.device_id,
        "scene_id": scene,
        "demo": True,
        "snapshot_id": 0,
        "as_of": config.end - 900,
        "status": "ok",
        "source": "DEMO_FIXED_HISTORY",
        "data": last_data,
        "mechanical": mechanical,
        "last_breaker_event_id": latest_action["id"]
        if latest_action
        else None,
        "positions": {
            "breaker": "closed",
            "truck": "service",
            "earth_switch": "open",
            "interlock_ok": True,
        },
        "health": health(conditions),
        "active_alarm_ids": [item["id"] for item in alarms.values()],
    }
    return rows, baseline


def media(
    events: dict[str, list[dict[str, Any]]], scene: str
) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    arrays: dict[str, Any] = {}
    index = []
    for action in events["breaker"]:
        key = action["data"]["waveform_id"]
        if key in arrays:
            continue
        abnormal = "abnormal" in key
        coil, motor, travel = [], [], []
        action_ms = (
            (78 if abnormal else 48)
            if action["data"]["action"] == "close"
            else 33
        )
        for sample in range(256):
            t = min(1.0, sample / action_ms)
            coil.append(
                round(
                    (7.5 if abnormal else 4.5) * math.sin(math.pi * t) ** 2, 3
                )
            )
            motor.append(
                round(
                    3.2 * math.sin(math.pi * min(1.0, sample * 32 / 8000)), 3
                )
            )
            travel.append(round(12 * t, 3))
        arrays[key] = {
            "demo": True,
            "kind": "waveform",
            "event_ids": [
                item["id"]
                for item in events["breaker"]
                if item["data"]["waveform_id"] == key
            ],
            "action_time_ms": action_ms,
            "channels": [
                {
                    "id": channel,
                    "unit": unit,
                    "sampling_interval_ms": step,
                    "start_ms": 0,
                    "samples": samples,
                }
                for channel, unit, step, samples in (
                    ("coil", "A", 1, coil),
                    ("motor", "A", 32, motor),
                    ("travel", "mm", 1, travel),
                )
            ],
        }
        index.append(
            {
                "id": key,
                "kind": "waveform",
                "sample_count": 256,
                "summary": "DEMO abnormal coil"
                if abnormal
                else "DEMO normal action",
                "web_path": f"media/{key}.json",
            }
        )
    for phase in "ABC":
        key = f"{scene}-prpd-{phase}"
        abnormal = phase == "B" and scene in ("pd", "combined")
        points = [
            [angle, amplitude, (angle * 7 + amplitude * 3) % 23 + 1]
            for angle in range(0, 360, 10)
            for amplitude in (20, 50, 100, 185)
            if amplitude == 20
            or (abnormal and abs(math.sin(math.radians(angle))) > 0.85)
        ]
        arrays[key] = {
            "demo": True,
            "kind": "prpd",
            "phase": phase,
            "columns": ["phase_deg", "amplitude_pc", "count"],
            "points": points,
            "classification": "synthetic_internal_like"
            if abnormal
            else "background",
        }
        index.append(
            {
                "id": key,
                "kind": "prpd",
                "phase": phase,
                "point_count": len(points),
                "summary": "DEMO synthetic PRPD",
                "web_path": f"media/{key}.json",
            }
        )
    return index, arrays


def report_summaries(
    config: DemoConfig,
    scene: str,
    monthly: dict[str, Any],
    events: dict[str, list[dict[str, Any]]],
) -> list[dict[str, Any]]:
    windows = [
        (month, start, end) for month, start, end in month_ranges(config)
    ]
    windows.append(("half-year", config.start, config.end))
    if scene != "normal":
        windows.append(("abnormal", config.end - 14 * 86400, config.end))
    reports = []
    for name, start, end in windows:
        # Special reports use an explicit fortnight window, derived separately below.
        stats = {
            module: [
                bucket
                for bucket in buckets
                if bucket["start"] >= start and bucket["end"] <= end
            ]
            for module, buckets in monthly.items()
        }
        actions = [
            item
            for item in events["breaker"]
            if start <= item["timestamp"] < end
        ]
        mechanical_stats = {}
        for action in ("open", "close"):
            selected = [
                item for item in actions if item["data"]["action"] == action
            ]
            mechanical_stats[action] = {}
            for field in (
                "opening_time_ms",
                "closing_time_ms",
                "opening_speed_m_s",
                "closing_speed_m_s",
                "travel_mm",
                "rebound_mm",
                "synchronism_ms",
                "coil_peak_a",
                "motor_peak_a",
                "charging_time_s",
            ):
                values = [
                    item["data"]["mechanical"][field] for item in selected
                ]
                mechanical_stats[action][field] = {
                    "count": len(values),
                    "sum": round(sum(values), 6),
                    "min": min(values) if values else None,
                    "max": max(values) if values else None,
                }
        scores = []
        for timestamp in range(start, end, 900):
            modules = {
                item["data"]["module"]
                for item in events["alarm"]
                if item["timestamp"] <= timestamp
                and (
                    item["data"]["recovered_at"] is None
                    or timestamp < item["data"]["recovered_at"]
                )
            }
            scores.append(100 - 8 * len(modules))
        reports.append(
            {
                "id": f"{scene}-{name}",
                "scene_id": scene,
                "dataset_version": config.dataset_version,
                "demo": True,
                "start": start,
                "end": end,
                "generated_at": config.end,
                "statistics": stats,
                "mechanical_statistics": mechanical_stats,
                "health_statistics": {
                    "count": len(scores),
                    "sum": sum(scores),
                    "min": min(scores),
                    "max": max(scores),
                },
                "event_ids": {
                    kind: [
                        item["id"]
                        for item in items
                        if start <= item["timestamp"] < end
                    ]
                    for kind, items in events.items()
                },
                "recommendation_id": "QUALIFIED_INSPECTION",
            }
        )
    return reports


def export_scene(
    root: Path, config: DemoConfig, scene: str
) -> tuple[dict[str, Any], dict[str, Any]]:
    events = events_for(config, scene)
    rows, baseline = histories(config, scene, events)
    scene_root = root / "scenarios" / scene
    write_json(scene_root / "baseline.json", baseline)
    monthly = {}
    for module, fields in schemas().items():
        step = 86400 if module == "breaker_life" else 900
        start = config.start + (85500 if module == "breaker_life" else 0)
        for month, first, end in month_ranges(config):
            selected = rows[module][
                (first - config.start) // step : (end - config.start) // step
            ]
            write_bin(
                scene_root / "history" / f"{module}-{month}.bin",
                fields,
                first + (85500 if module == "breaker_life" else 0),
                step,
                selected,
            )
        for period in ("daily", "weekly", "monthly"):
            buckets = aggregate(rows[module], fields, start, step, period)
            # Daily life snapshots represent a local day, not a following 24h interval.
            if module == "breaker_life":
                for bucket in buckets:
                    bucket["start"] -= 85500
                    bucket["end"] -= 85500
            write_json(
                scene_root / "aggregates" / f"{module}-{period}.json", buckets
            )
            if period == "monthly":
                monthly[module] = buckets
    for kind, items in events.items():
        path = scene_root / "events" / f"{kind}.jsonl"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"".join(json_bytes(item) for item in items))
    index, arrays = media(events, scene)
    write_json(scene_root / "media_index.json", index)
    summaries = report_summaries(config, scene, monthly, events)
    if scene != "normal":
        special = summaries[-1]
        for module, fields in schemas().items():
            step = 86400 if module == "breaker_life" else 900
            offset = (special["start"] - config.start) // step
            start = special["start"] + (
                85500 if module == "breaker_life" else 0
            )
            special["statistics"][module] = aggregate(
                rows[module][offset:], fields, start, step, "daily"
            )
            if module == "breaker_life":
                for bucket in special["statistics"][module]:
                    bucket["start"] -= 85500
                    bucket["end"] -= 85500
    write_json(scene_root / "reports" / "report_summary.json", summaries)
    return baseline, arrays


def file_rows(path: Path) -> int:
    if path.suffix == ".bin":
        from contract import HEADER

        with path.open("rb") as stream:
            return int(HEADER.unpack(stream.read(HEADER.size))[-1])
    if path.suffix == ".jsonl":
        with path.open("rb") as stream:
            return sum(1 for _ in stream)
    return 1


def make_manifest(
    root: Path, config: DemoConfig, source_hash: str, package: str
) -> None:
    from contract import Manifest

    files = {
        path.relative_to(root).as_posix(): {
            "sha256": digest(path),
            "bytes": path.stat().st_size,
            "rows": file_rows(path),
        }
        for path in sorted(root.rglob("*"))
        if path.is_file() and path.name != "manifest.json"
    }
    manifest = Manifest(
        schema_version=1,
        dataset_version=config.dataset_version,
        generator_version=config.generator_version,
        algorithm_version=config.algorithm_version,
        device_id=config.device_id,
        timezone=config.timezone,
        history_start=config.start,
        history_end=config.end,
        sampling_seconds=900,
        sample_count_per_scene=config.count,
        scene_ids=list(config.scene_ids),
        source_sha256=source_hash,
        package=package,
        demo=True,
        files=files,
    )
    write_json(root / "manifest.json", manifest.model_dump())


def generate(config: DemoConfig, output: Path) -> tuple[Path, Path]:
    tf = (
        output
        / "pix_demo_tf"
        / "pix_demo"
        / "versions"
        / config.dataset_version
    )
    web = output / "pix_demo_web" / "versions" / config.dataset_version
    if tf.exists() or web.exists():
        raise FileExistsError(
            "Version already exists; use a new output directory or version"
        )
    tf.mkdir(parents=True)
    source = hashlib.sha256(json_bytes(config.model_dump(mode="json")))
    for name in (
        "contract.py",
        "generate_data.py",
        "validate_dataset.py",
        "snapshot.mjs",
    ):
        source.update((Path(__file__).parent / name).read_bytes())
    source.update(
        (
            ROOT / "main/boards/alientek/atk-dnesp32s3/pix_snapshot.h"
        ).read_bytes()
    )
    source_hash = source.hexdigest()
    settings = config.model_dump(mode="json")
    write_json(tf / "config" / "settings.json", settings)
    write_json(tf / "config" / "inventory.json", inventory())
    write_json(tf / "config" / "device_info.json", device_info(config))
    write_json(
        tf / "config" / "scenarios.json",
        [
            {"id": key, "zh-CN": zh, "en": en, "demo": True}
            for key, zh, en in (
                ("normal", "正常运行", "Normal operation"),
                ("thermal", "温升异常", "Temperature rise anomaly"),
                ("humid", "环境高湿", "High humidity"),
                ("breaker", "断路器机械异常", "Breaker mechanical anomaly"),
                ("pd", "局放异常", "Partial discharge anomaly"),
                ("combined", "综合异常", "Combined anomalies"),
            )
        ],
    )
    write_json(
        tf / "assets" / "terms.json",
        {
            key: {"zh-CN": zh, "en": en}
            for key, zh, en in (
                ("temperature_c", "测点温度", "Point temperature"),
                ("ambient_c", "环境温度", "Ambient temperature"),
                ("rise_k", "实际温升", "Actual temperature rise"),
                ("expected_c", "预期温度", "Expected temperature"),
                ("threshold_c", "动态阈值", "Dynamic threshold"),
                (
                    "deviation_k",
                    "预期偏差",
                    "Deviation from expected temperature",
                ),
                ("rate_k_h", "温度变化速率", "Temperature rate of change"),
                ("load_pct", "负载率", "Load ratio"),
                ("humidity_pct", "相对湿度", "Relative humidity"),
                ("dew_point_c", "露点", "Dew point"),
                (
                    "dew_margin_k",
                    "环境温度与露点差",
                    "Ambient to dew point difference",
                ),
                (
                    "condensation_risk",
                    "模拟凝露风险",
                    "Simulated condensation risk",
                ),
                ("remaining_pct", "剩余电寿命", "Remaining electrical life"),
                (
                    "remaining_rated_breaks",
                    "剩余额定电流开断次数",
                    "Remaining rated-current interruptions",
                ),
                (
                    "remaining_full_breaks",
                    "剩余满容量开断次数",
                    "Remaining full-capacity interruptions",
                ),
                (
                    "operations",
                    "累计机械动作次数",
                    "Cumulative mechanical operations",
                ),
                (
                    "short_circuit_breaks",
                    "累计短路开断次数",
                    "Cumulative short-circuit interruptions",
                ),
                ("opening_time_ms", "分闸时间", "Opening time"),
                ("closing_time_ms", "合闸时间", "Closing time"),
                ("opening_speed_m_s", "分闸速度", "Opening speed"),
                ("closing_speed_m_s", "合闸速度", "Closing speed"),
                ("travel_mm", "行程", "Travel"),
                ("rebound_mm", "反弹", "Rebound"),
                ("overtravel_abc_mm", "三相超程", "Three-phase overtravel"),
                ("gap_abc_mm", "三相开距", "Three-phase contact gap"),
                ("synchronism_ms", "同期性", "Synchronism"),
                ("coil_peak_a", "线圈峰值电流", "Coil peak current"),
                (
                    "motor_peak_a",
                    "储能电机峰值电流",
                    "Charging motor peak current",
                ),
                ("charging_time_s", "储能时间", "Charging time"),
                ("amplitude_pc", "局放量", "Partial discharge magnitude"),
                ("noise_pc", "背景噪声", "Background noise"),
                ("repetition_hz", "脉冲重复率", "Pulse repetition rate"),
                ("peak_24h_pc", "24小时峰值", "24-hour peak"),
                ("power_factor", "功率因数", "Power factor"),
                ("active_kw", "有功功率", "Active power"),
                ("reactive_kvar", "无功功率", "Reactive power"),
                ("apparent_kva", "视在功率", "Apparent power"),
                ("active_kwh", "累计有功电能", "Cumulative active energy"),
                (
                    "reactive_kvarh",
                    "累计无功电能",
                    "Cumulative reactive energy",
                ),
                ("frequency_hz", "频率", "Frequency"),
                (
                    "unbalance_pct",
                    "三相电流不平衡率",
                    "Three-phase current unbalance",
                ),
                ("current_a", "电流", "Current"),
                ("voltage_kv", "线电压", "Line voltage"),
                ("online", "通信在线", "Communication online"),
                ("battery_pct", "模拟电池电量", "Simulated battery charge"),
                ("health", "综合健康指数", "Overall health index"),
            )
        },
    )
    write_json(
        tf / "config" / "schema.json",
        {
            "schema_version": 1,
            "byte_order": "little",
            "missing": -2147483648,
            "encoding": "int32",
            "header_format": "<8sHHIqII",
            "header_bytes": 32,
            "modules": {
                key: [field.model_dump() for field in fields]
                for key, fields in schemas().items()
            },
            "enum_definitions": {
                "online": {"0": "offline", "1": "online"},
                "condensation_risk": {
                    "0": "normal",
                    "1": "attention",
                    "2": "high",
                },
                "pd_type": {"0": "background", "1": "synthetic_internal_like"},
            },
            "validity": "INT32_MIN is missing, including offline measurements; zero is valid",
            "statistics": "stored integer min/max/sum/count; physical mean=sum/count/scale",
            "protection_functions": ["50/51", "50N/51N"],
        },
    )
    write_json(
        tf / "assets" / "i18n.json",
        {
            "DEMO": {
                "zh-CN": "模拟数据，不作为真实诊断或操作依据。",
                "en": "Simulated data; not a basis for real diagnosis or operation.",
            },
            "STORAGE_UNAVAILABLE": {
                "zh-CN": "完整数据不可用，当前为正常备用快照。",
                "en": "Full data unavailable; showing a normal fallback snapshot.",
            },
            "QUALIFIED_INSPECTION": {
                "zh-CN": "仅核查只读信息，由合格人员按批准流程安排检查。",
                "en": "Review read-only information; qualified personnel should arrange inspection under approved procedures.",
            },
            **{
                f"CAUSE_{module.upper()}": {"zh-CN": text, "en": english}
                for module, text, english in (
                    (
                        "thermal",
                        "模拟接触电阻增大，原因未经实物确认。",
                        "Simulated increased contact resistance; cause unconfirmed.",
                    ),
                    (
                        "environment",
                        "模拟高湿环境；凝露判断缺少表面温度证据。",
                        "Simulated high humidity; condensation requires surface temperature evidence.",
                    ),
                    (
                        "breaker",
                        "模拟机构动作变慢。",
                        "Simulated slower mechanism operation.",
                    ),
                    (
                        "pd",
                        "合成局放异常；图谱类型不代表真实分类结果。",
                        "Synthetic discharge anomaly; pattern is not a real classification.",
                    ),
                    (
                        "electrical",
                        "模拟过流保护事件。",
                        "Simulated overcurrent protection event.",
                    ),
                )
            },
        },
    )
    all_media = {}
    vectors = []
    normal = None
    for scene in config.scene_ids:
        LOGGER.info(
            "Generating %s: %d 15-minute timestamps", scene, config.count
        )
        baseline, arrays = export_scene(tf, config, scene)
        all_media.update(arrays)
        for tick in (0, 1, 42, config.max_tick):
            for language in ("zh-CN", "en"):
                vectors.append(snapshot(baseline, config, tick, language))
        if scene == "normal":
            normal = baseline
    write_json(tf / "golden_vectors.json", vectors)
    web.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(tf, web)
    for key, data in all_media.items():
        write_json(web / "media" / f"{key}.json", data)
    make_manifest(tf, config, source_hash, "tf")
    make_manifest(web, config, source_hash, "web")
    fallback = {
        "schema_version": 1,
        "dataset_version": config.dataset_version,
        "device_id": config.device_id,
        "scene_id": "normal",
        "demo": True,
        "source": "FLASH_FALLBACK",
        "status": "fallback",
        "as_of": config.end - 900,
        "history_available": False,
        "nameplate": device_info(config),
        "temperatures_c_x10": [
            normal["data"]["thermal"][f"T{point:02d}.temperature_c"]
            for point in range(1, 13)
        ],
        "positions": normal["positions"],
        "health": normal["health"],
        "notice_id": "STORAGE_UNAVAILABLE",
    }
    firmware = output / "pix_demo_firmware"
    write_json(firmware / "fallback.json", fallback)
    payload = json_bytes(fallback).decode("utf-8").strip()
    header = (
        "// Generated by tools/pix_demo/generate_data.py. Do not edit.\n"
        "#pragma once\n#include <cstddef>\nnamespace pix_demo {\n"
        f'inline constexpr char kFallbackJson[] = R"pix({payload})pix";\n'
        "inline constexpr std::size_t kFallbackBytes = sizeof(kFallbackJson) - 1;\n"
        "}  // namespace pix_demo\n"
    )
    (firmware / "pix_fallback.h").write_text(
        header, encoding="utf-8", newline="\n"
    )
    sizes = {
        "dataset_version": config.dataset_version,
        "sample_count_per_scene": config.count,
        "days": (config.end - config.start) // 86400,
        "tf_bytes": sum(
            p.stat().st_size for p in tf.rglob("*") if p.is_file()
        ),
        "web_bytes": sum(
            p.stat().st_size for p in web.rglob("*") if p.is_file()
        ),
        "fallback_json_bytes": len(json_bytes(fallback).strip()),
        "tf_scenes_bytes": {
            scene: sum(
                p.stat().st_size
                for p in (tf / "scenarios" / scene).rglob("*")
                if p.is_file()
            )
            for scene in config.scene_ids
        },
        "hardware_capacity_free_space_and_peak_memory": "NOT RUN",
    }
    write_json(output / "pix_demo_size_report.json", sizes)
    # No CURRENT selector is generated: phase 2 must implement schema-1 activation first.
    return tf, web


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--config",
        type=Path,
        default=Path(__file__).with_name("demo_config.json"),
    )
    parser.add_argument("--output", type=Path, default=ROOT / "dist")
    parser.add_argument(
        "--firmware-header",
        type=Path,
        help="Explicitly refresh the small generated firmware fallback header",
    )
    args = parser.parse_args()
    try:
        config = load_config(args.config)
        tf, web = generate(config, args.output)
        from validate_dataset import validate_pair

        validate_pair(tf, web)
        if args.firmware_header is not None:
            args.firmware_header.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(
                args.output / "pix_demo_firmware" / "pix_fallback.h",
                args.firmware_header,
            )
        LOGGER.info("Generated and validated TF=%s Web=%s", tf, web)
    except (OSError, ValueError, KeyError):
        LOGGER.exception(
            "PIX generation/validation failed; partial versions must not be activated"
        )
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s"
    )
    raise SystemExit(main())
