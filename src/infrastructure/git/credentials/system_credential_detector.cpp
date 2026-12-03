#include "infrastructure/git/credentials/system_credential_detector.hpp"
#include "core/shared/utf8_path.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/string_utils.hpp"

#include <fstream>
#include <sstream>
#include <algorithm>
#include <array>
#include <string_view>

namespace gf::infra::git::credentials
{
    namespace
    {
        std::string trim(const std::string_view str)
        {
            return std::string(core::trim(str));
        }

        std::string toLower(const std::string_view str)
        {
            return core::toLowerAscii(str);
        }

        std::filesystem::path getSystemHomeDir()
        {
            return core::getUserHomeDir().value_or(std::filesystem::current_path());
        }

        struct SshHostBlock
        {
            // Concrete aliases of the current "Host" block (patterns like "*" or "!foo" are dropped).
            std::vector<std::string> aliases;
            std::string hostName;
            std::string identityFile;
            std::string user;
            int port = 0; // 0 = not set (ssh default 22)

            void reset()
            {
                aliases.clear();
                hostName.clear();
                identityFile.clear();
                user.clear();
                port = 0;
            }
        };

        [[nodiscard]] bool looksLikeGitHostName(const std::string& lowerName)
        {
            if (lowerName.empty())
            {
                return false;
            }
            constexpr std::array<std::string_view, 6> kForgeNames = {
                "github", "gitlab", "bitbucket", "gitea", "forgejo", "codeberg"
            };
            for (const auto forge : kForgeNames)
            {
                if (lowerName.find(forge) != std::string::npos)
                {
                    return true;
                }
            }
            return lowerName.starts_with("git.") || lowerName.find(".git.") != std::string::npos;
        }

        void normalizeSshKeyEqualsLine(std::string& line)
        {
            // ssh_config also accepts "Key=Value" and "Key = Value"
            if (const auto eq = line.find('='); eq != std::string::npos)
            {
                if (const auto firstSpace = line.find_first_of(" \t");
                    firstSpace == std::string::npos || eq < firstSpace ||
                    line.find_first_not_of(" \t", firstSpace) == eq)
                {
                    line[eq] = ' ';
                }
            }
        }

        [[nodiscard]] bool isGitSshBlock(const SshHostBlock& block)
        {
            if (toLower(block.user) == "git" ||
                looksLikeGitHostName(toLower(block.hostName)) ||
                toLower(block.identityFile).find("git") != std::string::npos)
            {
                return true;
            }
            for (const auto& alias : block.aliases)
            {
                if (looksLikeGitHostName(toLower(alias)))
                {
                    return true;
                }
            }
            return false;
        }

        void applySshBlockSettings(core::git::bo::GitProviderProfile& profile,
                                   const SshHostBlock& block,
                                   const std::filesystem::path& keyPath,
                                   const bool keyExists)
        {
            if (keyExists)
            {
                profile.hasSshKey = true;
                profile.sshKeyPath = core::pathToUtf8(keyPath);
                profile.preferredProtocol = "ssh";
            }
            // First block wins (ssh itself applies the first match), so don't override.
            if (profile.sshHostAlias.empty())
            {
                profile.sshHostAlias = block.aliases.front();
                profile.sshPort = block.port;
            }
        }
    } // namespace

    SystemCredentialDetector::SystemCredentialDetector(std::filesystem::path homeDir)
        : m_homeDir(homeDir.empty() ? getSystemHomeDir() : std::move(homeDir))
    {
    }

    std::filesystem::path SystemCredentialDetector::expandTilde(const std::string& path) const
    {
        if (path.starts_with("~/") || path.starts_with("~\\"))
        {
            return m_homeDir / path.substr(2);
        }
        if (path == "~")
        {
            return m_homeDir;
        }
        return {path};
    }

