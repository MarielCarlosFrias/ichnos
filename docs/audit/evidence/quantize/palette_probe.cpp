#include "quantize.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/render/render.hpp"
#include <cstdio>
#include <string>
int main(int argc, char** argv) {
    auto img = ichnos::render::load_raster_image(argv[1]);
    if (!img) { printf("load failed: %s\n", img.error().message.c_str()); return 1; }
    const std::size_t max_colors = argc > 2 ? std::stoul(argv[2]) : 8;
    const bool auto_colors = argc > 3 ? std::string(argv[3]) == "auto" : true;
    auto q = ichnos::trace::detail::quantize_colors(img->data(), img->width(), img->height(), max_colors, auto_colors, nullptr);
    if (!q) { printf("quantize failed\n"); return 1; }
    printf("palette entries: %zu\n", q->palette.size());
    for (std::size_t i = 0; i < q->palette.size(); ++i) {
        printf("  #%02x%02x%02x  count=%zu\n", q->palette[i].r, q->palette[i].g, q->palette[i].b, q->counts[i]);
    }
    return 0;
}
