#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/python_runtime_resolver.hpp"
#include "core/shared/utf8_path.hpp"
#include "support/fake_settings_store.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace gf::plugins::bo;
using namespace gf::plugins::bl;
using namespace gf::plugins::ports;
using gf::tests::FakeSettingsStore;

namespace
{
    struct TempDir
    {
        std::filesystem::path path;

        explicit TempDir(const std::string& name)
            : path(std::filesystem::temp_directory_path() / gf::core::utf8ToPath(name))
        {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);
        }

        ~TempDir()
        {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }

        [[nodiscard]] std::filesystem::path touch(const std::string& fileName) const
        {
            const auto file = path / gf::core::utf8ToPath(fileName);
            std::ofstream(file, std::ios::binary) << "#!/usr/bin/env python3\n";
            return file;
        }
    };

    /// Answers PATH lookups from a table and `--version` probes with a per-executable output.
    class ScriptedProcessRunner final : public IExternalProcessRunner
    {
    public:
        std::map<std::string, std::filesystem::path, std::less<>> pathTable;
        std::map<std::filesystem::path, std::string> versionOutput;
        std::vector<ExternalProcessRequest> requests;

        std::expected<ExternalProcessResult, ExternalProcessError>
        run(const ExternalProcessRequest& request, std::stop_token) override
        {
            requests.push_back(request);
            if (const auto it = versionOutput.find(request.executable); it != versionOutput.end())
            {
                return ExternalProcessResult{0, it->second, "", 1};
            }
            return std::unexpected(ExternalProcessError{ExternalProcessErrorKind::NotFound, "missing"});
        }

        std::optional<std::filesystem::path> findExecutableInPath(const std::string_view baseName) const override
        {
            if (const auto it = pathTable.find(baseName); it != pathTable.end()) return it->second;
            return std::nullopt;
        }
    };

    class SingleScriptCatalog final : public IPluginCatalogProvider
    {
    public:
        PluginDescriptor descriptor;

        SingleScriptCatalog()
        {
            descriptor.id = "script-tool";
            descriptor.displayName = "Script tool";
            descriptor.origin = PluginOrigin::Official;
            descriptor.capability = PluginCapability::HistoryRewriter;
            descriptor.runtime = PluginRuntime::Python3;
            descriptor.minRuntimeVersion = "3.6";
            descriptor.executableBaseName = "script-tool";
            descriptor.latestVersion = "1.0.0";
            descriptor.releaseAssets = {PluginReleaseAsset{
                .platform = PlatformTarget::Any,
                .downloadUrl = "https://raw.githubusercontent.com/example/script-tool/v1.0.0/script-tool",
                .sha256Hex = std::string(64, 'a'),
                .archiveKind = ArchiveKind::RawExecutable,
                .binaryRelativePathInArchive = "",
                .expectedSizeBytes = 10,
            }};
        }

        std::vector<PluginDescriptor> listPlugins() const override { return {descriptor}; }

        std::optional<PluginDescriptor> findPlugin(const std::string_view id) const override
        {
            if (id == descriptor.id) return descriptor;
            return std::nullopt;
        }
    };
} // namespace

TEST_CASE("PythonRuntimeResolver parses and compares Python versions", "[unit][plugins][runtime]")
{
    CHECK(PythonRuntimeResolver::parsePythonVersion("Python 3.12.1\n") == "3.12.1");
    CHECK(PythonRuntimeResolver::parsePythonVersion("Python 3.6\r\n") == "3.6");
    CHECK(PythonRuntimeResolver::parsePythonVersion("Python 3.13.0rc1") == "3.13.0");
    CHECK_FALSE(PythonRuntimeResolver::parsePythonVersion("python 3.12").has_value());
    CHECK_FALSE(PythonRuntimeResolver::parsePythonVersion("Python 3").has_value());
    CHECK_FALSE(PythonRuntimeResolver::parsePythonVersion("").has_value());

    CHECK(PythonRuntimeResolver::isVersionAtLeast("3.10.2", "3.6"));
    CHECK(PythonRuntimeResolver::isVersionAtLeast("3.6", "3.6"));
    CHECK(PythonRuntimeResolver::isVersionAtLeast("3.6.0", "3.6"));
    CHECK_FALSE(PythonRuntimeResolver::isVersionAtLeast("3.5.9", "3.6"));
    CHECK_FALSE(PythonRuntimeResolver::isVersionAtLeast("2.7.18", "3.6"));
    CHECK_FALSE(PythonRuntimeResolver::isVersionAtLeast("garbage", "3.6"));
    CHECK(PythonRuntimeResolver::isVersionAtLeast("3.0", ""));
}