    std::string SystemCredentialDetector::detectGlobalGitUserName() const
    {
        std::string name;

        // Check ~/.gitconfig
        const auto gitConfigPath = m_homeDir / ".gitconfig";
        if (std::error_code ec; std::filesystem::exists(gitConfigPath, ec))
        {
            std::ifstream file(gitConfigPath);
            std::string line;
            bool inUserSection = false;

            while (std::getline(file, line))
            {
                line = trim(line);
                if (line.starts_with('[') && line.ends_with(']'))
                {
                    inUserSection = line == "[user]";
                    continue;
                }
                if (inUserSection && line.starts_with("name"))
                {
                    if (const auto eq = line.find('='); eq != std::string::npos)
                    {
                        name = trim(line.substr(eq + 1));
                    }
                }
            }
        }

        return name;
    }

    void SystemCredentialDetector::parseSshConfig(std::vector<core::git::bo::GitProviderProfile>& profiles) const
    {
        const auto sshConfigPath = m_homeDir / ".ssh" / "config";
        std::error_code ec;
        if (!std::filesystem::exists(sshConfigPath, ec))
        {
            return;
        }

        std::ifstream file(sshConfigPath);
        std::string line;
        SshHostBlock block;

        auto finalizeBlock = [&]
        {
            if (block.aliases.empty() || !isGitSshBlock(block))
            {
                return;
            }

            const auto& primaryAlias = block.aliases.front();
            const auto hostToUse = !block.hostName.empty() ? block.hostName : primaryAlias;
            const auto keyPath = expandTilde(block.identityFile);
            const bool keyExists = !block.identityFile.empty() && std::filesystem::exists(keyPath, ec);

            const auto it = std::ranges::find_if(profiles, [&](const auto& p)
            {
                return p.host == hostToUse || std::ranges::find(block.aliases, p.host) != block.aliases.end();
            });

            if (it != profiles.end())
            {
                applySshBlockSettings(*it, block, keyPath, keyExists);
                return;
            }

            core::git::bo::GitProviderProfile custom;
            custom.id = "custom_" + primaryAlias;
            custom.providerType = core::git::bo::GitProviderType::Custom;
            custom.displayName = primaryAlias;
            custom.host = hostToUse;
            custom.username = block.user;
            custom.preferredProtocol = "ssh";
            // The SSH port never applies to the web API: always https://<host>
            custom.customApiUrl = "https://" + hostToUse;
            applySshBlockSettings(custom, block, keyPath, keyExists);
            profiles.push_back(custom);
        };

        while (std::getline(file, line))
        {
            line = trim(line);
            if (line.empty() || line.starts_with('#'))
            {
                continue;
            }

            normalizeSshKeyEqualsLine(line);
            std::istringstream iss(line);
            std::string key;
            iss >> key;
            key = toLower(key);

            if (key == "host")
            {
                finalizeBlock();
                block.reset();

                // "Host a b c": every non-pattern token is an alias of the same block
                std::string alias;
                while (iss >> alias)
                {
                    if (alias.find_first_of("*?!") == std::string::npos)
                    {
                        block.aliases.push_back(alias);
                    }
                }
            }
            else if (key == "match")
            {
                // A Match block isn't tied to a concrete host name: ignore its settings.
                finalizeBlock();
                block.reset();
            }
            else if (block.hostName.empty() && key == "hostname")
            {
                iss >> block.hostName;
            }
            else if (block.identityFile.empty() && key == "identityfile")
            {
                std::string path;
                iss >> path;
                if (path.size() >= 2 && path.front() == '"' && path.back() == '"')
                {
                    path = path.substr(1, path.size() - 2);
                }
                block.identityFile = path;
            }
            else if (block.user.empty() && key == "user")
            {
                iss >> block.user;
            }
            else if (block.port == 0 && key == "port")
            {
                if (int port = 0; iss >> port && port > 0 && port <= 65535)
                {
                    block.port = port;
                }
            }
        }
        finalizeBlock();
    }

