#pragma once

#include "core/modules/ai/bo/local_engine.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace gf::ai::bo
{
    /// A file the managed local engine downloads (task 7.5b): pinned URL, exact size and SHA-256. Nothing is
    /// accepted that differs by one byte.
    struct LocalArtifact
    {
        std::string url;
        std::uint64_t bytes = 0;
        std::string sha256; // lowercase hex

        bool operator==(const LocalArtifact&) const = default;
    };

    /// gf_llm_worker for one platform: an archive with the worker, its libraries and CPU variants, flat.
    struct LocalWorkerPackage
    {
        plugins::bo::PlatformTarget platform = plugins::bo::PlatformTarget::Unsupported;
        plugins::bo::ArchiveKind archive = plugins::bo::ArchiveKind::TarGz;
        LocalArtifact artifact;
    };

    /// The worker release this GitFlux version accepts, published by .github/workflows/llm-worker.yml.
    struct LocalWorkerRelease
    {
        std::string version;
        int protocol = LocalEngineRequest::kProtocol;
        std::string license;
        std::string homepage;
        std::vector<LocalWorkerPackage> packages;
    };

    /// A model the user can choose. Weights are data: stored without execute permission, never run.
    struct LocalModel
    {
        std::string id;          // stable settings value, e.g. "qwen3-1.7b-q8_0"
        std::string displayName; // "Qwen3 1.7B"
        std::string quantization;
        std::string fileName; // name on disk, .gguf
        std::string repository;
        std::string revision; // immutable commit of the repository
        std::string license;
        LocalArtifact artifact;
        LocalPromptFormat format = LocalPromptFormat::Qwen3NoThink;
        /// Context requested by GitFlux: a full 3,072 token pack, the request around it and 256 answer tokens.
        std::size_t contextTokens = 4608;
        /// Peak memory measured with that context (task 7.4a), shown before the download.
        std::uint64_t peakMemoryBytes = 0;
        /// GPU memory measured with the context of a digest (task 7.9); 0 when not measured.
        std::uint64_t gpuMemoryBytes = 0;
        bool recommended = false;
        /// Measured to find invented statements in "Check the draft" (task 7b.1,
        /// docs/performance/phase7-review.md). Without it the review still runs, with a warning.
        bool checksDrafts = false;
        /// Measured to find independent groups in "Assess two commits" (task 7b.4,
        /// docs/performance/phase7-split.md). Without it the assessment still runs, with a warning.
        bool assessesSplits = false;
        /// Measured good enough to recommend with a GPU that has its memory, too slow on the processor (task 7.9).
        bool recommendedWithGpu = false;
    };

    enum class LocalInstallErrorKind
    {
        Unavailable,    // nothing published for this platform
        InvalidCatalog, // a catalog entry that GitFlux refuses to use
        NotEnoughSpace,
        Network,
        TooLarge,          // more bytes than the catalog declares
        ChecksumMismatch,  // size or SHA-256 differ: the file is deleted
        UnsafeArchive,     // path traversal, links, nested folders
        Io,
        Cancelled
    };

    struct LocalInstallError
    {
        LocalInstallErrorKind kind = LocalInstallErrorKind::Io;
        std::string message; // short English detail, never a path of the user
    };
} // namespace gf::ai::bo
