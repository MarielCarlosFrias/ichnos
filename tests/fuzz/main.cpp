// Deterministic standalone driver for the SVG parser fuzz target.
// Kept dependency-free (no libFuzzer) so it runs everywhere via CTest, with
// ASan/UBSan builds turning parser defects into test failures.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

namespace {

// SplitMix64: deterministic, seeded, no platform dependencies.
std::uint64_t next_random(std::uint64_t& state) noexcept {
    state += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state;
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void mutate(std::string& data, std::uint64_t& rng) {
    if (data.empty()) {
        data.push_back(static_cast<char>(next_random(rng) & 0xFFU));
        return;
    }
    const std::size_t rounds = 1U + static_cast<std::size_t>(next_random(rng) % 4U);
    for (std::size_t r = 0; r < rounds && !data.empty(); ++r) {
        const std::size_t choice = static_cast<std::size_t>(next_random(rng) % 4U);
        const std::size_t pos = static_cast<std::size_t>(next_random(rng) % data.size());
        switch (choice) {
            case 0:  // bit flip
                data[pos] = static_cast<char>(static_cast<std::uint8_t>(data[pos]) ^
                                              (1U << (next_random(rng) % 8U)));
                break;
            case 1:  // insert a random byte
                data.insert(pos, 1U, static_cast<char>(next_random(rng) & 0xFFU));
                break;
            case 2:  // truncate
                data.resize(pos);
                break;
            default:  // duplicate a slice
                if (pos + 8U < data.size()) {
                    data.insert(pos, data.substr(pos, 8U));
                }
                break;
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::size_t iterations = 50000;
    if (argc > 1) {
 iterations = static_cast<std::size_t>(std::stoull(argv[1]));
    }
    const std::filesystem::path corpus_dir =
        (argc > 2) ? std::filesystem::path(argv[2]) : std::filesystem::path("tests/fuzz/corpus");

    std::vector<std::string> seeds;
    std::error_code ec;
    if (std::filesystem::is_directory(corpus_dir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(corpus_dir, ec)) {
            if (entry.is_regular_file()) {
                seeds.push_back(read_file(entry.path()));
            }
        }
    }
    if (seeds.empty()) {
        seeds.emplace_back("<svg xmlns=\"http://www.w3.org/2000/svg\"><path d=\"M0 0 L10 10 Z\"/></svg>");
    }

    std::uint64_t rng = 0xC0FFEE123456789ULL;
    for (const auto& seed : seeds) {
        LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(seed.data()), seed.size());
    }
    for (std::size_t i = 0; i < iterations; ++i) {
        std::string data = seeds[i % seeds.size()];
        mutate(data, rng);
        if (data.size() > 96U * 1024U) {
            data.resize(96U * 1024U);
        }
        LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
    }
    std::printf("fuzz_svg_parser: %zu seeds, %zu mutations, no crash\n", seeds.size(), iterations);
    return 0;
}
