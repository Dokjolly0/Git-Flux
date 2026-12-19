#include "core/modules/ai/bl/evidence_path_policy.hpp"

#include <algorithm>
#include <array>
#include <string>

namespace gf::ai::bl
{
    namespace
    {
        [[nodiscard]] std::string lowered(const std::string_view text)
        {
            std::string out(text);
            std::ranges::transform(out, out.begin(), [](const char c)
            {
                return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
            });
            return out;
        }

        template <std::size_t N>
        [[nodiscard]] bool endsWithAny(const std::string_view text, const std::array<std::string_view, N>& suffixes)
        {
            return std::ranges::any_of(suffixes, [text](const std::string_view s) { return text.ends_with(s); });
        }

        [[nodiscard]] bool isWordCharacter(const char c) noexcept
        {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || static_cast<unsigned char>(c) >= 0x80;
        }

        /// `word` occurs in `text` and is not followed by a letter, digit or '_'.
        [[nodiscard]] bool containsWord(const std::string_view text, const std::string_view word)
        {
            for (std::size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + 1))
            {
                const std::size_t end = at + word.size();
                if (end == text.size() || !isWordCharacter(text[end])) return true;
            }
            return false;
        }

        [[nodiscard]] bo::EvidencePathKind classifyLowered(const std::string_view path)
        {
            bool metadataOnly = false;
            std::size_t start = 0;
            while (start <= path.size())
            {
                std::size_t end = path.find('/', start);
                if (end == std::string_view::npos) end = path.size();
                const std::string_view part = path.substr(start, end - start);
                constexpr std::array<std::string_view, 10> kSecretNames{
                    "id_rsa", "id_dsa", "id_ecdsa", "id_ed25519", ".netrc", ".pgpass", ".npmrc", ".pypirc",
                    ".git-credentials", "credentials.json"};
                if (part == ".env" || part.starts_with(".env.") || std::ranges::find(kSecretNames, part) != kSecretNames.end())
                {
                    return bo::EvidencePathKind::Excluded;
                }
                metadataOnly = metadataOnly || part == "vendor" || part == "node_modules" || part == "generated";
                start = end + 1;
            }
            constexpr std::array<std::string_view, 6> kSecretSuffixes{".pem", ".pfx", ".p12", ".key", ".keystore", ".jks"};
            if (endsWithAny(path, kSecretSuffixes)) return bo::EvidencePathKind::Excluded;

            constexpr std::array<std::string_view, 5> kGeneratedSuffixes{".lock", ".min.js", ".pb.go", ".pb.cc", ".pb.h"};
            metadataOnly = metadataOnly || endsWithAny(path, kGeneratedSuffixes) || containsWord(path, "package-lock")
                || containsWord(path, "yarn.lock");
            return metadataOnly ? bo::EvidencePathKind::MetadataOnly : bo::EvidencePathKind::Evidence;
        }
    } // namespace

    bo::EvidencePathKind EvidencePathPolicy::classify(const std::string_view path)
    {
        return classifyLowered(lowered(path));
    }

    bo::EvidencePathKind EvidencePathPolicy::classify(const bo::ChangedFile& file)
    {
        const auto current = classify(file.path);
        if (file.oldPath.empty()) return current;
        return std::max(current, classify(file.oldPath)); // Excluded > MetadataOnly > Evidence
    }

    bool EvidencePathPolicy::isProse(const std::string_view path)
    {
        const std::string lower = lowered(path);
        const std::string_view name = std::string_view(lower).substr(lower.rfind('/') + 1);
        if (name == "cmakelists.txt" || name.starts_with("requirements")) return false;
        return endsWithAny(name, std::array<std::string_view, 5>{".md", ".markdown", ".rst", ".adoc", ".txt"});
    }

    std::string_view EvidencePathPolicy::impliedType(const std::string_view path)
    {
        const std::string lower = lowered(path);
        const std::string_view p = lower;
        const std::string_view name = p.substr(p.rfind('/') + 1);
        const std::string folder = "/" + std::string(p.substr(0, p.size() - name.size()));

        constexpr std::array<std::string_view, 7> kCiFolders{"/.github/workflows/", "/.github/actions/", "/.gitlab/", "/.circleci/",
                                                             "/.buildkite/", "/.woodpecker/", "/.azure-pipelines/"};
        constexpr std::array<std::string_view, 6> kCiFiles{".gitlab-ci.yml", "jenkinsfile", ".travis.yml", "azure-pipelines.yml",
                                                           "appveyor.yml", ".woodpecker.yml"};
        if (std::ranges::any_of(kCiFolders, [&folder](const std::string_view f) { return folder.starts_with(f); })
            || (folder == "/" && std::ranges::find(kCiFiles, name) != kCiFiles.end()))
        {
            return "ci";
        }
        if (isProse(path)) return "docs";

        constexpr std::array<std::string_view, 4> kTestFolders{"/tests/", "/test/", "/__tests__/", "/spec/"};
        if (std::ranges::any_of(kTestFolders, [&folder](const std::string_view f) { return folder.find(f) != std::string::npos; })
            || name.starts_with("test_") || name.find("_test.") != std::string_view::npos
            || name.find(".test.") != std::string_view::npos || name.find(".spec.") != std::string_view::npos)
        {
            return "test";
        }

        constexpr std::array<std::string_view, 12> kBuildFiles{"cmakelists.txt", "cmakepresets.json", "meson.build", "meson_options.txt",
                                                               "makefile", "gnumakefile", "build.gradle", "build.gradle.kts",
                                                               "settings.gradle", "pom.xml", "vcpkg.json", "conanfile.txt"};
        if (std::ranges::find(kBuildFiles, name) != kBuildFiles.end() || name.ends_with(".cmake") || name.ends_with(".mk")
            || name == "conanfile.py")
        {
            return "build";
        }
        return {};
    }
} // namespace gf::ai::bl
