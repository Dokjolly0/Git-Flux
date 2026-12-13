#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/modules/settings/bo/setting_key.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace gf::plugins::bl
{
    namespace
    {
        namespace keys = settings::bo::keys;

        constexpr std::string_view kFieldEnabled = "enabled";
        constexpr std::string_view kFieldBinaryMode = "binary_mode";
        constexpr std::string_view kFieldCustomPath = "custom_path";
        constexpr std::string_view kFieldManagedVersion = "managed_version";
        constexpr std::string_view kFieldManagedPath = "managed_path";
        constexpr std::string_view kOptionSubPrefix = "opt.";

        [[nodiscard]] bo::PluginError toStorageError(const settings::ports::SettingsStoreError& err)
        {
            return bo::PluginError{
                .code = bo::PluginErrorCode::StorageError,
                .message = err.message
            };
        }

        [[nodiscard]] bool parseBool(const std::string_view value, const bool fallback) noexcept
        {
            if (value == "true" || value == "1") return true;
            if (value == "false" || value == "0") return false;
            return fallback;
        }
    } // namespace

    std::string PluginSettingsCodec::makeKey(const std::string_view pluginId, const std::string_view field)
    {
        std::string key;
        key.reserve(keys::kPluginPrefix.size() + pluginId.size() + 1 + field.size());
        key.append(keys::kPluginPrefix);
        key.append(pluginId);
        key.push_back('.');
        key.append(field);
        return key;
    }

    std::string PluginSettingsCodec::makeOptionKey(const std::string_view pluginId, const std::string_view optionName)
    {
        std::string key;
        key.reserve(keys::kPluginPrefix.size() + pluginId.size() + 1 + kOptionSubPrefix.size() + optionName.size());
        key.append(keys::kPluginPrefix);
        key.append(pluginId);
        key.push_back('.');
        key.append(kOptionSubPrefix);
        key.append(optionName);
        return key;
    }

    bool PluginSettingsCodec::isValidIdentifier(const std::string_view id) noexcept
    {
        if (id.empty() || id.size() > 64)
        {
            return false;
        }
        return std::ranges::all_of(id, [](const unsigned char ch) noexcept
        {
            return std::isalnum(ch) != 0 || ch == '_' || ch == '-';
        });
    }

    std::expected<bo::PluginUserConfig, bo::PluginError>
    PluginSettingsCodec::loadConfig(settings::ports::ISettingsStore& store,
                                    const std::string_view pluginId,
                                    const bo::BinaryResolutionMode defaultBinaryMode)
    {
        if (!isValidIdentifier(pluginId))
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Invalid plugin identifier."
            });
        }

        auto allEntries = store.getAll();
        if (!allEntries)
        {
            return std::unexpected(toStorageError(allEntries.error()));
        }

        bo::PluginUserConfig cfg;
        cfg.binaryMode = defaultBinaryMode;

        const std::string pluginPrefix = makeKey(pluginId, "");
        for (const auto& [key, value] : *allEntries)
        {
            if (!key.starts_with(pluginPrefix))
            {
                continue;
            }
            const std::string_view field(key.data() + pluginPrefix.size(), key.size() - pluginPrefix.size());
            if (field == kFieldEnabled)
            {
                cfg.enabled = parseBool(value, false);
            }
            else if (field == kFieldBinaryMode)
            {
                if (const auto parsed = bo::parseBinaryResolutionMode(value))
                {
                    cfg.binaryMode = *parsed;
                }
            }
            else if (field == kFieldCustomPath)
            {
                cfg.customBinaryPath = value;
            }
            else if (field == kFieldManagedVersion)
            {
                cfg.managedVersion = value;
            }
            else if (field == kFieldManagedPath)
            {
                cfg.managedBinaryPath = value;
            }
            else if (field.starts_with(kOptionSubPrefix))
            {
                const std::string_view optName = field.substr(kOptionSubPrefix.size());
                if (isValidIdentifier(optName))
                {
                    cfg.options[std::string(optName)] = value;
                }
            }
        }

        return cfg;
    }

    std::expected<void, bo::PluginError>
    PluginSettingsCodec::saveEnabled(settings::ports::ISettingsStore& store,
                                     const std::string_view pluginId,
                                     const bool enabled)
    {
        if (!isValidIdentifier(pluginId))
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument, "Invalid plugin identifier."});
        }
        auto res = store.set(makeKey(pluginId, kFieldEnabled), enabled ? "true" : "false");
        if (!res) return std::unexpected(toStorageError(res.error()));
        return {};
    }

    std::expected<void, bo::PluginError>
    PluginSettingsCodec::saveBinaryMode(settings::ports::ISettingsStore& store,
                                        const std::string_view pluginId,
                                        const bo::BinaryResolutionMode mode)
    {
        if (!isValidIdentifier(pluginId))
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument, "Invalid plugin identifier."});
        }
        auto res = store.set(makeKey(pluginId, kFieldBinaryMode), bo::toCode(mode));
        if (!res) return std::unexpected(toStorageError(res.error()));
        return {};
    }

    std::expected<void, bo::PluginError>
    PluginSettingsCodec::saveCustomBinaryPath(settings::ports::ISettingsStore& store,
                                              const std::string_view pluginId,
                                              const std::string_view utf8Path)
    {
        if (!isValidIdentifier(pluginId))
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument, "Invalid plugin identifier."});
        }
        const std::string_view trimmed = core::trim(utf8Path);
        if (trimmed.empty())
        {
            auto res = store.remove(makeKey(pluginId, kFieldCustomPath));
            if (!res) return std::unexpected(toStorageError(res.error()));
            return {};
        }
        auto res = store.set(makeKey(pluginId, kFieldCustomPath), trimmed);
        if (!res) return std::unexpected(toStorageError(res.error()));
        return {};
    }

    std::expected<void, bo::PluginError>
    PluginSettingsCodec::saveManagedInstall(settings::ports::ISettingsStore& store,
                                            const std::string_view pluginId,
                                            const std::string_view version,
                                            const std::string_view utf8BinaryPath)
    {
        if (!isValidIdentifier(pluginId))
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument, "Invalid plugin identifier."});
        }
        if (auto res = store.set(makeKey(pluginId, kFieldManagedVersion), version); !res)
        {
            return std::unexpected(toStorageError(res.error()));
        }
        if (auto res = store.set(makeKey(pluginId, kFieldManagedPath), utf8BinaryPath); !res)
        {
            return std::unexpected(toStorageError(res.error()));
        }
        return {};
    }

    std::expected<void, bo::PluginError>
    PluginSettingsCodec::clearManagedInstall(settings::ports::ISettingsStore& store, const std::string_view pluginId)
    {
        if (!isValidIdentifier(pluginId))
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument, "Invalid plugin identifier."});
        }
        if (auto res = store.remove(makeKey(pluginId, kFieldManagedVersion)); !res)
        {
            return std::unexpected(toStorageError(res.error()));
        }
        if (auto res = store.remove(makeKey(pluginId, kFieldManagedPath)); !res)
        {
            return std::unexpected(toStorageError(res.error()));
        }
        return {};
    }

    std::expected<void, bo::PluginError>
    PluginSettingsCodec::saveOption(settings::ports::ISettingsStore& store,
                                    const std::string_view pluginId,
                                    const std::string_view optionName,
                                    const std::string_view value)
    {
        if (!isValidIdentifier(pluginId) || !isValidIdentifier(optionName))
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument, "Invalid plugin option key."});
        }
        auto res = store.set(makeOptionKey(pluginId, optionName), value);
        if (!res) return std::unexpected(toStorageError(res.error()));
        return {};
    }

    std::vector<std::string> PluginSettingsCodec::parseExcludePatterns(const std::string_view rawList)
    {
        std::vector<std::string> patterns;
        std::size_t pos = 0;
        while (pos <= rawList.size())
        {
            std::size_t next = rawList.find_first_of(",;\r\n", pos);
            if (next == std::string_view::npos)
            {
                next = rawList.size();
            }
            const std::string item(core::trim(rawList.substr(pos, next - pos)));
            if (!item.empty() && item.find('\0') == std::string::npos)
            {
                if (std::ranges::find(patterns, item) == patterns.end())
                {
                    patterns.push_back(item);
                }
            }
            if (next == rawList.size()) break;
            pos = next + 1;
        }
        return patterns;
    }

    std::string PluginSettingsCodec::formatExcludePatterns(const std::vector<std::string>& patterns)
    {
        std::string out;
        for (std::size_t i = 0; i < patterns.size(); ++i)
        {
            if (i > 0) out.append(", ");
            out.append(patterns[i]);
        }
        return out;
    }

    bo::CodeStatsOptions PluginSettingsCodec::extractCodeStatsOptions(const bo::PluginUserConfig& config)
    {
        bo::CodeStatsOptions opts;
        if (const auto it = config.options.find(option_keys::kTokeiExcludePatterns); it != config.options.end())
        {
            opts.excludePatterns = parseExcludePatterns(it->second);
        }
        if (const auto it = config.options.find(option_keys::kTokeiIncludeHidden); it != config.options.end())
        {
            opts.includeHidden = parseBool(it->second, false);
        }
        if (const auto it = config.options.find(option_keys::kTokeiSortBy); it != config.options.end())
        {
            if (const auto parsed = bo::parseCodeStatsSortBy(it->second))
            {
                opts.sortBy = *parsed;
            }
        }
        return opts;
    }

    bo::SecretScanOptions PluginSettingsCodec::extractSecretScanOptions(const bo::PluginUserConfig& config)
    {
        bo::SecretScanOptions opts;
        if (const auto it = config.options.find(option_keys::kGitleaksDefaultScope); it != config.options.end())
        {
            if (const auto parsed = bo::parseSecretScanScope(it->second))
            {
                opts.scope = *parsed;
            }
        }
        if (const auto it = config.options.find(option_keys::kGitleaksRedactSecrets); it != config.options.end())
        {
            opts.redactSecrets = parseBool(it->second, true);
        }
        return opts;
    }

    bo::ChangelogOptions PluginSettingsCodec::extractChangelogOptions(const bo::PluginUserConfig& config)
    {
        bo::ChangelogOptions opts;
        if (const auto it = config.options.find(option_keys::kGitCliffDefaultScope); it != config.options.end())
        {
            if (const auto parsed = bo::parseChangelogScope(it->second))
            {
                opts.scope = *parsed;
            }
        }
        if (const auto it = config.options.find(option_keys::kGitCliffStripHeader); it != config.options.end())
        {
            opts.stripHeader = parseBool(it->second, false);
        }
        return opts;
    }

    bo::CodeSearchOptions PluginSettingsCodec::extractCodeSearchOptions(const bo::PluginUserConfig& config)
    {
        bo::CodeSearchOptions opts;
        if (const auto it = config.options.find(option_keys::kRipgrepIncludeHidden); it != config.options.end())
        {
            opts.includeHidden = parseBool(it->second, false);
        }
        if (const auto it = config.options.find(option_keys::kRipgrepDefaultGlobs); it != config.options.end())
        {
            opts.globFilters = parseExcludePatterns(it->second);
        }
        if (const auto it = config.options.find(option_keys::kRipgrepMaxResults); it != config.options.end())
        {
            std::size_t val = 0;
            const auto [ptr, ec] = std::from_chars(it->second.data(), it->second.data() + it->second.size(), val);
            if (ec == std::errc{} && ptr == it->second.data() + it->second.size())
            {
                opts.maxResults = std::clamp<std::size_t>(val, 50, 5000);
            }
        }
        return opts;
    }

    bo::HistoryRewriteOptions PluginSettingsCodec::extractHistoryRewriteOptions(const bo::PluginUserConfig& config)
    {
        bo::HistoryRewriteOptions opts;
        if (const auto it = config.options.find(option_keys::kFilterRepoBackupDirectory); it != config.options.end())
        {
            opts.backupDirectory = std::string(core::trim(it->second));
        }
        if (const auto it = config.options.find(option_keys::kFilterRepoKeepBackups); it != config.options.end())
        {
            int value = 0;
            const auto text = core::trim(it->second);
            const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec == std::errc{} && ptr == text.data() + text.size() && value >= 0 && value <= 100)
            {
                opts.keepBackups = value;
            }
        }
        return opts;
    }
} // namespace gf::plugins::bl
