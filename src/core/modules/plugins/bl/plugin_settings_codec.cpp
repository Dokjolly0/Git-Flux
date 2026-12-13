#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"
#include "core/modules/settings/bo/setting_key.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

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

    std::string PluginSettingsCodec::normalizeRepositoryKey(const std::filesystem::path& repositoryPath)
    {
        std::error_code ec;
        std::filesystem::path normalized = std::filesystem::weakly_canonical(repositoryPath, ec);
        if (ec || normalized.empty()) normalized = repositoryPath.lexically_normal();

        std::string key = core::pathToUtf8(normalized);
        std::ranges::replace(key, '\\', '/');
        while (key.size() > 1 && key.back() == '/') key.pop_back();
#ifdef _WIN32
        std::ranges::transform(key, key.begin(), [](const unsigned char ch) noexcept
        {
            return static_cast<char>(std::tolower(ch));
        });
#endif
        return key;
    }

    std::string PluginSettingsCodec::encodeRepositoryCodeStatsSettings(const RepositoryCodeStatsSettingsMap& map)
    {
        std::string out = "{";
        bool first = true;
        for (const auto& [key, settings] : map)
        {
            if (key.empty() || settings.isDefault()) continue;
            if (!first) out.push_back(',');
            first = false;
            detail::appendJsonString(out, key);
            out.append(":{\"exclude\":[");
            for (std::size_t i = 0; i < settings.excludePatterns.size(); ++i)
            {
                if (i > 0) out.push_back(',');
                detail::appendJsonString(out, settings.excludePatterns[i]);
            }
            out.append("],\"ignoreFiles\":");
            out.append(settings.respectIgnoreFiles ? "true" : "false");
            out.append(",\"vcsIgnore\":");
            out.append(settings.respectVcsIgnore ? "true" : "false");
            out.push_back('}');
        }
        out.push_back('}');
        return out;
    }

    std::expected<RepositoryCodeStatsSettingsMap, bo::PluginError>
    PluginSettingsCodec::decodeRepositoryCodeStatsSettings(const std::string_view json)
    {
        using detail::PluginJsonReader;
        RepositoryCodeStatsSettingsMap map;
        PluginJsonReader reader(json);
        reader.skipWhitespace();
        if (reader.eof()) return map;

        const auto readBool = [&reader]() -> std::expected<bool, bo::PluginError>
        {
            reader.skipWhitespace();
            const char c = reader.peek();
            if (c != 't' && c != 'f') return PluginJsonReader::fail("Expected JSON boolean.");
            if (auto skipped = reader.skipValue(1); !skipped) return std::unexpected(skipped.error());
            return c == 't';
        };

        const auto readEntry = [&](bo::RepositoryCodeStatsSettings& settings) -> std::expected<void, bo::PluginError>
        {
            if (!reader.consume('{')) return PluginJsonReader::fail("Expected JSON object of repository settings.");
            if (reader.consume('}')) return {};
            while (true)
            {
                auto field = reader.parseString();
                if (!field) return std::unexpected(field.error());
                if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in repository settings.");
                if (*field == "exclude")
                {
                    if (!reader.consume('[')) return PluginJsonReader::fail("Expected JSON array of patterns.");
                    if (!reader.consume(']'))
                    {
                        while (true)
                        {
                            auto pattern = reader.parseString();
                            if (!pattern) return std::unexpected(pattern.error());
                            const std::string_view trimmed = core::trim(*pattern);
                            if (!trimmed.empty()
                                && std::ranges::find(settings.excludePatterns, trimmed) == settings.excludePatterns.end())
                            {
                                settings.excludePatterns.emplace_back(trimmed);
                            }
                            if (reader.consume(',')) continue;
                            if (reader.consume(']')) break;
                            return PluginJsonReader::fail("Expected ',' or ']' in patterns.");
                        }
                    }
                }
                else if (*field == "ignoreFiles" || *field == "vcsIgnore")
                {
                    auto flag = readBool();
                    if (!flag) return std::unexpected(flag.error());
                    (*field == "ignoreFiles" ? settings.respectIgnoreFiles : settings.respectVcsIgnore) = *flag;
                }
                else if (auto skipped = reader.skipValue(1); !skipped)
                {
                    return std::unexpected(skipped.error());
                }
                if (reader.consume(',')) continue;
                if (reader.consume('}')) return {};
                return PluginJsonReader::fail("Expected ',' or '}' in repository settings.");
            }
        };

        if (!reader.consume('{')) return PluginJsonReader::fail("Expected JSON object of repository settings.");
        if (reader.consume('}')) return map;
        while (true)
        {
            auto key = reader.parseString();
            if (!key) return std::unexpected(key.error());
            if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in repository settings.");
            bo::RepositoryCodeStatsSettings settings;
            if (auto read = readEntry(settings); !read) return std::unexpected(read.error());
            if (!key->empty() && !settings.isDefault()) map[std::move(*key)] = std::move(settings);
            if (reader.consume(',')) continue;
            if (reader.consume('}')) break;
            return PluginJsonReader::fail("Expected ',' or '}' in repository settings.");
        }
        reader.skipWhitespace();
        if (!reader.eof()) return PluginJsonReader::fail("Unexpected trailing characters after repository settings.");
        return map;
    }

    bo::RepositoryCodeStatsSettings
    PluginSettingsCodec::extractRepositoryCodeStatsSettings(const bo::PluginUserConfig& config,
                                                            const std::filesystem::path& repositoryPath)
    {
        const auto it = config.options.find(option_keys::kTokeiRepositorySettings);
        if (it == config.options.end()) return {};
        const auto map = decodeRepositoryCodeStatsSettings(it->second);
        if (!map) return {};
        const auto entry = map->find(normalizeRepositoryKey(repositoryPath));
        return entry != map->end() ? entry->second : bo::RepositoryCodeStatsSettings{};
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
