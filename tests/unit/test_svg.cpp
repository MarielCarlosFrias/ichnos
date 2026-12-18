#include "ichnos/core/document.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "test_framework.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace ichnos::core;
using namespace ichnos::svg;

namespace {
[[nodiscard]] std::string read_whole_file(const std::filesystem::path& p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
}  // namespace

TEST_CASE("SVG round-trip determinism") {
    const std::string input_svg = R"svg(<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">
  <defs>
    <linearGradient id="grad1" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0" stop-color="#ff0000"/>
      <stop offset="1" stop-color="#0000ff"/>
    </linearGradient>
  </defs>
  <g id="layer1">
    <rect id="bg" x="10" y="10" width="80" height="40" rx="5" ry="5" fill="url(#grad1)"/>
    <ellipse id="dot" cx="150" cy="50" rx="20" ry="15" fill="#00ff00" stroke="#000000" stroke-width="2"/>
    <path id="tri" d="M 10 80 L 40 80 L 25 60 Z" fill="#ff8000" shape-rendering="crispEdges"/>
  </g>
</svg>)svg";

    auto parsed1 = parse_svg(input_svg);
    REQUIRE(parsed1.has_value());
    CHECK(parsed1->warnings.empty());
    CHECK(parsed1->document.object_count() == 5);  // root + layer1 + 3 shapes
    CHECK(parsed1->document.gradients().size() == 1);

    auto written1 = write_svg(parsed1->document);
    REQUIRE(written1.has_value());

    auto parsed2 = parse_svg(*written1);
    REQUIRE(parsed2.has_value());
    auto written2 = write_svg(parsed2->document);
    REQUIRE(written2.has_value());

    // Deterministic byte-for-byte round-trip
    CHECK(*written1 == *written2);
}

TEST_CASE("SVG security sanitization strips scripts, handlers, foreignObject, external href") {
    const std::string malicious_svg = R"svg(
<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100" onload="alert(1)">
  <script>alert('xss')</script>
  <foreignObject width="50" height="50"><div>html</div></foreignObject>
  <a href="https://evil.example/steal">
    <rect id="safe_rect" x="0" y="0" width="10" height="10" onclick="steal()" fill="#112233"/>
  </a>
</svg>)svg";

    auto parsed = parse_svg(malicious_svg);
    REQUIRE(parsed.has_value());
    CHECK(parsed->warnings.size() >= 4);

    auto out = write_svg(parsed->document);
    REQUIRE(out.has_value());
    CHECK(out->find("script") == std::string::npos);
    CHECK(out->find("foreignObject") == std::string::npos);
    CHECK(out->find("onload") == std::string::npos);
    CHECK(out->find("onclick") == std::string::npos);
    CHECK(out->find("evil.example") == std::string::npos);
    CHECK(out->find("safe_rect") != std::string::npos);
}

TEST_CASE("SVG XXE and resource limit enforcement") {
    const std::string xxe_svg = R"svg(<?xml version="1.0"?>
<!DOCTYPE svg [ <!ENTITY xxe SYSTEM "file:///etc/passwd"> ]>
<svg width="10" height="10"></svg>)svg";

    auto xxe_res = parse_svg(xxe_svg);
    REQUIRE(!xxe_res.has_value());
    CHECK(xxe_res.error().code == ErrorCode::SecurityViolation);

    SvgLimits tiny_limits;
    tiny_limits.max_dimension = 100.0;
    auto dim_res = parse_svg("<svg width=\"500\" height=\"50\"></svg>", tiny_limits);
    REQUIRE(!dim_res.has_value());
    CHECK(dim_res.error().code == ErrorCode::LimitExceeded);

    tiny_limits.max_dimension = 1000.0;
    tiny_limits.max_nesting_depth = 2;
    auto depth_res = parse_svg("<svg><g><g><rect width=\"1\" height=\"1\"/></g></g></svg>", tiny_limits);
    REQUIRE(!depth_res.has_value());
    CHECK(depth_res.error().code == ErrorCode::LimitExceeded);
}

