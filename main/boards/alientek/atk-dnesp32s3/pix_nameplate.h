#pragma once

namespace pix_demo {

// Flash-resident display ratings shared by the LCD and get_asset.
// These illustrative values have not been approved as a customer nameplate.
inline constexpr char kDisplayNameplateJson[] = R"pix({"device_id":"PIX-AH01","fields":{"rated_voltage_kv":{"value":12,"source":"FLASH_NAMEPLATE","approval_status":"UNVERIFIED"},"rated_current_a":{"value":1250,"source":"FLASH_NAMEPLATE","approval_status":"UNVERIFIED"},"short_circuit_breaking_current_ka":{"value":31.5,"source":"FLASH_NAMEPLATE","approval_status":"UNVERIFIED"},"rated_frequency_hz":{"value":50,"source":"FLASH_NAMEPLATE","approval_status":"UNVERIFIED"}}})pix";

}  // namespace pix_demo
