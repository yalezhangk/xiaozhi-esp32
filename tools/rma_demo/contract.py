"""RMA schema 1: portable fixed records, deterministic snapshots, strict metadata."""

from __future__ import annotations

import calendar
import hashlib
import json
import struct
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Any, Iterator, Literal

from pydantic import BaseModel, ConfigDict, Field, model_validator

SCENES = ("normal", "thermal")
MISSING = -2147483648
HEADER = struct.Struct("<8sHHIqII")
MAGIC = b"RMABIN1\0"
LOCAL = timezone(timedelta(hours=8), "Asia/Shanghai")
ROOT = Path(__file__).resolve().parents[2]


class StrictModel(BaseModel):
    model_config = ConfigDict(extra="forbid", allow_inf_nan=False)


class DemoConfig(StrictModel):
    schema_version: Literal[1]
    dataset_version: str = Field(pattern=r"^[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}$")
    generator_version: Literal["1.0.0"]
    algorithm_version: Literal[
        "demo-model-1", "demo-model-2", "demo-model-3", "demo-model-4",
        "demo-model-5-bmm-rm", "demo-model-6-zmj60r", "demo-model-7-cable3",
        "demo-model-8-cable3"
    ]
    device_id: Literal["RM AirSet-AH01"]
    seed: int = Field(strict=True, ge=0, le=2147483647)
    timezone: Literal["Asia/Shanghai"]
    history_start: datetime
    history_end: datetime
    sampling_seconds: Literal[900]
    tick_seconds: Literal[30]
    max_tick: int = Field(strict=True, ge=1, le=65535)
    default_scene: Literal[
        "normal", "thermal", "humid", "breaker", "pd", "combined"
    ]
    scene_ids: tuple[str, ...]
    web_base_url: str | None
    demo: Literal[True]

    @model_validator(mode="after")
    def validate_window(self) -> DemoConfig:
        start, end = self.history_start, self.history_end
        if tuple(self.scene_ids) != SCENES:
            raise ValueError("Only normal and thermal scenes are supported")
        for value in (start, end):
            if value.utcoffset() != timedelta(hours=8):
                raise ValueError(
                    "History timestamps must have explicit +08:00 offset"
                )
            if (
                value.day,
                value.hour,
                value.minute,
                value.second,
                value.microsecond,
            ) != (11, 0, 0, 0, 0):
                raise ValueError(
                    "Window boundaries must be the 11th of each local month"
                )
        if (end.year * 12 + end.month) - (start.year * 12 + start.month) != 6:
            raise ValueError("History must span exactly six calendar months")
        if self.web_base_url is not None:
            from urllib.parse import urlsplit

            url = urlsplit(self.web_base_url)
            if (
                url.scheme != "https"
                and self.web_base_url
                != "http://106.15.190.13:8080/nameplate/rma/"
                or not url.hostname
                or url.username
                or url.password
                or url.query
                or url.fragment
            ):
                raise ValueError(
                    "web_base_url must be an approved HTTPS base URL"
                )
        return self

    @property
    def start(self) -> int:
        return int(self.history_start.timestamp())

    @property
    def end(self) -> int:
        return int(self.history_end.timestamp())

    @property
    def count(self) -> int:
        return (self.end - self.start) // self.sampling_seconds


class Metric(StrictModel):
    name: str
    unit: str
    scale: int = Field(gt=0)
    minimum: int
    maximum: int
    source: Literal["DEMO"] = "DEMO"


class Event(StrictModel):
    id: str
    timestamp: int = Field(strict=True, gt=0)
    scene_id: str
    kind: str
    demo: Literal[True] = True
    data: dict[str, Any]


class FileEntry(StrictModel):
    sha256: str = Field(pattern=r"^[0-9a-f]{64}$")
    bytes: int = Field(ge=0)
    rows: int = Field(ge=0)


class Manifest(StrictModel):
    schema_version: Literal[1]
    dataset_version: str
    generator_version: str
    algorithm_version: str
    device_id: str
    timezone: str
    history_start: int
    history_end: int
    sampling_seconds: Literal[900]
    sample_count_per_scene: int
    scene_ids: list[str]
    source_sha256: str
    package: Literal["tf", "web"]
    demo: Literal[True]
    files: dict[str, FileEntry]


def load_config(path: Path) -> DemoConfig:
    return DemoConfig.model_validate_json(path.read_bytes())


def json_bytes(data: Any) -> bytes:
    return (
        json.dumps(
            data,
            ensure_ascii=False,
            sort_keys=True,
            separators=(",", ":"),
            allow_nan=False,
        )
        + "\n"
    ).encode("utf-8")


