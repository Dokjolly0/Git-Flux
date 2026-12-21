#pragma once

#include "core/modules/git/bo/git_provider_profile.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace gf::desktop
{
    /// Stored form of a CryptoVault secret in app_settings: "v1:<ciphertext>:<salt>:<iv>:<tag>", all hex.
    [[nodiscard]] inline std::string encodeAiSecret(const core::git::bo::EncryptedSecret& secret)
    {
        return "v1:" + secret.ciphertextHex + ":" + secret.saltHex + ":" + secret.ivHex + ":" + secret.tagHex;
    }

    [[nodiscard]] inline std::optional<core::git::bo::EncryptedSecret> decodeAiSecret(std::string_view text)
    {
        if (!text.starts_with("v1:")) return std::nullopt;
        text.remove_prefix(3);
        std::string parts[4];
        for (int i = 0; i < 4; ++i)
        {
            const auto colon = text.find(':');
            if ((colon == std::string_view::npos) != (i == 3)) return std::nullopt;
            parts[i] = std::string(text.substr(0, colon));
            if (parts[i].empty()) return std::nullopt;
            text = colon == std::string_view::npos ? std::string_view() : text.substr(colon + 1);
        }
        return core::git::bo::EncryptedSecret{parts[0], parts[1], parts[2], parts[3]};
    }
} // namespace gf::desktop