    void SystemCredentialDetector::checkDefaultSshKeys(std::vector<core::git::bo::GitProviderProfile>& profiles) const
    {
        const auto sshDir = m_homeDir / ".ssh";
        std::error_code ec;
        if (!std::filesystem::exists(sshDir, ec))
        {
            return;
        }

        auto checkProfileKey = [&](const std::string& profileId, const std::vector<std::string>& keyNames)
        {
            const auto it = std::ranges::find_if(profiles, [&](const auto& p)
            {
                return p.id == profileId;
            });
            if (it == profiles.end() || it->hasSshKey) return;

            for (const auto& name : keyNames)
            {
                if (const auto path = sshDir / name; std::filesystem::exists(path, ec))
                {
                    it->hasSshKey = true;
                    it->sshKeyPath = core::pathToUtf8(path);
                    it->preferredProtocol = "ssh";
                    break;
                }
            }
        };

        checkProfileKey("github", {"id_ed25519_github", "id_rsa_github", "id_ed25519", "id_rsa"});
        checkProfileKey("bitbucket", {"id_ed25519_bitbucket", "id_rsa_bitbucket", "id_ed25519", "id_rsa"});
        checkProfileKey("gitlab", {"id_ed25519_gitlab", "id_rsa_gitlab", "id_ed25519", "id_rsa"});
    }

    void SystemCredentialDetector::checkEnvironmentTokens(
        std::vector<core::git::bo::GitProviderProfile>& profiles)
    {
        auto setEnvToken = [&](const std::string& profileId, const char* envVar)
        {
            if (const auto val = core::getEnvVar(envVar); val && !val->empty())
            {
                const auto it = std::ranges::find_if(profiles, [&](const auto& p)
                {
                    return p.id == profileId;
                });
                if (it != profiles.end() && !it->hasToken)
                {
                    it->hasToken = true;
                    // If token exists, we mark hasToken so the UI knows it's configured
                }
            }
        };

        setEnvToken("github", "GITHUB_TOKEN");
        setEnvToken("github", "GH_TOKEN");
        setEnvToken("gitlab", "GITLAB_TOKEN");
        setEnvToken("bitbucket", "BITBUCKET_TOKEN");
        setEnvToken("bitbucket", "BITBUCKET_APP_PASSWORD");
    }

    std::vector<core::git::bo::GitProviderProfile> SystemCredentialDetector::detectProfiles() const
    {
        std::vector<core::git::bo::GitProviderProfile> profiles;

        const std::string userName = detectGlobalGitUserName();

        // 1. Standard GitHub Profile
        {
            core::git::bo::GitProviderProfile p;
            p.id = "github";
            p.providerType = core::git::bo::GitProviderType::GitHub;
            p.displayName = "GitHub";
            p.host = "github.com";
            p.username = userName;
            p.preferredProtocol = "ssh";
            profiles.push_back(p);
        }

        // 2. Standard Bitbucket Profile
        {
            core::git::bo::GitProviderProfile p;
            p.id = "bitbucket";
            p.providerType = core::git::bo::GitProviderType::Bitbucket;
            p.displayName = "Bitbucket";
            p.host = "bitbucket.org";
            p.username = userName;
            p.preferredProtocol = "ssh";
            profiles.push_back(p);
        }

        // 3. Standard GitLab Profile
        {
            core::git::bo::GitProviderProfile p;
            p.id = "gitlab";
            p.providerType = core::git::bo::GitProviderType::GitLab;
            p.displayName = "GitLab";
            p.host = "gitlab.com";
            p.username = userName;
            p.preferredProtocol = "ssh";
            profiles.push_back(p);
        }

        // 4. Parse ~/.ssh/config for host-specific keys and custom git servers
        parseSshConfig(profiles);

        // 5. Check default SSH keys in ~/.ssh/
        checkDefaultSshKeys(profiles);

        // 6. Check environment tokens
        checkEnvironmentTokens(profiles);

        return profiles;
    }
} // namespace gf::infra::git::credentials