TEST_CASE("Path traversal guard and atomic file I/O + autosave") {
    const std::filesystem::path base = std::filesystem::temp_directory_path() / "ichnos_test_io";
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);

    auto bad_rel = resolve_safe_path(base, "../etc/passwd");
    CHECK(!bad_rel.has_value());
    CHECK(bad_rel.error().code == ErrorCode::SecurityViolation);

    auto bad_abs = resolve_safe_path(base, "/etc/passwd");
    CHECK(!bad_abs.has_value());
    CHECK(bad_abs.error().code == ErrorCode::SecurityViolation);

    auto good = resolve_safe_path(base, "sub/drawing.svg");
    REQUIRE(good.has_value());

    Document doc;
    SceneObject obj;
    obj.name = "circle1";
    obj.geometry = EllipseGeometry{50.0, 50.0, 25.0, 25.0};
    REQUIRE(doc.add_object(obj).has_value());

    REQUIRE(save_svg_file(doc, *good).has_value());
    REQUIRE(std::filesystem::exists(*good));

    auto reloaded = load_svg_file(*good);
    REQUIRE(reloaded.has_value());
    CHECK(reloaded->document.object_count() == 2);

    REQUIRE(write_autosave(doc, *good).has_value());
    CHECK(has_autosave(*good));
    REQUIRE(clear_autosave(*good).has_value());
    CHECK(!has_autosave(*good));

    std::filesystem::remove_all(base);
}

// Regression: a malformed <path> 'd' must be skipped (per SVG spec the element
// is inert), not abort the whole document; numeric character references must be
// decoded.
TEST_CASE("SVG parser skips malformed paths and decodes numeric entities") {
    const std::string svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100">
  <rect id="r" x="0" y="0" width="10" height="10" fill="#ff0000"/>
  <path id="bad" d="M 0 0 L Q 10 10" fill="#00ff00"/>
  <circle id="c" cx="50" cy="50" r="10" fill="#0000ff"/>
</svg>)svg";
    auto parsed = parse_svg(svg);
    REQUIRE(parsed.has_value());  // old behaviour: the bad path aborted the doc
    // root + rect + circle survive; the malformed path is skipped.
    CHECK(parsed->document.object_count() == 3);
    bool saw_path_warning = false;
    for (const auto& w : parsed->warnings) {
        if (w.find("malformed") != std::string::npos) {
            saw_path_warning = true;
        }
    }
    CHECK(saw_path_warning);

    // Numeric character references decode in attribute values: fill="&#35;00ff00"
    // is "#00ff00" (green). Before the fix the entity stayed literal and the
    // colour failed to parse.
    const std::string ent_svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect id="rr" x="0" y="0" width="5" height="5" fill="&#35;00ff00"/></svg>)svg";
    auto parsed2 = parse_svg(ent_svg);
    REQUIRE(parsed2.has_value());
    const auto* root2 = parsed2->document.find_object(parsed2->document.root_id());
    REQUIRE(root2 != nullptr);
    const auto* grp = std::get_if<GroupGeometry>(&root2->geometry);
    REQUIRE(grp != nullptr);
    REQUIRE(!grp->children.empty());
    const auto* rect = parsed2->document.find_object(grp->children.front());
    REQUIRE(rect != nullptr);
    const auto* fill = std::get_if<Color>(&rect->style.fill);
    REQUIRE(fill != nullptr);
    CHECK(fill->r == 0);
    CHECK(fill->g == 255);
    CHECK(fill->b == 0);
}

// Regression: `opacity` is not an inherited SVG property. A group's opacity
// used to leak into every child, and the renderer then applied it twice (a 0.5
// group rendered its children at 0.25). The child must keep its own opacity.
TEST_CASE("SVG group opacity is not inherited by children") {
    const std::string svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100">
  <g id="g" opacity="0.5"><rect id="r" x="0" y="0" width="10" height="10" fill="#ff0000"/></g>
</svg>)svg";
    auto parsed = parse_svg(svg);
    REQUIRE(parsed.has_value());
    const auto* root = parsed->document.find_object(parsed->document.root_id());
    REQUIRE(root != nullptr);
    const auto* root_grp = std::get_if<GroupGeometry>(&root->geometry);
    REQUIRE(root_grp != nullptr);
    REQUIRE(root_grp->children.size() == 1);
    const auto* g = parsed->document.find_object(root_grp->children.front());
    REQUIRE(g != nullptr);
    CHECK(g->style.opacity == 0.5);  // the group keeps its own opacity
    const auto* g_grp = std::get_if<GroupGeometry>(&g->geometry);
    REQUIRE(g_grp != nullptr);
    REQUIRE(g_grp->children.size() == 1);
    const auto* r = parsed->document.find_object(g_grp->children.front());
    REQUIRE(r != nullptr);
    CHECK(r->style.opacity == 1.0);  // the child does NOT inherit it
}

