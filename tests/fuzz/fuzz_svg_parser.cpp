#include "ichnos/core/path.hpp"
#include "ichnos/svg/svg_io.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view input(reinterpret_cast<const char*>(data), size);
    ichnos::svg::SvgLimits limits;
    limits.max_file_bytes = 64 * 1024;
    limits.max_node_count = 1000;
    limits.max_path_segments = 2000;
    (void)ichnos::svg::parse_svg(input, limits);
    (void)ichnos::core::PathData::from_svg_d(input, limits.max_path_segments);
    return 0;
}
