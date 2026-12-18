#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/local_engine_catalog.hpp"

#include <set>
#include <string>

// Task 7.5b: the compiled-in catalog of the managed local engine.

using gf::ai::bl::LocalEngineCatalog;

TEST_CASE("The local catalog pins the model chosen in task 7.4a", "[unit][ai][local]")
{
    const auto& model = LocalEngineCatalog::recommendedModel();
    CHECK(model.id == "qwen3-1.7b-q8_0");
    CHECK(model.artifact.bytes == 1834426016ULL);
    CHECK(model.artifact.sha256 == "061b54daade076b5d3362dac252678d17da8c68f07560be70818cace6590cb1a");
    CHECK(model.artifact.url.find(model.revision) != std::string::npos); // the URL names the pinned revision
    CHECK(model.artifact.url.ends_with("/" + model.fileName));
    CHECK(model.license == "Apache-2.0");

    std::set<std::string> ids;
    for (const auto& entry : LocalEngineCatalog::models())
    {
        INFO(entry.id);
        CHECK(LocalEngineCatalog::isValid(entry));
        CHECK(ids.insert(entry.id).second);
    }
    CHECK(LocalEngineCatalog::findModel("qwen3-1.7b-q8_0").has_value());
    CHECK_FALSE(LocalEngineCatalog::findModel("qwen3-14b-q8_0").has_value());

    // Task 7.9: the 4B, recommended with a GPU only, at the revision and hash measured
    const auto large = LocalEngineCatalog::findModel("qwen3-4b-q8_0");
    REQUIRE(large.has_value());
    CHECK_FALSE(large->recommended);
    CHECK(large->recommendedWithGpu);
    CHECK(large->artifact.bytes == 4280404704ULL);
    CHECK(large->artifact.sha256 == "8c2f07f26af9747e41988551106f149b03eb9b5cb6df636027b6bf6278473300");
    CHECK(large->artifact.url.find(large->revision) != std::string::npos);
    CHECK(large->gpuMemoryBytes > model.gpuMemoryBytes);

    // The 8B in two sizes (task 7.9): Q8_0 for a large GPU, Q4_K_M for an 8 GB one, both at the measured revision
    const auto eight = LocalEngineCatalog::findModel("qwen3-8b-q8_0");
    const auto eightSmall = LocalEngineCatalog::findModel("qwen3-8b-q4_k_m");
    REQUIRE(eight.has_value());
    REQUIRE(eightSmall.has_value());
    CHECK(eight->artifact.sha256 == "408b955510e196121c1c375201744783b5c9a43c7956d73fc78df54c66e883d6");
    CHECK(eight->artifact.bytes == 8709518112ULL);
    CHECK(eightSmall->artifact.sha256 == "d98cdcbd03e17ce47681435b5150e34c1417f50b5c0019dd560e4882c5745785");
    CHECK(eightSmall->artifact.bytes == 5027783488ULL);
    for (const auto& entry : {*eight, *eightSmall})
    {
        CHECK(entry.recommendedWithGpu);
        CHECK_FALSE(entry.recommended);
        CHECK(entry.artifact.url.find(entry.revision) != std::string::npos);
        CHECK(entry.artifact.url.ends_with("/" + entry.fileName));
    }
    CHECK(eight->gpuMemoryBytes > eightSmall->gpuMemoryBytes);
    CHECK(eightSmall->gpuMemoryBytes > large->gpuMemoryBytes);

    const auto& worker = LocalEngineCatalog::worker();
    CHECK(worker.protocol == gf::ai::bo::LocalEngineRequest::kProtocol);
    for (const auto& package : worker.packages) CHECK(LocalEngineCatalog::isValid(package));
}