// Regression: negative dimensions are invalid in SVG (clamped to 0), and
// percentage geometry resolves against the viewport (width/height axes).
TEST_CASE("SVG parser clamps negative dimensions and resolves percentage geometry") {
    const std::string svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">
  <rect id="neg" x="0" y="0" width="-50" height="-30" rx="-5"/>
  <rect id="pct" x="50%" y="50%" width="25%" height="20%"/>
</svg>)svg";
    auto parsed = parse_svg(svg);
    REQUIRE(parsed.has_value());
    const auto* root = parsed->document.find_object(parsed->document.root_id());
    REQUIRE(root != nullptr);
    const auto* grp = std::get_if<GroupGeometry>(&root->geometry);
    REQUIRE(grp != nullptr);
    REQUIRE(grp->children.size() == 2);

    const auto* neg = parsed->document.find_object(grp->children[0]);
    REQUIRE(neg != nullptr);
    const auto* rn = std::get_if<RectGeometry>(&neg->geometry);
    REQUIRE(rn != nullptr);
    CHECK(rn->width == 0.0);
    CHECK(rn->height == 0.0);
    CHECK(rn->rx == 0.0);

    const auto* pct = parsed->document.find_object(grp->children[1]);
    REQUIRE(pct != nullptr);
    const auto* rp = std::get_if<RectGeometry>(&pct->geometry);
    REQUIRE(rp != nullptr);
    CHECK(rp->x == 100.0);
    CHECK(rp->y == 50.0);
    CHECK(rp->width == 50.0);
    CHECK(rp->height == 20.0);
}

// Regression: a group's opacity must survive a write/reload round-trip.
TEST_CASE("SVG writer round-trips group opacity") {
    const std::string svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100">
  <g id="g" opacity="0.5"><rect x="0" y="0" width="10" height="10" fill="#ff0000"/></g>
</svg>)svg";
    auto parsed = parse_svg(svg);
    REQUIRE(parsed.has_value());
    auto written = write_svg(parsed->document);
    REQUIRE(written.has_value());

    auto reparsed = parse_svg(*written);
    REQUIRE(reparsed.has_value());
    const auto* root = reparsed->document.find_object(reparsed->document.root_id());
    REQUIRE(root != nullptr);
    const auto* grp = std::get_if<GroupGeometry>(&root->geometry);
    REQUIRE(grp != nullptr);
    REQUIRE(grp->children.size() == 1);
    const auto* g = reparsed->document.find_object(grp->children.front());
    REQUIRE(g != nullptr);
    CHECK(g->style.opacity == 0.5);  // group opacity preserved through the writer
    const auto* g_grp = std::get_if<GroupGeometry>(&g->geometry);
    REQUIRE(g_grp != nullptr);
    REQUIRE(g_grp->children.size() == 1);
    const auto* r = reparsed->document.find_object(g_grp->children.front());
    REQUIRE(r != nullptr);
    CHECK(r->style.opacity == 1.0);  // child still does not inherit it
}

// Regression: load_svg_file enforces the size limit before parsing and refuses
// non-regular files (a directory must not be read as a document).
TEST_CASE("load_svg_file enforces size limits and rejects non-regular files") {
    const auto base = std::filesystem::temp_directory_path() / "ichnos_test_io_limits";
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);

    const auto big = base / "big.svg";
    {
        std::ofstream out(big);
        out << std::string(4096, ' ');
    }
    SvgLimits tight;
    tight.max_file_bytes = 1024;
    const auto too_big = load_svg_file(big, tight);
    CHECK(!too_big.has_value());
    CHECK(too_big.error().code == ErrorCode::LimitExceeded);

    // A directory is not a regular file: rejected, not read.
    const auto dir_res = load_svg_file(base, tight);
    CHECK(!dir_res.has_value());

    std::filesystem::remove_all(base);
}

// Regression: write_file_atomic replaces content via temp+rename and leaves no
// temporary file behind on success.
TEST_CASE("write_file_atomic replaces content and leaves no temp behind") {
    const auto base = std::filesystem::temp_directory_path() / "ichnos_test_atomic";
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);
    const auto f = base / "out.svg";

    REQUIRE(write_file_atomic(f, "first").has_value());
    CHECK(read_whole_file(f) == "first");

    REQUIRE(write_file_atomic(f, "second-content").has_value());
    CHECK(read_whole_file(f) == "second-content");

    int count = 0;
    for (const auto& e : std::filesystem::directory_iterator(base)) {
        (void)e;
        ++count;
    }
    CHECK(count == 1);  // only out.svg; the temp was renamed away

    std::filesystem::remove_all(base);
}
