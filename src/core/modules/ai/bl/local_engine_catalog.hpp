#pragma once

#include "core/modules/ai/bo/local_engine_catalog.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// The managed local engine's catalog, compiled into GitFlux (task 7.5b): which worker and which weights this
    /// version accepts, from where, with which size and digest. Changing an entry means a new GitFlux release.
    class LocalEngineCatalog
    {
    public:
        [[nodiscard]] static const bo::LocalWorkerRelease& worker();
        [[nodiscard]] static const std::vector<bo::LocalModel>& models();
        [[nodiscard]] static std::optional<bo::LocalModel> findModel(std::string_view id);
        /// The model proposed first: the one chosen in task 7.4a.
        [[nodiscard]] static const bo::LocalModel& recommendedModel();
        [[nodiscard]] static std::optional<bo::LocalWorkerPackage> workerFor(plugins::bo::PlatformTarget platform);

        /// HTTPS on port 443 to an official host: GitHub releases for the worker, Hugging Face (and its *.hf.co
        /// CDN, where downloads redirect) for weights. Hosts are compared in lowercase; userinfo is refused.
        [[nodiscard]] static bool isAllowedWorkerUrl(std::string_view url);
        [[nodiscard]] static bool isAllowedModelUrl(std::string_view url);

        /// Size above zero, 64 lowercase hex digits, allowed URL.
        [[nodiscard]] static bool isValid(const bo::LocalWorkerPackage& package);
        /// isWellFormed and an allowed URL.
        [[nodiscard]] static bool isValid(const bo::LocalModel& model);
        /// Everything but the URL's host, which the installer checks at each redirect: file name of letters,
        /// digits, '.', '-', '_' ending in .gguf; revision of 40 hex digits; id of lowercase letters, digits,
        /// '.', '-', '_'; size above zero; SHA-256 of 64 lowercase hex digits.
        [[nodiscard]] static bool isWellFormed(const bo::LocalModel& model);
    };
} // namespace gf::ai::bl
