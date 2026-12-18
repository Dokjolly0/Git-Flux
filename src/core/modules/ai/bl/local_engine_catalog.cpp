#include "core/modules/ai/bl/local_engine_catalog.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace gf::ai::bl
{
    namespace
    {
        using bo::LocalModel;
        using bo::LocalWorkerPackage;
        using bo::LocalWorkerRelease;

        bool isLowerHex(const std::string_view text, const std::size_t size)
        {
            return text.size() == size
                && std::ranges::all_of(text, [](const char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
        }

        bool isNameChar(const char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        }

        std::string lower(std::string_view text)
        {
            std::string out(text);
            std::ranges::transform(out, out.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        /// The host of an https URL on the default port, lowercase; empty when the URL is anything else.
        std::string httpsHost(const std::string_view url)
        {
            constexpr std::string_view kScheme = "https://";
            if (url.size() <= kScheme.size() || lower(url.substr(0, kScheme.size())) != kScheme) return {};
            std::string_view rest = url.substr(kScheme.size());
            const auto end = rest.find_first_of("/?#");
            std::string_view authority = rest.substr(0, end);
            if (authority.find('@') != std::string_view::npos) return {}; // no userinfo
            if (authority.ends_with(":443")) authority.remove_suffix(4);
            if (authority.empty() || authority.find(':') != std::string_view::npos) return {};
            const std::string host = lower(authority);
            const bool valid = std::ranges::all_of(host, [](const char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-'; });
            return valid && !host.starts_with('.') && !host.ends_with('.') ? host : std::string{};
        }

        const LocalWorkerRelease kWorker{
            .version = "1",
            .protocol = bo::LocalEngineRequest::kProtocol,
            .license = "MIT (llama.cpp b8681)",
            .homepage = "https://github.com/ggml-org/llama.cpp",
            // The llm-worker-v1 release of .github/workflows/llm-worker.yml (task 7.5d), built from commit feec8de.
            // Settings still accept a custom worker path, for other platforms and for builds of one's own.
            .packages = {
                LocalWorkerPackage{.platform = plugins::bo::PlatformTarget::LinuxX64, .archive = plugins::bo::ArchiveKind::TarGz,
                    .artifact = {.url = "https://github.com/Dokjolly0/Git-Flux/releases/download/llm-worker-v1/gf_llm_worker-1-linux-x64.tar.gz",
                                 .bytes = 8324852ULL,
                                 .sha256 = "53beb60c8fc854234c5e09165958702f882cda836f47ea35dbf7935415f9e2bc"}},
                LocalWorkerPackage{.platform = plugins::bo::PlatformTarget::WindowsX64, .archive = plugins::bo::ArchiveKind::Zip,
                    .artifact = {.url = "https://github.com/Dokjolly0/Git-Flux/releases/download/llm-worker-v1/gf_llm_worker-1-windows-x64.zip",
                                 .bytes = 7811048ULL,
                                 .sha256 = "b81856273d8a4a868a7d25049d0eb0af558102f8ea6a9a379a321f1b6f22fabe"}},
                LocalWorkerPackage{.platform = plugins::bo::PlatformTarget::MacOsArm64, .archive = plugins::bo::ArchiveKind::TarGz,
                    .artifact = {.url = "https://github.com/Dokjolly0/Git-Flux/releases/download/llm-worker-v1/gf_llm_worker-1-macos-arm64.tar.gz",
                                 .bytes = 1476346ULL,
                                 .sha256 = "ffe36dfa03b9dad5966ad92ca9096d0988238c9e4bbba5f8197783239d6d3a4b"}},
            },
        };

        const std::vector<LocalModel> kModels{
            LocalModel{
                .id = "qwen3-1.7b-q8_0",
                .displayName = "Qwen3 1.7B",
                .quantization = "Q8_0",
                .fileName = "Qwen3-1.7B-Q8_0.gguf",
                .repository = "https://huggingface.co/Qwen/Qwen3-1.7B-GGUF",
                .revision = "90862c4b9d2787eaed51d12237eafdfe7c5f6077",
                .license = "Apache-2.0",
                .artifact = {.url = "https://huggingface.co/Qwen/Qwen3-1.7B-GGUF/resolve/"
                                    "90862c4b9d2787eaed51d12237eafdfe7c5f6077/Qwen3-1.7B-Q8_0.gguf",
                             .bytes = 1834426016ULL,
                             .sha256 = "061b54daade076b5d3362dac252678d17da8c68f07560be70818cace6590cb1a"},
                .format = bo::LocalPromptFormat::Qwen3NoThink,
                .contextTokens = 4608,
                .peakMemoryBytes = 2400ULL * 1000 * 1000, // task 7.5a: 2.3 GB with gf_llm_worker on a full pack
                .recommended = true,
                .checksDrafts = false,   // task 7b.1: 1 invented statement found in 8
                .assessesSplits = false, // task 7b.4: 1 pair of independent commits split right in 14
            },
        };
    } // namespace

    const LocalWorkerRelease& LocalEngineCatalog::worker()
    {
        return kWorker;
    }

    const std::vector<LocalModel>& LocalEngineCatalog::models()
    {
        return kModels;
    }

    std::optional<LocalModel> LocalEngineCatalog::findModel(const std::string_view id)
    {
        const auto found = std::ranges::find(kModels, id, &LocalModel::id);
        return found == kModels.end() ? std::nullopt : std::optional(*found);
    }

    const LocalModel& LocalEngineCatalog::recommendedModel()
    {
        const auto found = std::ranges::find(kModels, true, &LocalModel::recommended);
        return found == kModels.end() ? kModels.front() : *found;
    }

    std::optional<LocalWorkerPackage> LocalEngineCatalog::workerFor(const plugins::bo::PlatformTarget platform)
    {
        const auto found = std::ranges::find(kWorker.packages, platform, &LocalWorkerPackage::platform);
        return found == kWorker.packages.end() ? std::nullopt : std::optional(*found);
    }

    bool LocalEngineCatalog::isAllowedWorkerUrl(const std::string_view url)
    {
        const std::string host = httpsHost(url);
        return host == "github.com" || host == "objects.githubusercontent.com" || host == "release-assets.githubusercontent.com";
    }

    bool LocalEngineCatalog::isAllowedModelUrl(const std::string_view url)
    {
        const std::string host = httpsHost(url);
        return host == "huggingface.co" || (host.size() > 6 && host.ends_with(".hf.co"));
    }

    bool LocalEngineCatalog::isValid(const LocalWorkerPackage& package)
    {
        return package.artifact.bytes > 0 && isLowerHex(package.artifact.sha256, 64) && isAllowedWorkerUrl(package.artifact.url)
            && package.archive != plugins::bo::ArchiveKind::RawExecutable;
    }

    bool LocalEngineCatalog::isValid(const LocalModel& model)
    {
        return isWellFormed(model) && isAllowedModelUrl(model.artifact.url);
    }

    bool LocalEngineCatalog::isWellFormed(const LocalModel& model)
    {
        const auto idOk = !model.id.empty() && model.id.size() <= 64
            && std::ranges::all_of(model.id, [](const char c) { return isNameChar(c) && !(c >= 'A' && c <= 'Z'); });
        const auto fileOk = model.fileName.size() > 5 && model.fileName.size() <= 128 && model.fileName.ends_with(".gguf")
            && !model.fileName.starts_with('.') && std::ranges::all_of(model.fileName, isNameChar);
        return idOk && fileOk && isLowerHex(model.revision, 40) && model.artifact.bytes > 0
            && isLowerHex(model.artifact.sha256, 64) && model.contextTokens >= 512;
    }
} // namespace gf::ai::bl
