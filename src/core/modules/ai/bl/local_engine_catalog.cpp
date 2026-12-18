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
            .version = "3",
            .protocol = bo::LocalEngineRequest::kProtocol,
            .license = "MIT (llama.cpp b8681)",
            .homepage = "https://github.com/ggml-org/llama.cpp",
            // The llm-worker-v3 release of .github/workflows/llm-worker.yml (task 7.9), built from commit 6df36f4: the
            // GPU with Vulkan (Linux, Windows) or Metal (macOS), the processor otherwise; it answers the GPU probe.
            // Settings still accept a custom worker path, for other platforms and for builds of one's own.
            .packages = {
                LocalWorkerPackage{.platform = plugins::bo::PlatformTarget::LinuxX64, .archive = plugins::bo::ArchiveKind::TarGz,
                    .artifact = {.url = "https://github.com/Dokjolly0/Git-Flux/releases/download/llm-worker-v3/gf_llm_worker-3-linux-x64.tar.gz",
                                 .bytes = 21405399ULL,
                                 .sha256 = "e987e9943354e4a392ac380a436a72719f17fa9ad89dc45165cdffe9fdf4133d"}},
                LocalWorkerPackage{.platform = plugins::bo::PlatformTarget::WindowsX64, .archive = plugins::bo::ArchiveKind::Zip,
                    .artifact = {.url = "https://github.com/Dokjolly0/Git-Flux/releases/download/llm-worker-v3/gf_llm_worker-3-windows-x64.zip",
                                 .bytes = 24709135ULL,
                                 .sha256 = "8440a06dbc00423ae3517e25aaa89a9f4b46c2ac7c40dae19f01b2f0388401f3"}},
                LocalWorkerPackage{.platform = plugins::bo::PlatformTarget::MacOsArm64, .archive = plugins::bo::ArchiveKind::TarGz,
                    .artifact = {.url = "https://github.com/Dokjolly0/Git-Flux/releases/download/llm-worker-v3/gf_llm_worker-3-macos-arm64.tar.gz",
                                 .bytes = 1631414ULL,
                                 .sha256 = "831c709067d8537c0cc40cb4bebd8e10ce79e55b2d77f6cc7e260fcc1fd0a58c"}},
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
                .gpuMemoryBytes = 2500ULL * 1000 * 1000,  // task 7.9: 2.5 GB at the peak of a digest
                .recommended = true,
                .checksDrafts = false,   // task 7b.1: 1 invented statement found in 8
                .assessesSplits = false, // task 7b.4: 1 pair of independent commits split right in 14
            },
            // Task 7.9: 4 good messages of 6 on large commits against 0 for the 1.7B, in 22-33 s on an RTX 4070
            // Laptop; 5.5-8.5 min on the processor (docs/performance/phase7-gpu.md)
            LocalModel{
                .id = "qwen3-4b-q8_0",
                .displayName = "Qwen3 4B",
                .quantization = "Q8_0",
                .fileName = "Qwen3-4B-Q8_0.gguf",
                .repository = "https://huggingface.co/Qwen/Qwen3-4B-GGUF",
                .revision = "bc640142c66e1fdd12af0bd68f40445458f3869b",
                .license = "Apache-2.0",
                .artifact = {.url = "https://huggingface.co/Qwen/Qwen3-4B-GGUF/resolve/"
                                    "bc640142c66e1fdd12af0bd68f40445458f3869b/Qwen3-4B-Q8_0.gguf",
                             .bytes = 4280404704ULL,
                             .sha256 = "8c2f07f26af9747e41988551106f149b03eb9b5cb6df636027b6bf6278473300"},
                .format = bo::LocalPromptFormat::Qwen3NoThink,
                .contextTokens = 4608,
                .peakMemoryBytes = 5000ULL * 1000 * 1000, // task 7.9: 4.9 GB on the processor with a full pack
                .gpuMemoryBytes = 5000ULL * 1000 * 1000,  // task 7.9: 5.0 GB at the peak of a digest
                .recommended = false,
                .checksDrafts = false,   // not measured on draft reviews (task 7b.1)
                .assessesSplits = false, // not measured on splits (task 7b.4)
                .recommendedWithGpu = true,
            },
            // Task 7.9: on 9 commits the 8B wrote the most precise subjects, with no chore for a feature; Q4_K_M and Q8_0
            // chose almost the same words. It still writes feat for fixes. Q8_0 for a GPU with 12 GB or more.
            LocalModel{
                .id = "qwen3-8b-q8_0",
                .displayName = "Qwen3 8B",
                .quantization = "Q8_0",
                .fileName = "Qwen3-8B-Q8_0.gguf",
                .repository = "https://huggingface.co/Qwen/Qwen3-8B-GGUF",
                .revision = "7c41481f57cb95916b40956ab2f0b139b296d974",
                .license = "Apache-2.0",
                .artifact = {.url = "https://huggingface.co/Qwen/Qwen3-8B-GGUF/resolve/"
                                    "7c41481f57cb95916b40956ab2f0b139b296d974/Qwen3-8B-Q8_0.gguf",
                             .bytes = 8709518112ULL,
                             .sha256 = "408b955510e196121c1c375201744783b5c9a43c7956d73fc78df54c66e883d6"},
                .format = bo::LocalPromptFormat::Qwen3NoThink,
                .contextTokens = 4608,
                .peakMemoryBytes = 9600ULL * 1000 * 1000, // task 7.9: 9.5 GB on the processor, 52-190 s a message
                .gpuMemoryBytes = 9800ULL * 1000 * 1000,  // task 7.9: estimated, weights + KV cache + buffers
                .recommended = false,
                .checksDrafts = false,   // not measured on draft reviews (task 7b.1)
                .assessesSplits = false, // not measured on splits (task 7b.4)
                .recommendedWithGpu = true,
            },
            // Q4_K_M: the 8B on an 8 GB GPU, in 4-5 s a message on an RTX 4070 Laptop
            LocalModel{
                .id = "qwen3-8b-q4_k_m",
                .displayName = "Qwen3 8B Q4",
                .quantization = "Q4_K_M",
                .fileName = "Qwen3-8B-Q4_K_M.gguf",
                .repository = "https://huggingface.co/Qwen/Qwen3-8B-GGUF",
                .revision = "7c41481f57cb95916b40956ab2f0b139b296d974",
                .license = "Apache-2.0",
                .artifact = {.url = "https://huggingface.co/Qwen/Qwen3-8B-GGUF/resolve/"
                                    "7c41481f57cb95916b40956ab2f0b139b296d974/Qwen3-8B-Q4_K_M.gguf",
                             .bytes = 5027783488ULL,
                             .sha256 = "d98cdcbd03e17ce47681435b5150e34c1417f50b5c0019dd560e4882c5745785"},
                .format = bo::LocalPromptFormat::Qwen3NoThink,
                .contextTokens = 4608,
                // task 7.9: 8.9 GiB on the processor, 82 s a message; the processor keeps a repacked copy of Q4_K
                .peakMemoryBytes = 9200ULL * 1000 * 1000,
                .gpuMemoryBytes = 5600ULL * 1000 * 1000, // task 7.9: 5.3 GiB at the peak on an RTX 4070 Laptop
                .recommended = false,
                .checksDrafts = false,   // not measured on draft reviews (task 7b.1)
                .assessesSplits = false, // not measured on splits (task 7b.4)
                .recommendedWithGpu = true,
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
