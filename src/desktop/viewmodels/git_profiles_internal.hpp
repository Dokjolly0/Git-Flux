#pragma once

#include "desktop/viewmodels/git_profiles_viewmodel.hpp"
#include "core/shared/env_var.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>

namespace gf::desktop::viewmodels::detail
{
    [[nodiscard]] inline bool equalsIgnoreCase(const std::string& a, const std::string& b)
    {
        return std::ranges::equal(a, b, [](unsigned char x, unsigned char y)
        {
            return std::tolower(x) == std::tolower(y);
        });
    }

    // True when `host` names the server of a detected ~/.ssh/config profile, either by its
    // HostName or by its Host alias ("Host git.example.dev" + "HostName 192.168.1.10").
    [[nodiscard]] inline bool isSameServer(const std::string& host,
                                           const core::git::bo::GitProviderProfile& detected)
    {
        return equalsIgnoreCase(host, detected.host) ||
               (!detected.sshHostAlias.empty() && equalsIgnoreCase(host, detected.sshHostAlias));
    }

    // Provider token from the environment (GITHUB_TOKEN...), used when none is stored.
    [[nodiscard]] inline std::optional<std::string> environmentToken(const core::git::bo::GitProviderType type)
    {
        std::optional<std::string> token;
        switch (type)
        {
        case core::git::bo::GitProviderType::GitHub:
            token = gf::core::getEnvVar("GITHUB_TOKEN");
            if (!token) token = gf::core::getEnvVar("GH_TOKEN");
            break;
        case core::git::bo::GitProviderType::GitLab:
            token = gf::core::getEnvVar("GITLAB_TOKEN");
            break;
        case core::git::bo::GitProviderType::Bitbucket:
            token = gf::core::getEnvVar("BITBUCKET_TOKEN");
            if (!token) token = gf::core::getEnvVar("BITBUCKET_APP_PASSWORD");
            break;
        case core::git::bo::GitProviderType::Custom:
            break;
        }
        if (token && token->empty()) token.reset();
        return token;
    }
} // namespace gf::desktop::viewmodels::detail