def write_json(path: Path, data: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(json_bytes(data))


def read_json(path: Path) -> Any:
    return json.loads(path.read_bytes())


def digest(path: Path) -> str:
    hasher = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            hasher.update(block)
    return hasher.hexdigest()


def metric(
    name: str,
    unit: str,
    scale: int = 10,
    minimum: int = 0,
    maximum: int = 2000000000,
) -> Metric:
    return Metric(
        name=name, unit=unit, scale=scale, minimum=minimum, maximum=maximum
    )


def schemas() -> dict[str, list[Metric]]:
    thermal = []
    for point in range(1, 4):
        for name, unit, low, high in (
            ("temperature_c", "°C", -500, 2000),
            ("ambient_c", "°C", -500, 1000),
            ("rise_k", "K", -1000, 2000),
            ("expected_c", "°C", -500, 2000),
            ("threshold_c", "°C", -500, 2000),
            ("deviation_k", "K", -1000, 2000),
            ("rate_k_h", "K/h", -2000, 2000),
            ("current_a", "A", 0, 20000),
            ("load_pct", "%", 0, 2000),
        ):
            thermal.append(metric(f"T{point:02d}.{name}", unit, 10, low, high))
        thermal.append(metric(f"T{point:02d}.online", "bool", 1, 0, 1))
    return {
        "thermal": thermal,
        "environment": [
            metric("ambient_c", "°C", 10, -500, 1000),
            metric("humidity_pct", "%", 10, 0, 1000),
            metric("dew_point_c", "°C", 10, -1000, 1000),
            metric("dew_margin_k", "K", 10, 0, 1000),
            metric("condensation_risk", "enum", 1, 0, 2),
            metric("online", "bool", 1, 0, 1),
            metric("battery_pct", "%", 10, 0, 1000),
        ],
        "electrical": [
            *[metric(f"current_{p}_a", "A") for p in "ABC"],
            *[
                metric(f"voltage_{p}_kv", "kV", 1000)
                for p in ("AB", "BC", "CA")
            ],
            metric("frequency_hz", "Hz", 1000),
            metric("active_kw", "kW"),
            metric("reactive_kvar", "kvar"),
            metric("apparent_kva", "kVA"),
            metric("power_factor", "1", 1000),
            metric("active_kwh", "kWh", 1),
            metric("reactive_kvarh", "kvarh", 1),
            metric("load_pct", "%"),
            metric("unbalance_pct", "%"),
            metric("online", "bool", 1, 0, 1),
            metric("self_test_ok", "bool", 1, 0, 1),
            metric("protection_active", "bool", 1, 0, 1),
        ],
        "pd": [
            item
            for p in "ABC"
            for item in (
                metric(f"{p}.amplitude_pc", "pC"),
                metric(f"{p}.noise_pc", "pC"),
                metric(f"{p}.repetition_hz", "Hz"),
                metric(f"{p}.mean_24h_pc", "pC"),
                metric(f"{p}.peak_24h_pc", "pC"),
                metric(f"{p}.type", "enum", 1, 0, 1),
            )
        ],
        "breaker_state": [
            metric("closed", "bool", 1, 0, 1),
            metric("charged", "bool", 1, 0, 1),
            metric("opening_count", "count", 1),
            metric("closing_count", "count", 1),
            metric("charging_count", "count", 1),
            metric("opening_time_ms", "ms", 10, 0, 10000),
            metric("closing_time_ms", "ms", 10, 0, 10000),
        ],
        "gas": [
            metric("gas_temperature", "°C", 100, 0, 10000),
            metric("gas_pressure", "bar abs.", 1000, 0, 5000),
            metric("gas_pressure_p20", "bar abs.", 1000, 0, 5000),
            metric("gas_density", "kg/m³", 100, 0, 500),
            metric("gas_status", "enum", 1, 0, 1),
        ],
    }


def write_bin(
    path: Path,
    fields: list[Metric],
    start: int,
    interval: int,
    rows: list[list[int]],
) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    record = struct.Struct("<" + "i" * len(fields))
    with path.open("xb") as stream:
        stream.write(
            HEADER.pack(
                MAGIC, 1, len(fields), record.size, start, interval, len(rows)
            )
        )
        for row in rows:
            validate_row(row, fields)
            stream.write(record.pack(*row))


def validate_row(
    row: list[int] | tuple[int, ...], fields: list[Metric]
) -> None:
    if len(row) != len(fields):
        raise ValueError("Record width differs from schema")
    for value, field in zip(row, fields):
        if type(value) is not int:
            raise ValueError(f"{field.name}: expected integer storage")
        if value != MISSING and not field.minimum <= value <= field.maximum:
            raise ValueError(f"{field.name}: {value} outside DEMO range")


def read_bin(
    path: Path, fields: list[Metric]
) -> tuple[int, int, list[list[int]]]:
    with path.open("rb") as stream:
        header = stream.read(HEADER.size)
        if len(header) != HEADER.size:
            raise ValueError(f"Truncated header: {path}")
        magic, version, width, size, start, step, count = HEADER.unpack(header)
        if (magic, version, width, size) != (
            MAGIC,
            1,
            len(fields),
            len(fields) * 4,
        ):
            raise ValueError(f"Invalid BIN header: {path}")
        if step <= 0 or path.stat().st_size != HEADER.size + size * count:
            raise ValueError(f"Invalid BIN size/interval: {path}")
        rows = []
        record = struct.Struct("<" + "i" * width)
        for _ in range(count):
            row = list(record.unpack(stream.read(size)))
            validate_row(row, fields)
            rows.append(row)
        return start, step, rows


def month_ranges(config: DemoConfig) -> Iterator[tuple[str, int, int]]:
    current = config.history_start
    while current < config.history_end:
        days = calendar.monthrange(current.year, current.month)[1]
        following = current + timedelta(days=days)
        yield (
            current.strftime("%Y-%m"),
            int(current.timestamp()),
            int(following.timestamp()),
        )
        current = following


def aggregate(
    rows: list[list[int]],
    fields: list[Metric],
    start: int,
    step: int,
    period: str,
) -> list[dict[str, Any]]:
    buckets: dict[str, dict[str, Any]] = {}
    for index, row in enumerate(rows):
        timestamp = start + index * step
        local = datetime.fromtimestamp(timestamp, LOCAL)
        if period == "daily":
            key = local.strftime("%Y-%m-%d")
        elif period == "weekly":
            year, week, _ = local.isocalendar()
            key = f"{year}-W{week:02d}"
        elif period == "monthly":
            key = local.strftime("%Y-%m")
        else:
            raise ValueError(f"Unsupported period: {period}")
        if key not in buckets:
            buckets[key] = {
                "period": key,
                "start": timestamp,
                "end": timestamp,
                "metrics": {},
            }
        bucket = buckets[key]
        bucket["end"] = timestamp + step
        for field, value in zip(fields, row):
            stats = bucket["metrics"].setdefault(
                field.name,
                {
                    "count": 0,
                    "sum": 0,
                    "min": None,
                    "max": None,
                    "min_at": None,
                    "max_at": None,
                },
            )
            if value == MISSING:
                continue
            stats["count"] += 1
            stats["sum"] += value
            if stats["min"] is None or value < stats["min"]:
                stats["min"], stats["min_at"] = value, timestamp
            if stats["max"] is None or value > stats["max"]:
                stats["max"], stats["max_at"] = value, timestamp
    return list(buckets.values())


def snapshot(
    baseline: dict[str, Any], config: DemoConfig, tick: int, language: str
) -> dict[str, Any]:
    if type(tick) is not int or not 0 <= tick <= config.max_tick:
        raise ValueError("Invalid snapshot tick")
    if language not in ("zh-CN", "en"):
        raise ValueError("Invalid language")
    result = json.loads(json_bytes(baseline))
    result.update(
        snapshot_id=tick,
        language=language,
        as_of=baseline["as_of"] + tick * config.tick_seconds,
    )
    values = result["data"]["thermal"]
    for point in range(1, 4):
        delta = 0 if tick == 0 else (tick * 7 + point * 13 + config.seed) % 17 - 8
        for field in ("temperature_c", "rise_k", "deviation_k"):
            key = f"T{point:02d}.{field}"
            if values[key] != MISSING:
                values[key] += delta
    environment = result["data"]["environment"]
    if tick:
        temperature_delta = (tick * 5 + config.seed) % 17 - 8
        humidity_delta = (tick * 11 + config.seed) % 17 - 8
        environment["ambient_c"] += temperature_delta
        environment["humidity_pct"] += humidity_delta
        environment["dew_point_c"] += temperature_delta + humidity_delta // 3
        environment["dew_margin_k"] -= humidity_delta // 3
        pd = result["data"]["pd"]
        for index, phase in enumerate("ABC"):
            mean_key = f"{phase}.mean_24h_pc"
            if pd[mean_key] != MISSING:
                span = 501 if phase == "C" and pd[mean_key] > 2000 else 201
                delta = (tick * 7 + (index + 1) * 13 + config.seed) % span - 100
                pd[mean_key] += delta
            amplitude_key = f"{phase}.amplitude_pc"
            noise_key = f"{phase}.noise_pc"
            repetition_key = f"{phase}.repetition_hz"
            if pd[amplitude_key] != MISSING:
                pd[amplitude_key] += (
                    tick * 7 + (index + 1) * 13 + config.seed
                ) % 17 - 8
                if pd[repetition_key] != MISSING:
                    pd[repetition_key] = 100 + pd[amplitude_key] // 4
            if pd[noise_key] != MISSING:
                pd[noise_key] += (
                    tick * 5 + (index + 1) * 3 + config.seed
                ) % 7 - 3
        gas = result["data"]["gas"]
        temperature = 2800 + (tick * 7 + config.seed) % 301 - 150
        p20 = 1400 + (tick * 3 + config.seed) % 21 - 10
        gas["gas_temperature"] = temperature
        gas["gas_pressure_p20"] = p20
        gas["gas_pressure"] = round(p20 * (273.15 + temperature / 100) / 293.15)
        gas["gas_density"] = round(
            (p20 / 1000) * 100000 / (287.05 * 293.15) * 100
        )
    return result
