// Schema 1: numeric facts and language are independent; no Math.random().
export function snapshot(baseline, config, tick, language) {
  if (!Number.isInteger(tick) || tick < 0 || tick > config.max_tick) {
    throw new RangeError("Invalid snapshot tick");
  }
  if (!["zh-CN", "en"].includes(language)) {
    throw new RangeError("Invalid language");
  }
  const result = structuredClone(baseline);
  result.snapshot_id = tick;
  result.language = language;
  result.as_of = baseline.as_of + tick * config.tick_seconds;
  const values = result.data.thermal;
  for (let point = 1; point <= 12; point++) {
    const delta = tick === 0 ? 0 : (tick * 17 + point * 13 + config.seed) % 7 - 3;
    for (const field of ["temperature_c", "rise_k", "deviation_k"]) {
      const key = `T${String(point).padStart(2, "0")}.${field}`;
      if (values[key] !== -2147483648) values[key] += delta;
    }
  }
  return result;
}
