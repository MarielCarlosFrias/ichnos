#include "ichnos/ai/ai_engine.hpp"
#include "ichnos/trace/image.hpp"
#include "test_framework.hpp"

#include <filesystem>
#include <fstream>

using namespace ichnos::ai;
using namespace ichnos::core;
using namespace ichnos::trace;

TEST_CASE("AI model SHA-256 verification, import, memory estimate, and 1024px cap") {
    const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "ichnos_ai_test";
    std::filesystem::remove_all(tmp);
    const std::filesystem::path src = tmp / "dummy_u2netp.onnx";
    const std::filesystem::path models_dir = tmp / "models";
    std::filesystem::create_directories(tmp);

    {
        std::ofstream out(src, std::ios::binary);
        out << "ONNX_DUMMY_PAYLOAD_FOR_SHA256_TEST";
    }

    auto sha = AiEngine::compute_file_sha256(src);
    REQUIRE(sha.has_value());
    CHECK(sha->size() == 64);

    // Mismatched SHA-256 must be rejected with SecurityViolation
    ModelSpec bad_spec;
    bad_spec.id = "u2netp";
    bad_spec.expected_sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
    auto bad_import = AiEngine::import_model(src, models_dir, bad_spec);
    REQUIRE(!bad_import.has_value());
    CHECK(bad_import.error().code == ErrorCode::SecurityViolation);

    // Matching SHA-256 succeeds
    ModelSpec good_spec;
    good_spec.id = "u2netp";
    good_spec.expected_sha256 = *sha;
    auto good_import = AiEngine::import_model(src, models_dir, good_spec);
    REQUIRE(good_import.has_value());
    CHECK(good_import->hash_verified);

    const auto listed = AiEngine::list_installed_models(models_dir);
    REQUIRE(listed.size() == 1);
    CHECK(listed[0].sha256 == *sha);

    // Memory estimation
    CHECK(AiEngine::estimate_memory_bytes(512, 512, ModelKind::BackgroundRemoval) >
          64ULL * 1024ULL * 1024ULL);

    // Input > 1024 px rejected cleanly
    AiEngine engine;
    auto big_img = ImageBuffer::create(1025, 512, Color::white());
    REQUIRE(big_img.has_value());
    auto res_big = engine.run_background_removal(*big_img, good_import->file_path, *sha);
    REQUIRE(!res_big.has_value());
    CHECK(res_big.error().code == ErrorCode::LimitExceeded);

    // Probe runtime never crashes even when ONNX Runtime is absent
    const auto rt = engine.probe_runtime();
    CHECK(!rt.status_message.empty());

    std::filesystem::remove_all(tmp);
}
