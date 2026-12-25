"""Generate and validate independent, immutable RMA TF and Web version packages."""

from __future__ import annotations

import argparse
import hashlib
import logging
import math
import shutil
from collections import deque
from pathlib import Path
from typing import Any

from bmm_rm import CURVES, DEMO_BREAKER_CLOSE_WARNING_MS, action_data, waveform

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


def inventory() -> dict[str, Any]:
    points = []
    for index in range(3):
        points.append(
            {
                "id": f"T{index + 1:02d}",
                "group": "cable",
                "phase": "ABC"[index],
                "zh-CN": f"{'ABC'[index]} 相电缆头",
                "en": f"Phase {'ABC'[index]} cable termination",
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
            "BMM_RM",
            "断路器机械、线圈及储能",
            "Breaker mechanics, coils and charging",
        ),
        ("pd", "PD100", "局部放电", "Partial discharge"),
        ("electrical", "P3", "保护及电气", "Protection and electrical"),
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
    values = {
        "manufacturer": "施耐德电气",
        "cabinet_type": "RM AirSeT 断路器柜",
        "description_en": "Gas-Insulated Ring Main Unit",
        "manufactured_on": "2026-01",
        "commissioned_on": "2026-06-01",
        "rated_voltage_kv": 12,
        "rated_current_a": 630,
        "rated_frequency_hz": 50,
        "short_circuit_breaking_current_ka": 20,
        "short_time_withstand_ka": 20,
        "short_time_duration_s": 4,
        "power_frequency_withstand_kv": "42/48",
        "lightning_impulse_withstand_kv": "75/85",
        "peak_making_current_ka": 50,
        "peak_withstand_current_ka": 50,
        "annual_gas_leakage_rate_pct": "<=0.025",
        "internal_arc_class": "A-FLR",
        "internal_arc_current_ka": 20,
        "internal_arc_duration_s": 1,
        "mechanical_endurance_operations": 10000,
        "cable_charging_breaking_current_a": 25,
        "short_circuit_breaking_operations": 30,
        "ip": "IP4X",
    }
    return {
        "device_id": config.device_id,
        "demo": True,
        "fields": {key: {"value": value} for key, value in values.items()},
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
                bmm = action_data(action, number, bad).model_dump()
                mechanical = bmm["mechanical"]
                action_event = event(
                    config,
                    scene,
                    "breaker",
                    timestamp,
                    number,
                    {
                        "action": action,
                        "mechanical": mechanical,
                        "bmm_rm": bmm,
                        "break_current_a": current
                        if action == "open"
                        else None,
                        "short_circuit": fault and action == "open",
                        "waveform_id": f"{scene}-breaker-{number:04d}",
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


def breaker_at(actions: list[dict[str, Any]], timestamp: int) -> list[int]:
    happened = [item for item in actions if item["timestamp"] <= timestamp]
    latest = happened[-1]["data"]["bmm_rm"] if happened else action_data(
        "close", 0
    ).model_dump()
    mechanical = latest["mechanical"]
    return [
        int(latest["breaker"] == "closed"),
        int(latest["charged"]),
        latest["opening_count"],
        latest["closing_count"],
        latest["charging_count"],
        round(mechanical["opening_time_ms"] * 10),
        round(mechanical["closing_time_ms"] * 10),
    ]


def active_conditions(
    data: dict[str, dict[str, int]], mechanical: dict[str, Any]
) -> dict[str, tuple[int, int, str]]:
    t, env, pd = data["thermal"], data["environment"], data["pd"]
    result = {}
    if t["T03.temperature_c"] > t["T03.threshold_c"]:
        result["thermal_temperature"] = (
            t["T03.temperature_c"],
            t["T03.threshold_c"],
            "T03.temperature_c",
        )
    rise_threshold = t["T03.threshold_c"] - t["T03.ambient_c"]
    if t["T03.rise_k"] > rise_threshold:
        result["thermal_rise"] = (
            t["T03.rise_k"],
            rise_threshold,
            "T03.rise_k",
        )
    if env["humidity_pct"] >= 850:
        result["environment"] = (env["humidity_pct"], 850, "humidity_pct")
    if mechanical["closing_time_ms"] > DEMO_BREAKER_CLOSE_WARNING_MS:
        result["breaker"] = (
            round(mechanical["closing_time_ms"] * 10),
            round(DEMO_BREAKER_CLOSE_WARNING_MS * 10),
            "closing_time_ms",
        )
    if pd["B.amplitude_pc"] > 1000:
        result["pd"] = (pd["B.amplitude_pc"], 1000, "B.amplitude_pc")
    for phase in "ABC":
        field = f"{phase}.mean_24h_pc"
        if pd[field] > 2000:
            result[f"pd_mean_{phase}"] = (pd[field], 2000, field)
    if data["electrical"]["protection_active"]:
        result["electrical"] = (1, 0, "protection_active")
    return result


def health(has_alarm: bool = False) -> dict[str, Any]:
    return {
        "index": 97 if has_alarm else 98,
        "status": "normal",
    }


def histories(
    config: DemoConfig, scene: str, events: dict[str, list[dict[str, Any]]]
) -> tuple[dict[str, list[list[int]]], dict[str, Any]]:
    definitions = schemas()
    rows: dict[str, list[list[int]]] = {key: [] for key in definitions}
    energy, reactive = 100000.0, 40000.0
    previous: list[int] | None = None
    pd_window: list[deque[tuple[int, int]]] = [deque() for _ in range(3)]
    pd_mean_window: list[deque[int]] = [deque() for _ in range(3)]
    pd_mean_sum = [0, 0, 0]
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
        # Absolute pressure; dry-air density uses the compensated 20 °C pressure.
        gas_temperature = 2800 if index == config.count - 1 else round(
            (27.5 + 7.5 * math.sin(angle - 0.3)) * 100
        )
        gas_p20 = 1400 if index == config.count - 1 else round(
            1400 + 10 * math.sin(2 * math.pi * day / 37)
        )
        gas_pressure = round(gas_p20 * (273.15 + gas_temperature / 100) / 293.15)
        gas_density = round((gas_p20 / 1000) * 100000 / (287.05 * 293.15) * 100)
        gas = [gas_temperature, gas_pressure, gas_p20, gas_density, 1]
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
        for point in range(3):
            expected = (
                ambient + 70 + (load * load * (20 + point // 3)) // 100000
            )
            deviation = ((config.seed + point * 13 + index // 16) % 7) - 3
            # Retain the former temperature events as recovered history.
            if point == 2 and (
                scene == "combined" or (scene == "thermal" and index < 96)
            ):
                deviation += 250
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
            base = (650, 780, 900)[phase]
            spread = 100
            if phase == 2 and scene == "thermal":
                # A gradual fortnight rise followed by a full stable 24-hour window.
                base += round(2200 * min(1.0, progress * 14 / 13))
                spread = round(100 + 300 * min(1.0, progress * 14 / 13))
            amplitude = base + round(spread * math.sin(angle + 2 * math.pi / 96))
            if phase == 1 and scene in ("pd", "combined"):
                amplitude += round(1650 * progress)
            window = pd_window[phase]
            while window and window[0][0] <= index - 96:
                window.popleft()
            while window and window[-1][1] <= amplitude:
                window.pop()
            window.append((index, amplitude))
            mean_window = pd_mean_window[phase]
            mean_window.append(amplitude)
            pd_mean_sum[phase] += amplitude
            if len(mean_window) > 96:
                pd_mean_sum[phase] -= mean_window.popleft()
            pd_values.extend(
                [
                    amplitude,
                    80 + phase * 5,
                    100 + amplitude // 4,
                    round(pd_mean_sum[phase] / len(mean_window)),
                    window[0][1],
                    int(amplitude > 1000 and scene in ("pd", "combined")),
                ]
            )
        for key, values in (
            ("thermal", thermal),
            ("environment", environment),
            ("electrical", electrical),
            ("pd", pd_values),
            ("gas", gas),
        ):
            rows[key].append(values)
        if index % 96 == 95:
            rows["breaker_state"].append(breaker_at(events["breaker"], timestamp))
        last_data = {
            key: dict(
                zip([field.name for field in definitions[key]], rows[key][-1])
            )
            for key in ("thermal", "environment", "electrical", "pd", "gas")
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
                        "module": (
                            "thermal" if module.startswith("thermal_")
                            else "pd" if module.startswith("pd_mean_") else module
                        ),
                        "condition": module,
                        "device_id": config.device_id,
                        "point_id": (
                            "T03" if module.startswith("thermal_")
                            else field[0] if module.startswith("pd_mean_") else None
                        ),
                        "field": field,
                        "value": value,
                        "threshold": threshold,
                        "scale": 10 if module != "electrical" else 1,
                        "severity": "alarm" if module.startswith("thermal_") else "warning",
                        "status": "active",
                        "recovered_at": None,
                        "last_observed_at": timestamp,
                        "evidence": "synthetic_threshold_crossing",
                        "cause_id": (
                            "CAUSE_THERMAL" if module.startswith("thermal_")
                            else "CAUSE_PD_MEAN" if module.startswith("pd_mean_")
                            else f"CAUSE_{module.upper()}"
                        ),
                        "recommendation_id": (
                            "PD_TREND_INSPECTION" if module.startswith("pd_mean_")
                            else "QUALIFIED_INSPECTION"
                        ),
                    },
                )
                events["alarm"].append(alarm)
                alarms[module] = alarm
            alarms[module]["data"].update(
                value=value, threshold=threshold, last_observed_at=timestamp
            )
    breaker = breaker_at(events["breaker"], config.end - 900)
    last_data["breaker_state"] = dict(
        zip([field.name for field in definitions["breaker_state"]], breaker)
    )
    latest_bmm = dict(latest_action["data"]["bmm_rm"])
    latest_bmm["curve_preview"] = {}
    for kind in CURVES:
        matching = next(
            (item for item in reversed(events["breaker"])
             if kind == "motor_current_ma" or
             (kind.startswith("opening") and item["data"]["action"] == "open") or
             (kind.startswith("closing") and item["data"]["action"] == "close")),
            None,
        )
        if matching is None:
            continue
        source = matching["data"]["bmm_rm"]
        action_model = action_data(source["action"],
                                   int(matching["id"].rsplit("-", 1)[-1]),
                                   scene in ("breaker", "combined") and
                                   source["mechanical"]["closing_time_ms"] > 55)
        full = waveform(kind, action_model)
        latest_bmm["curve_preview"][kind] = [
            full[round(i * (len(full) - 1) / 31)] for i in range(32)
        ]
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
        "bmm_rm": latest_bmm,
        "last_breaker_event_id": latest_action["id"]
        if latest_action
        else None,
        "positions": {
            "breaker": "closed",
            "truck": "service",
            "earth_switch": "open",
            "interlock_ok": True,
        },
        "health": health(bool(alarms)),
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
        abnormal = action["data"]["mechanical"]["closing_time_ms"] > 55
        bmm = action_data(action["data"]["action"],
                          int(action["id"].rsplit("-", 1)[-1]), abnormal)
        channels = []
        for channel, (_, count, interval_us, unit) in CURVES.items():
            if channel.startswith("opening") and bmm.action != "open":
                continue
            if channel.startswith("closing") and bmm.action != "close":
                continue
            channels.append({"id": channel, "unit": unit,
                             "sampling_interval_us": interval_us,
                             "raw_scale": 10 if channel.endswith("angle_deg") else 1,
                             "samples": waveform(channel, bmm)})
        arrays[key] = {
            "demo": True,
            "kind": "waveform",
            "event_ids": [
                item["id"]
                for item in events["breaker"]
                if item["data"]["waveform_id"] == key
            ],
            "action_time_ms": bmm.mechanical[
                "opening_time_ms" if bmm.action == "open" else "closing_time_ms"],
            "channels": channels,
        }
        index.append(
            {
                "id": key,
                "kind": "waveform",
                "sample_count": max(len(channel["samples"]) for channel in channels),
                "summary": "DEMO abnormal coil"
                if abnormal
                else "DEMO normal action",
                "web_path": f"media/{key}.json",
            }
        )
    index.reverse()
    for phase in "ABC":
        key = f"{scene}-prpd-{phase}"
        abnormal = phase == "B" and scene in ("pd", "combined")
        elevated_mean = phase == "C" and scene == "thermal"
        levels = (
            (20, 100, 310, 350) if elevated_mean
            else (20, 50, 65, 75) if phase == "A"
            else (20, 50, 78, 88) if phase == "B"
            else (20, 50, 90, 100)
        )
        points = [
            [angle, amplitude, (angle * 7 + amplitude * 3) % 23 + 1]
            for angle in range(0, 360, 10)
            for amplitude in levels
            if amplitude == 20
            or ((abnormal or elevated_mean) and abs(math.sin(math.radians(angle))) > 0.85)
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
    rows: dict[str, list[list[int]]],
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
        stats = {}
        for module, fields in schemas().items():
            step = 86400 if module == "breaker_state" else 900
            selected = rows[module][
                (start - config.start) // step : (end - config.start) // step
            ]
            stats[module] = aggregate(
                selected, fields,
                start + (85500 if module == "breaker_state" else 0),
                step, "daily" if name == "abnormal" else "monthly",
            )
            if module == "breaker_state":
                for bucket in stats[module]:
                    bucket["start"] -= 85500
                    bucket["end"] -= 85500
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
                "opening_speed_deg_ms",
                "closing_speed_deg_ms",
                "gap_deg",
                "opening_overshoot_deg",
                "opening_rebound_deg",
                "total_travel_deg",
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
    for module, fields in schemas().items():
        step = 86400 if module == "breaker_state" else 900
        start = config.start + (85500 if module == "breaker_state" else 0)
        for month, first, end in month_ranges(config):
            selected = rows[module][
                (first - config.start) // step : (end - config.start) // step
            ]
            write_bin(
                scene_root / "history" / f"{module}-{month}.bin",
                fields,
                first + (85500 if module == "breaker_state" else 0),
                step,
                selected,
            )
        for period in ("daily", "weekly", "monthly"):
            buckets = aggregate(rows[module], fields, start, step, period)
            # Daily breaker snapshots represent a local day.
            if module == "breaker_state":
                for bucket in buckets:
                    bucket["start"] -= 85500
                    bucket["end"] -= 85500
            write_json(
                scene_root / "aggregates" / f"{module}-{period}.json", buckets
            )
    for kind, items in events.items():
        path = scene_root / "events" / f"{kind}.jsonl"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"".join(json_bytes(item) for item in items))
    index, arrays = media(events, scene)
    write_json(scene_root / "media_index.json", index)
    summaries = report_summaries(config, scene, rows, events)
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
        / "rma_demo_tf"
        / "rma_demo"
        / "versions"
        / config.dataset_version
    )
    web = output / "rma_demo_web" / "versions" / config.dataset_version
    if tf.exists() or web.exists():
        raise FileExistsError(
            "Version already exists; use a new output directory or version"
        )
    tf.mkdir(parents=True)
    source = hashlib.sha256(json_bytes(config.model_dump(mode="json")))
    for name in (
        "bmm_rm.py",
        "contract.py",
        "generate_data.py",
        "validate_dataset.py",
        "snapshot.mjs",
    ):
        source.update((Path(__file__).parent / name).read_bytes())
    source.update(
        (
            ROOT / "main/boards/alientek/atk-dnesp32s3/rma_snapshot.h"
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
                ("thermal", "C相平均局放预警", "Phase C mean PD warning"),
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
                ("charged", "储能状态", "Charging state"),
                ("gas_temperature", "气体温度", "Gas temperature"),
                ("gas_pressure", "实时压力", "Gas pressure"),
                ("gas_pressure_p20", "P20压力", "P20 pressure"),
                ("gas_density", "气体密度", "Gas density"),
                ("gas_status", "气压状态", "Gas pressure status"),
                ("opening_count", "分闸次数", "Opening count"),
                ("closing_count", "合闸次数", "Closing count"),
                ("charging_count", "储能次数", "Charging count"),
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
                ("opening_speed_deg_ms", "分闸速度", "Opening speed"),
                ("closing_speed_deg_ms", "合闸速度", "Closing speed"),
                ("gap_deg", "开距", "Gap"),
                ("total_travel_deg", "总行程", "Total travel"),
                ("opening_overshoot_deg", "分闸过冲", "Opening overshoot"),
                ("opening_rebound_deg", "分闸反弹", "Opening rebound"),
                ("amplitude_pc", "局放量", "Partial discharge magnitude"),
                ("noise_pc", "背景噪声", "Background noise"),
                ("repetition_hz", "脉冲重复率", "Pulse repetition rate"),
                ("mean_24h_pc", "24小时均值", "24-hour mean"),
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
                "gas_status": {"0": "unavailable", "1": "normal"},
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
            "CAUSE_PD_MEAN": {
                "zh-CN": "平均局部放电超过预警阈值，原因需结合趋势和进一步检测确认。",
                "en": "Mean partial discharge exceeds the warning threshold; review trends and further testing to confirm the cause.",
            },
            "PD_TREND_INSPECTION": {
                "zh-CN": "建议持续关注该相局放变化趋势，并安排进一步检测。",
                "en": "Continue monitoring the affected phase's partial discharge trend and arrange further testing.",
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
        if data["kind"] == "waveform":
            write_json(tf / "media" / f"{key}.json", data)
        write_json(web / "media" / f"{key}.json", data)
    make_manifest(tf, config, source_hash, "tf")
    make_manifest(web, config, source_hash, "web")
    for name in ("index.html", "app.mjs"):
        shutil.copyfile(ROOT / "rma_web" / name, output / "rma_demo_web" / name)
    shutil.copyfile(ROOT / "tools/rma_demo/snapshot.mjs", output / "rma_demo_web/snapshot.mjs")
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
            for point in range(1, 4)
        ],
        "positions": normal["positions"],
        "health": normal["health"],
        "notice_id": "STORAGE_UNAVAILABLE",
    }
    firmware = output / "rma_demo_firmware"
    write_json(firmware / "fallback.json", fallback)
    payload = json_bytes(fallback).decode("utf-8").strip()
    header = (
        "// Generated by tools/rma_demo/generate_data.py. Do not edit.\n"
        "#pragma once\n#include <cstddef>\nnamespace rma_demo {\n"
        f'inline constexpr char kFallbackJson[] = R"rma({payload})rma";\n'
        "inline constexpr std::size_t kFallbackBytes = sizeof(kFallbackJson) - 1;\n"
        "}  // namespace rma_demo\n"
    )
    (firmware / "rma_fallback.h").write_text(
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
    write_json(output / "rma_demo_size_report.json", sizes)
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
                args.output / "rma_demo_firmware" / "rma_fallback.h",
                args.firmware_header,
            )
        LOGGER.info("Generated and validated TF=%s Web=%s", tf, web)
    except (OSError, ValueError, KeyError):
        LOGGER.exception(
            "RMA generation/validation failed; partial versions must not be activated"
        )
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s"
    )
    raise SystemExit(main())
