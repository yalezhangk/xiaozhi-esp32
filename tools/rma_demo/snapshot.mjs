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
  for (let point = 1; point <= 3; point++) {
    const delta = tick === 0 ? 0 : (tick * 7 + point * 13 + config.seed) % 17 - 8;
    for (const field of ["temperature_c", "rise_k", "deviation_k"]) {
      const key = `T${String(point).padStart(2, "0")}.${field}`;
      if (values[key] !== -2147483648) values[key] += delta;
    }
  }
  if (tick !== 0) {
    const environment = result.data.environment;
    const temperatureDelta = (tick * 5 + config.seed) % 17 - 8;
    const humidityDelta = (tick * 11 + config.seed) % 17 - 8;
    const dewDelta = Math.floor(humidityDelta / 3);
    environment.ambient_c += temperatureDelta;
    environment.humidity_pct += humidityDelta;
    environment.dew_point_c += temperatureDelta + dewDelta;
    environment.dew_margin_k -= dewDelta;
    const pd = result.data.pd;
    for (const [index, phase] of [..."ABC"].entries()) {
      const meanKey = `${phase}.mean_24h_pc`;
      if (pd[meanKey] !== -2147483648) {
        pd[meanKey] += (tick * 7 + (index + 1) * 13 + config.seed) % (phase === "C" && pd[meanKey] > 2000 ? 501 : 201) - 100;
      }
      const amplitudeKey = `${phase}.amplitude_pc`;
      const noiseKey = `${phase}.noise_pc`;
      const repetitionKey = `${phase}.repetition_hz`;
      if (pd[amplitudeKey] !== -2147483648) {
        pd[amplitudeKey] += (tick * 7 + (index + 1) * 13 + config.seed) % 17 - 8;
        if (pd[repetitionKey] !== -2147483648) {
          pd[repetitionKey] = 100 + Math.floor(pd[amplitudeKey] / 4);
        }
      }
      if (pd[noiseKey] !== -2147483648) {
        pd[noiseKey] += (tick * 5 + (index + 1) * 3 + config.seed) % 7 - 3;
      }
    }
    const gas = result.data.gas;
    const temperature = 2800 + (tick * 7 + config.seed) % 301 - 150;
    const p20 = 1400 + (tick * 3 + config.seed) % 21 - 10;
    gas.gas_temperature = temperature;
    gas.gas_pressure_p20 = p20;
    gas.gas_pressure = Math.round(p20 * (273.15 + temperature / 100) / 293.15);
    gas.gas_density = Math.round((p20 / 1000) * 100000 / (287.05 * 293.15) * 100);
  }
  return result;
}
