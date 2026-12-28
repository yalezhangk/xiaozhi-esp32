#include <algorithm>
#include <cassert>
#include <fstream>
#include <iterator>
#include <vector>
#include "ogg_demuxer.h"
int main(int argc, char** argv) {
    assert(argc == 4);
    const int expected_ms[] = {6540, 4560, 4020};
    for (int i = 1; i < argc; ++i) {
        std::ifstream input(argv[i], std::ios::binary);
        std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
        assert(!bytes.empty());
        OggDemuxer demux;
        int duration_ms = 0;
        int packets = 0;
        demux.OnPacket([&](const uint8_t*, int rate, int duration, size_t size) {
            assert(rate == 16000);
            assert(duration == 60 && size > 0);
            duration_ms += duration;
            ++packets;
        });
        // Exercise continuation boundaries used by streaming demux as well as PlaySound.
        for (size_t offset = 0; offset < bytes.size();) {
            const size_t length = std::min(size_t{137}, bytes.size() - offset);
            assert(demux.Process(bytes.data() + offset, length) == length);
            offset += length;
        }
        assert(demux.Finish() && !demux.HasError());
        assert(packets > 0 && duration_ms == expected_ms[i - 1]);
    }
}
