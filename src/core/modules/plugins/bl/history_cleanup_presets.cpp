#include "core/modules/plugins/bl/history_cleanup_presets.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <utility>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr std::array<std::string_view, 20> kFileTypes{
            "python", "dotnet", "javascript", "web", "java", "cpp", "rust", "go", "swift", "ruby",
            "php", "shell", "config", "docs", "images", "media", "archives", "compiled", "fonts", "other",
        };

        struct ExtensionType
        {
            std::string_view extension;
            std::string_view type;
        };

        // Sorted by extension (binary search).
        constexpr std::array kExtensions = std::to_array<ExtensionType>({
            {"7z", "archives"}, {"a", "compiled"}, {"aac", "media"}, {"avi", "media"}, {"bash", "shell"},
            {"bat", "shell"}, {"bin", "compiled"}, {"bmp", "images"}, {"bz2", "archives"}, {"c", "cpp"},
            {"cc", "cpp"}, {"cfg", "config"}, {"cjs", "javascript"}, {"class", "compiled"}, {"cmake", "cpp"},
            {"cmd", "shell"}, {"conf", "config"}, {"config", "config"}, {"cpp", "cpp"}, {"cs", "dotnet"},
            {"cshtml", "dotnet"}, {"csproj", "dotnet"}, {"css", "web"}, {"csv", "config"}, {"cxx", "cpp"},
            {"dll", "compiled"}, {"doc", "docs"}, {"docx", "docs"}, {"dylib", "compiled"}, {"eot", "fonts"},
            {"exe", "compiled"}, {"exp", "compiled"}, {"flac", "media"}, {"fs", "dotnet"}, {"fsproj", "dotnet"},
            {"gif", "images"}, {"go", "go"}, {"gradle", "java"}, {"gz", "archives"}, {"h", "cpp"},
            {"hh", "cpp"}, {"hpp", "cpp"}, {"htm", "web"}, {"html", "web"}, {"hxx", "cpp"},
            {"ico", "images"}, {"ilk", "compiled"}, {"ini", "config"}, {"inl", "cpp"}, {"ipp", "cpp"},
            {"ipynb", "python"}, {"jar", "archives"}, {"java", "java"}, {"jpeg", "images"}, {"jpg", "images"},
            {"js", "javascript"}, {"json", "config"}, {"jsx", "javascript"}, {"kt", "java"}, {"kts", "java"},
            {"less", "web"}, {"lib", "compiled"}, {"m4a", "media"}, {"md", "docs"}, {"mjs", "javascript"},
            {"mkv", "media"}, {"mov", "media"}, {"mp3", "media"}, {"mp4", "media"}, {"nupkg", "archives"},
            {"o", "compiled"}, {"obj", "compiled"}, {"odt", "docs"}, {"ogg", "media"}, {"otf", "fonts"},
            {"pdb", "compiled"}, {"pdf", "docs"}, {"php", "php"}, {"pl", "shell"}, {"png", "images"},
            {"props", "dotnet"}, {"ps1", "shell"}, {"psd", "images"}, {"py", "python"}, {"pyc", "compiled"},
            {"pyd", "compiled"}, {"pyi", "python"}, {"pyo", "compiled"}, {"rar", "archives"}, {"razor", "dotnet"},
            {"rb", "ruby"}, {"resx", "dotnet"}, {"rs", "rust"}, {"rst", "docs"}, {"rtf", "docs"},
            {"sass", "web"}, {"scss", "web"}, {"sh", "shell"}, {"sln", "dotnet"}, {"so", "compiled"},
            {"sql", "config"}, {"svelte", "javascript"}, {"svg", "images"}, {"swift", "swift"}, {"tar", "archives"},
            {"targets", "dotnet"}, {"tex", "docs"}, {"tgz", "archives"}, {"tif", "images"}, {"tiff", "images"},
            {"toml", "config"}, {"ts", "javascript"}, {"tsv", "config"}, {"tsx", "javascript"}, {"ttf", "fonts"},
            {"txt", "docs"}, {"vb", "dotnet"}, {"vbproj", "dotnet"}, {"vue", "javascript"}, {"war", "archives"},
            {"wav", "media"}, {"webm", "media"}, {"webp", "images"}, {"whl", "archives"}, {"woff", "fonts"},
            {"woff2", "fonts"}, {"xaml", "dotnet"}, {"xml", "config"}, {"xz", "archives"}, {"yaml", "config"},
            {"yml", "config"}, {"zip", "archives"}, {"zsh", "shell"},
        });

        [[nodiscard]] std::string lower(const std::string_view text)
        {
            std::string out(text);
            for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        [[nodiscard]] bo::CleanupPreset preset(std::string id, std::string name, std::vector<std::string> types,
                                               std::initializer_list<std::pair<std::string_view, bool>> rules)
        {
            bo::CleanupPreset p{.id = std::move(id), .name = std::move(name), .fileTypes = std::move(types), .rules = {}, .builtIn = true};
            for (const auto& [pattern, review] : rules) p.rules.push_back({std::string(pattern), review});
            return p;
        }

        constexpr bool kReview = true;
        constexpr bool kSafe = false;

        void appendJsonString(std::string& out, const std::string_view text)
        {
            out.push_back('"');
            for (const char c : text)
            {
                switch (c)
                {
                case '"': out.append("\\\""); break;
                case '\\': out.append("\\\\"); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20u)
                    {
                        char buffer[8];
                        std::snprintf(buffer, sizeof buffer, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                        out.append(buffer);
                    }
                    else
                    {
                        out.push_back(c);
                    }
                }
            }
            out.push_back('"');
        }

        using detail::PluginJsonReader;

        /// `["a", "b"]`, calling `onItem` for each string.
        template <typename OnItem>
        [[nodiscard]] std::expected<void, bo::PluginError> readStringArray(PluginJsonReader& reader, OnItem&& onItem)
        {
            if (!reader.consume('[')) return PluginJsonReader::fail("Expected JSON array.");
            if (reader.consume(']')) return {};
            while (true)
            {
                auto item = reader.parseString();
                if (!item) return std::unexpected(item.error());
                onItem(std::move(*item));
                if (reader.consume(',')) continue;
                if (reader.consume(']')) return {};
                return PluginJsonReader::fail("Expected ',' or ']' in JSON array.");
            }
        }

        [[nodiscard]] std::expected<bo::CleanupPresetRule, bo::PluginError> readRule(PluginJsonReader& reader)
        {
            if (!reader.consume('{')) return PluginJsonReader::fail("Expected JSON object for a preset rule.");
            bo::CleanupPresetRule rule;
            if (reader.consume('}')) return rule;
            while (true)
            {
                auto key = reader.parseString();
                if (!key) return std::unexpected(key.error());
                if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in a preset rule.");
                if (*key == "pattern")
                {
                    auto value = reader.parseString();
                    if (!value) return std::unexpected(value.error());
                    rule.pattern = std::move(*value);
                }
                else if (*key == "review")
                {
                    reader.skipWhitespace();
                    rule.review = reader.peek() == 't';
                    if (auto r = reader.skipValue(1); !r) return std::unexpected(r.error());
                }
                else if (auto skipped = reader.skipValue(1); !skipped)
                {
                    return std::unexpected(skipped.error());
                }
                if (reader.consume(',')) continue;
                if (reader.consume('}')) return rule;
                return PluginJsonReader::fail("Expected ',' or '}' in a preset rule.");
            }
        }

        [[nodiscard]] std::expected<bo::CleanupPreset, bo::PluginError> readPreset(PluginJsonReader& reader)
        {
            if (!reader.consume('{')) return PluginJsonReader::fail("Expected JSON object for a cleanup preset.");
            bo::CleanupPreset preset;
            if (reader.consume('}')) return preset;
            while (true)
            {
                auto key = reader.parseString();
                if (!key) return std::unexpected(key.error());
                if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in a cleanup preset.");
                if (*key == "id" || *key == "name")
                {
                    auto value = reader.parseString();
                    if (!value) return std::unexpected(value.error());
                    (*key == "id" ? preset.id : preset.name) = std::move(*value);
                }
                else if (*key == "fileTypes")
                {
                    if (auto r = readStringArray(reader, [&](std::string t) { preset.fileTypes.push_back(std::move(t)); }); !r)
                        return std::unexpected(r.error());
                }
                else if (*key == "rules")
                {
                    if (!reader.consume('[')) return PluginJsonReader::fail("Expected JSON array of rules.");
                    if (!reader.consume(']'))
                    {
                        while (true)
                        {
                            auto rule = readRule(reader);
                            if (!rule) return std::unexpected(rule.error());
                            if (!rule->pattern.empty()) preset.rules.push_back(std::move(*rule));
                            if (reader.consume(',')) continue;
                            if (reader.consume(']')) break;
                            return PluginJsonReader::fail("Expected ',' or ']' in JSON array of rules.");
                        }
                    }
                }
                else if (auto skipped = reader.skipValue(1); !skipped)
                {
                    return std::unexpected(skipped.error());
                }
                if (reader.consume(',')) continue;
                if (reader.consume('}')) return preset;
                return PluginJsonReader::fail("Expected ',' or '}' in a cleanup preset.");
            }
        }
    } // namespace

    std::span<const std::string_view> fileTypeKeys() noexcept
    {
        return kFileTypes;
    }

    std::string_view fileTypeOf(const std::string_view path) noexcept
    {
        const auto slash = path.rfind('/');
        const std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
        try
        {
            const std::string lowered = lower(name);
            if (lowered == "cmakelists.txt" || lowered == "makefile") return "cpp";
            if (lowered == "dockerfile") return "config";
            const auto dot = lowered.rfind('.');
            if (dot == std::string::npos || dot + 1 >= lowered.size()) return "other";
            const std::string_view extension = std::string_view(lowered).substr(dot + 1);
            const auto it = std::ranges::lower_bound(kExtensions, extension, {}, &ExtensionType::extension);
            if (it != kExtensions.end() && it->extension == extension) return it->type;
        }
        catch (...)
        {
            // Allocation failure: no category.
        }
        return "other";
    }

    const std::vector<bo::CleanupPreset>& builtInCleanupPresets()
    {
        static const std::vector<bo::CleanupPreset> presets{
            preset("python", "Python", {"python"},
                   {{"__pycache__/", kSafe}, {"*.py[cod]", kSafe}, {"*$py.class", kSafe}, {"*.egg-info/", kSafe},
                    {".eggs/", kSafe}, {".pytest_cache/", kSafe}, {".mypy_cache/", kSafe}, {".ruff_cache/", kSafe},
                    {".tox/", kSafe}, {".ipynb_checkpoints/", kSafe}, {".venv/", kSafe}, {"venv/", kReview},
                    {"env/", kReview}, {"build/", kReview}, {"dist/", kReview}}),
            preset("dotnet", ".NET / Visual Studio", {"dotnet"},
                   {{".vs/", kSafe}, {"*.user", kSafe}, {"*.suo", kSafe}, {"TestResults/", kSafe}, {"*.ilk", kSafe},
                    {"[Bb]in/", kReview}, {"[Oo]bj/", kReview}, {"packages/", kReview}, {"*.nupkg", kReview},
                    {"*.pdb", kReview}}),
            preset("node", "Node.js / JavaScript", {"javascript"},
                   {{"node_modules/", kSafe}, {".next/", kSafe}, {".nuxt/", kSafe}, {".parcel-cache/", kSafe},
                    {".turbo/", kSafe}, {"npm-debug.log*", kSafe}, {"yarn-error.log*", kSafe}, {".cache/", kReview},
                    {"dist/", kReview}, {"build/", kReview}, {"coverage/", kReview}}),
            preset("java", "Java / Kotlin (Gradle, Maven)", {"java"},
                   {{"*.class", kSafe}, {".gradle/", kSafe}, {"hs_err_pid*", kSafe}, {"target/", kReview},
                    {"build/", kReview}, {"out/", kReview}, {"*.jar", kReview}}),
            preset("cpp", "C / C++ / CMake", {"cpp"},
                   {{"*.o", kSafe}, {"*.obj", kSafe}, {"*.ilk", kSafe}, {"CMakeFiles/", kSafe}, {"CMakeCache.txt", kSafe},
                    {"cmake-build-*/", kSafe}, {"*.a", kReview}, {"*.lib", kReview}, {"*.so", kReview}, {"*.dylib", kReview},
                    {"*.dll", kReview}, {"*.exe", kReview}, {"*.pdb", kReview}, {"build/", kReview}, {"out/", kReview}}),
            preset("rust", "Rust", {"rust"}, {{"**/*.rs.bk", kSafe}, {"target/", kReview}}),
            preset("go", "Go", {"go"}, {{"*.test", kSafe}, {"vendor/", kReview}, {"*.out", kReview}}),
            preset("unity", "Unity", {"dotnet"},
                   {{"[Ll]ibrary/", kSafe}, {"[Tt]emp/", kSafe}, {"[Oo]bj/", kSafe}, {"UserSettings/", kSafe},
                    {"[Bb]uild/", kReview}, {"[Ll]ogs/", kReview}}),
            preset("os", "System files (macOS, Windows)", {},
                   {{".DS_Store", kSafe}, {"._*", kSafe}, {"Thumbs.db", kSafe}, {"ehthumbs.db", kSafe},
                    {"Desktop.ini", kSafe}, {"$RECYCLE.BIN/", kSafe}}),
            preset("editors", "Editor and IDE settings", {},
                   {{".idea/", kSafe}, {"*.swp", kSafe}, {"*.swo", kSafe}, {"*~", kSafe}, {"*.sublime-workspace", kSafe},
                    {".vscode/", kReview}, {".project", kReview}, {".classpath", kReview}, {".settings/", kReview}}),
            preset("logs", "Logs and temporary files", {},
                   {{"*.log", kSafe}, {"*.tmp", kSafe}, {"logs/", kReview}, {"*.bak", kReview}}),
            preset("secrets", "Secrets and local environment", {},
                   {{".env", kSafe}, {".env.*", kSafe}, {"!.env.example", kSafe}, {"!.env.sample", kSafe},
                    {"!.env.template", kSafe}, {"*.p12", kSafe}, {"*.pfx", kSafe}, {"id_rsa", kSafe}, {"id_ed25519", kSafe},
                    {"*.pem", kReview}, {"*.key", kReview}}),
        };
        return presets;
    }

    GitignoreMatcher cleanupPresetMatcher(const bo::CleanupPreset& preset)
    {
        GitignoreMatcher matcher;
        for (const auto& rule : preset.rules) (void)matcher.addLine(rule.pattern, {}, rule.review ? 1 : 0);
        return matcher;
    }

    std::string encodeCleanupPresets(const std::vector<bo::CleanupPreset>& presets)
    {
        std::string out = "[";
        for (std::size_t i = 0; i < presets.size(); ++i)
        {
            const auto& p = presets[i];
            if (i > 0) out.push_back(',');
            out.append("{\"id\":");
            appendJsonString(out, p.id);
            out.append(",\"name\":");
            appendJsonString(out, p.name);
            out.append(",\"fileTypes\":[");
            for (std::size_t t = 0; t < p.fileTypes.size(); ++t)
            {
                if (t > 0) out.push_back(',');
                appendJsonString(out, p.fileTypes[t]);
            }
            // Objects in order: the order of the rules matters (the last match decides).
            out.append("],\"rules\":[");
            for (std::size_t r = 0; r < p.rules.size(); ++r)
            {
                if (r > 0) out.push_back(',');
                out.append("{\"pattern\":");
                appendJsonString(out, p.rules[r].pattern);
                out.append(p.rules[r].review ? ",\"review\":true}" : ",\"review\":false}");
            }
            out.push_back(']');
            out.push_back('}');
        }
        out.push_back(']');
        return out;
    }

    std::expected<std::vector<bo::CleanupPreset>, bo::PluginError> decodeCleanupPresets(const std::string_view json)
    {
        std::vector<bo::CleanupPreset> presets;
        PluginJsonReader reader(json);
        reader.skipWhitespace();
        if (reader.eof()) return presets;
        if (!reader.consume('[')) return PluginJsonReader::fail("Expected JSON array of cleanup presets.");
        if (reader.consume(']')) return presets;
        while (true)
        {
            auto preset = readPreset(reader);
            if (!preset) return std::unexpected(preset.error());
            preset->builtIn = false;
            presets.push_back(std::move(*preset));
            if (reader.consume(',')) continue;
            if (reader.consume(']')) return presets;
            return PluginJsonReader::fail("Expected ',' or ']' in cleanup presets.");
        }
    }
} // namespace gf::plugins::bl