TEST_CASE("The local catalog pins the llm-worker-v2 packages for the three release platforms", "[unit][ai][local]")
{
    using gf::plugins::bo::PlatformTarget;
    const auto& worker = LocalEngineCatalog::worker();
    CHECK(worker.version == "2");
    CHECK(worker.packages.size() == 3);

    std::set<PlatformTarget> platforms;
    for (const auto& package : worker.packages) CHECK(platforms.insert(package.platform).second);

    const std::string release = "https://github.com/Dokjolly0/Git-Flux/releases/download/llm-worker-v" + worker.version + "/";
    for (const auto& [platform, name] : {std::pair{PlatformTarget::LinuxX64, "linux-x64.tar.gz"},
                                        std::pair{PlatformTarget::WindowsX64, "windows-x64.zip"},
                                        std::pair{PlatformTarget::MacOsArm64, "macos-arm64.tar.gz"}})
    {
        INFO(name);
        const auto package = LocalEngineCatalog::workerFor(platform);
        REQUIRE(package.has_value());
        CHECK(package->artifact.url == release + "gf_llm_worker-" + worker.version + "-" + name);
        CHECK(package->artifact.bytes > 1'000'000ULL);
        CHECK(package->archive == (platform == PlatformTarget::WindowsX64 ? gf::plugins::bo::ArchiveKind::Zip
                                                                            : gf::plugins::bo::ArchiveKind::TarGz));
    }
    CHECK_FALSE(LocalEngineCatalog::workerFor(PlatformTarget::Unsupported).has_value());
}

TEST_CASE("Only official HTTPS hosts are allowed for the local engine", "[unit][ai][local]")
{
    CHECK(LocalEngineCatalog::isAllowedModelUrl("https://huggingface.co/Qwen/Qwen3-1.7B-GGUF/resolve/abc/x.gguf"));
    CHECK(LocalEngineCatalog::isAllowedModelUrl("https://us.aws.cdn.hf.co/xet-bridge-us/abc?x=1"));
    CHECK(LocalEngineCatalog::isAllowedModelUrl("HTTPS://HuggingFace.co:443/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedModelUrl("http://huggingface.co/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedModelUrl("https://huggingface.co:8443/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedModelUrl("https://huggingface.co.evil.com/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedModelUrl("https://evilhf.co/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedModelUrl("https://.hf.co/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedModelUrl("https://user@huggingface.co/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedModelUrl("https://github.com/x"));

    CHECK(LocalEngineCatalog::isAllowedWorkerUrl("https://github.com/o/GitFlux/releases/download/llm-worker-v1/a.tar.gz"));
    CHECK(LocalEngineCatalog::isAllowedWorkerUrl("https://release-assets.githubusercontent.com/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedWorkerUrl("https://raw.githubusercontent.com/x"));
    CHECK_FALSE(LocalEngineCatalog::isAllowedWorkerUrl("https://huggingface.co/x"));
}

TEST_CASE("Catalog entries with unsafe names or digests are invalid", "[unit][ai][local]")
{
    const auto good = LocalEngineCatalog::recommendedModel();
    const auto invalid = [&](auto change)
    {
        auto model = good;
        change(model);
        return !LocalEngineCatalog::isValid(model);
    };
    CHECK(invalid([](auto& m) { m.id = "Qwen"; }));
    CHECK(invalid([](auto& m) { m.id = "../x"; }));
    CHECK(invalid([](auto& m) { m.fileName = "../x.gguf"; }));
    CHECK(invalid([](auto& m) { m.fileName = "x.bin"; }));
    CHECK(invalid([](auto& m) { m.fileName = ".gguf"; }));
    CHECK(invalid([](auto& m) { m.revision = "main"; }));
    CHECK(invalid([](auto& m) { m.artifact.sha256 = std::string(64, 'A'); }));
    CHECK(invalid([](auto& m) { m.artifact.bytes = 0; }));
    CHECK(invalid([](auto& m) { m.artifact.url = "https://example.com/x.gguf"; }));

    gf::ai::bo::LocalWorkerPackage package{.platform = gf::plugins::bo::PlatformTarget::LinuxX64,
                                           .archive = gf::plugins::bo::ArchiveKind::TarGz,
                                           .artifact = {.url = "https://github.com/o/r/releases/download/t/a.tar.gz",
                                                        .bytes = 10,
                                                        .sha256 = std::string(64, 'a')}};
    CHECK(LocalEngineCatalog::isValid(package));
    package.archive = gf::plugins::bo::ArchiveKind::RawExecutable;
    CHECK_FALSE(LocalEngineCatalog::isValid(package));
}
