#pragma once

#include "core/modules/git/bo/git_command.hpp"
#include "core/modules/git/bo/https_credential_models.hpp"

#include <string>
#include <string_view>

namespace gf::git::bl
{
    using HttpsCredential = bo::HttpsCredential;

    [[nodiscard]] inline bool isHttpRemoteUrl(const std::string_view url) noexcept
    {
        // Schemes are case-insensitive ("HTTPS://host" is a valid URL)
        const auto startsWithNoCase = [url](const std::string_view prefix)
        {
            if (url.size() < prefix.size()) return false;
            for (std::size_t i = 0; i < prefix.size(); ++i)
            {
                const char c = url[i];
                if ((c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c) != prefix[i]) return false;
            }
            return true;
        };
        return startsWithNoCase("https://") || startsWithNoCase("http://");
    }

    /// Makes `command` authenticate with `credential` without persisting or exposing it:
    ///  - `git -c credential.helper= -c credential.helper=!f...` (before the subcommand, so it is
    ///    NOT written to the repository's config) disables other helpers for this run and
    ///    installs a one-shot helper;
    ///  - the helper reads the values from environment variables of this git process only, so
    ///    the token never appears on the command line (visible to every user through `ps`);
    ///  - when `credential.host` is set, the helper answers only for that host (git passes
    ///    `host=name[:port]` on stdin), so `fetch --all` or a redirect never leaks the token. Host
    ///    names compare case-insensitively (GF_GIT_HOST is lower-cased here, the helper lower-cases
    ///    git's value) and with or without the port, IPv6 literals ("[::1]:8080") included;
    ///  - values are written with `printf '%s\n'`, not `echo` (which mangles "-n", "-e" or
    ///    backslashes in some shells).
    inline void applyHttpsCredential(bo::GitCommand& command, const HttpsCredential& credential)
    {
        static constexpr std::string_view kHelper =
            "credential.helper=!f() { test \"$1\" = get || exit 0; h=; "
            "while IFS= read -r l; do test -n \"$l\" || break; "
            "case \"$l\" in host=*) h=\"${l#host=}\";; esac; done; "
            "if test -n \"$GF_GIT_HOST\"; then "
            "h=$(printf '%s' \"$h\" | tr 'A-Z' 'a-z'); "
            "hb=\"$h\"; "
            "case \"$hb\" in "
            "\\[*\\]:*) hb=\"${hb%]:*}\"; hb=\"${hb#\\[}\";; "
            "\\[*\\]) hb=\"${hb#\\[}\"; hb=\"${hb%\\]}\";; "
            "*:*:*) ;; "
            "*:*) hb=\"${hb%:*}\";; "
            "esac; "
            "test \"$h\" = \"$GF_GIT_HOST\" || test \"$hb\" = \"$GF_GIT_HOST\" || exit 0; fi; "
            "printf '%s\\n' \"username=${GF_GIT_USERNAME}\" \"password=${GF_GIT_PASSWORD}\"; }; f";
        std::string host = credential.host;
        for (auto& c : host)
        {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        // Normalize bracketed IPv6 literals ("[::1]" -> "::1") so both extractRemoteHost() and manual
        // bracketed inputs match Git's stdin ("host=[::1]:8443" or "host=[::1]").
        if (host.size() >= 2 && host.front() == '[' && host.back() == ']')
        {
            host = host.substr(1, host.size() - 2);
        }
        command.args.insert(command.args.begin(), {
                                "-c", "credential.helper=",
                                "-c", std::string(kHelper),
                            });
        command.extraEnvironment.emplace_back("GF_GIT_USERNAME", credential.username);
        command.extraEnvironment.emplace_back("GF_GIT_PASSWORD", credential.password);
        command.extraEnvironment.emplace_back("GF_GIT_HOST", std::move(host));
    }

    /// Runs `loader` (if any) and applies the credential it returns.
    inline void applyHttpsCredential(bo::GitCommand& command, const bo::HttpsCredentialLoader& loader)
    {
        if (!loader) return;
        if (const auto credential = loader(); credential && !credential->password.empty())
        {
            applyHttpsCredential(command, *credential);
        }
    }
} // namespace gf::git::bl
