#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rma_demo {

// Schema 1 thermal record: three cable phases, 10 little-endian int32 fields each.
// The caller owns byte decoding and validates tick/seed against settings.json.
constexpr bool ApplyThermalTick(int32_t* values, size_t count, uint32_t seed, uint32_t tick) {
    if (values == nullptr || count != 30 || seed > 2147483647U || tick > 65535U) {
        return false;
    }
    for (uint32_t point = 1; point <= 3; ++point) {
        const int32_t delta =
            tick == 0 ? 0 : static_cast<int32_t>((tick * 7U + point * 13U + seed) % 17U) - 8;
        const size_t base = (point - 1) * 10;
        const size_t offsets[] = {0, 2, 5};
        for (size_t offset : offsets) {
            if (values[base + offset] != INT32_MIN) {
                values[base + offset] += delta;
            }
        }
    }
    return true;
}

}  // namespace rma_demo