TEST_CASE("PythonRuntimeResolver finds Python 3 in PATH, rejects old interpreters and caches probes",
          "[unit][plugins][runtime]")
{
    TempDir dir("gf_python_resolver_test");
    const auto py2 = dir.touch("python");
    const auto py3 = dir.touch("python3");

    ScriptedProcessRunner runner;
    PythonRuntimeResolver resolver(runner);

    SECTION("No interpreter at all")
    {
        const auto res = resolver.resolve(PluginRuntime::Python3, "3.6", {});
        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().code == PluginErrorCode::BinaryNotFound);
    }

    SECTION("Only an old Python is available")
    {
        runner.pathTable["python"] = py2;
        runner.pathTable["python3"] = py2;
        runner.versionOutput[py2] = "Python 2.7.18\n";
        const auto res = resolver.resolve(PluginRuntime::Python3, "3.6", {});
        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().code == PluginErrorCode::InvalidArgument);
        CHECK(res.error().message.find("2.7.18") != std::string::npos);
    }

    SECTION("A recent Python 3 is selected and its probe is cached")
    {
        runner.pathTable["python3"] = py3;
        runner.pathTable["python"] = py2;
        runner.versionOutput[py3] = "Python 3.12.4\n";
        runner.versionOutput[py2] = "Python 2.7.18\n";

        const auto res = resolver.resolve(PluginRuntime::Python3, "3.6", {});
        REQUIRE(res.has_value());
#ifndef _WIN32
        CHECK(res->interpreter == py3);
        CHECK(res->interpreterArguments.empty());
#endif
        CHECK(res->version.starts_with("3."));

        const auto probes = runner.requests.size();
        REQUIRE(resolver.resolve(PluginRuntime::Python3, "3.6", {}).has_value());
        CHECK(runner.requests.size() == probes);
    }

    SECTION("A configured interpreter is the only candidate")
    {
        runner.pathTable["python3"] = py3;
        runner.versionOutput[py3] = "Python 3.12.4\n";

        const auto relative = resolver.resolve(PluginRuntime::Python3, "3.6", "relative/python");
        REQUIRE_FALSE(relative.has_value());
        CHECK(relative.error().code == PluginErrorCode::InvalidCustomPath);

        const auto custom = dir.touch("my python \xc3\xa8");
        runner.versionOutput[custom] = "Python 3.9.1\n";
        const auto res = resolver.resolve(PluginRuntime::Python3, "3.6", custom);
        REQUIRE(res.has_value());
        CHECK(res->interpreter == custom);
        CHECK(res->version == "3.9.1");
    }

    SECTION("Native runtimes are not resolved")
    {
        const auto res = resolver.resolve(PluginRuntime::Native, "", {});
        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().code == PluginErrorCode::InvalidArgument);
    }
}

TEST_CASE("PluginDescriptor falls back to a platform-independent asset", "[unit][plugins][runtime]")
{
    SingleScriptCatalog catalog;
    for (const auto platform : {PlatformTarget::WindowsX64, PlatformTarget::LinuxArm64, PlatformTarget::MacOsArm64})
    {
        const auto asset = catalog.descriptor.findAssetFor(platform);
        REQUIRE(asset.has_value());
        CHECK(asset->platform == PlatformTarget::Any);
    }
    CHECK(toCode(PlatformTarget::Any) == "any");
    CHECK(toCode(PluginRuntime::Python3) == "python3");
    CHECK(toCode(PluginInstallStatus::MissingRuntime) == "missing_runtime");
    CHECK(toCode(PluginCapability::HistoryRewriter) == "history_rewriter");
}

TEST_CASE("PluginManagerService resolves the interpreter of script plugins", "[unit][plugins][runtime]")
{
    TempDir dir("gf_script_plugin_manager_test");
    const auto script = dir.touch("script-tool");
    const auto py3 = dir.touch("python3");
    const auto customPy = dir.touch("custom-python");

    SingleScriptCatalog catalog;
    FakeSettingsStore store;
    ScriptedProcessRunner runner;
    PythonRuntimeResolver resolver(runner);
    PluginManagerService manager(catalog, store, runner, PlatformTarget::LinuxX64, &resolver);

    auto initial = manager.getPluginState("script-tool");
    REQUIRE(initial.has_value());
    CHECK(initial->hasPrebuiltForCurrentPlatform);
    CHECK(initial->status == PluginInstallStatus::NotInstalled);

    // Installed script but no Python: the plugin is not ready and says why.
    auto noPython = manager.recordManagedInstall("script-tool", "1.0.0", script);
    REQUIRE(noPython.has_value());
    CHECK(noPython->status == PluginInstallStatus::MissingRuntime);
    CHECK_FALSE(noPython->isReady());
    CHECK_FALSE(noPython->lastError.empty());

    // Python appears in PATH: ready, launched through the interpreter.
    runner.pathTable["python3"] = py3;
    runner.versionOutput[py3] = "Python 3.11.2\n";
    runner.versionOutput[customPy] = "Python 3.10.0\n";
    auto ready = manager.getPluginState("script-tool");
    REQUIRE(ready.has_value());
    CHECK(ready->status == PluginInstallStatus::InstalledManaged);
    CHECK(ready->isReady());
    CHECK(ready->runtimeVersion == "3.11.2");

    const auto spec = PluginManagerService::launchSpecFor(*ready);
#ifndef _WIN32
    CHECK(spec.executable == py3);
    REQUIRE(spec.prefixArguments.size() == 1);
#endif
    CHECK(spec.prefixArguments.back() == gf::core::pathToUtf8(script));

    // A configured interpreter wins over PATH.
    auto custom = manager.setPluginOption("script-tool", PluginManagerService::kInterpreterPathOption,
                                          gf::core::pathToUtf8(customPy));
    REQUIRE(custom.has_value());
    CHECK(custom->runtimeInterpreterPath == customPy);
    CHECK(custom->runtimeVersion == "3.10.0");

    // Without a resolver a script plugin can never be ready.
    PluginManagerService noResolver(catalog, store, runner, PlatformTarget::LinuxX64);
    auto unresolved = noResolver.getPluginState("script-tool");
    REQUIRE(unresolved.has_value());
    CHECK(unresolved->status == PluginInstallStatus::MissingRuntime);

    // Native plugins keep their direct launch spec.
    PluginState native;
    native.resolvedBinaryPath = script;
    const auto nativeSpec = PluginManagerService::launchSpecFor(native);
    CHECK(nativeSpec.executable == script);
    CHECK(nativeSpec.prefixArguments.empty());
}
