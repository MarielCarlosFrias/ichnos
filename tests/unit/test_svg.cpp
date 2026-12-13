#include "ichnos/core/document.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "test_framework.hpp"

#include <filesystem>
#include <string>

using namespace ichnos::core;
using namespace ichnos::svg;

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
