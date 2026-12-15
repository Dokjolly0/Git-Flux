// Prints the evidence pack GitFlux builds for a change, as JSON, for scripts/benchmarks/ai/engine_harness.py.
// Read-only: it runs the same StagedEvidenceService as the application.
//
//   gf_ai_evidence <repository> [--commit <id>] [--budget <tokens>]
//   gf_ai_evidence <repository> --style-for <commit>
//
// Without --commit it reads the staged changes. --style-for prints the style profile the engine would use for
// that commit: the window starts at its parent and the paths are the commit's own.

#include "core/modules/ai/bl/commit_style_service.hpp"
#include "core/modules/ai/bl/staged_evidence_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"

#include <charconv>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    /// JSON string; invalid UTF-8 bytes become U+FFFD, as Python decodes them with errors="replace".
    std::string jsonString(const std::string_view text)
    {
        std::string out = "\"";
        for (std::size_t i = 0; i < text.size();)
        {
            const auto c = static_cast<unsigned char>(text[i]);
            const std::size_t length = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
            bool valid = length > 0 && i + length <= text.size();
            for (std::size_t k = 1; valid && k < length; ++k)
            {
                valid = (static_cast<unsigned char>(text[i + k]) & 0xC0U) == 0x80U;
            }
            if (!valid)
            {
                out += "\\ufffd";
                ++i;
                continue;
            }
            if (length > 1)
            {
                out.append(text.substr(i, length));
            }
            else if (c == '"' || c == '\\')
            {
                out += '\\';
                out += static_cast<char>(c);
            }
            else if (c < 0x20)
            {
                out += std::format("\\u{:04x}", static_cast<unsigned>(c));
            }
            else
            {
                out += static_cast<char>(c);
            }
            i += length;
        }
        return out + "\"";
    }
} // namespace

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cerr << "Usage: gf_ai_evidence <repository> [--commit <id>] [--budget <tokens>]\n";
        return 2;
    }
    gf::ai::bo::EvidenceRequest request;
    request.repository = gf::core::utf8ToPath(argv[1]);
    std::string styleFor;
    for (int i = 2; i + 1 < argc; i += 2)
    {
        const std::string_view option = argv[i];
        const std::string_view value = argv[i + 1];
        if (option == "--commit")
        {
            request.commit = std::string(value);
        }
        else if (option == "--style-for")
        {
            styleFor = std::string(value);
        }
        else if (option == "--budget")
        {
            std::from_chars(value.data(), value.data() + value.size(), request.budgetTokens);
        }
        else
        {
            std::cerr << "Unknown option: " << option << "\n";
            return 2;
        }
    }

    auto gitInfo = gf::infra::git::GitDiscovery::discover();
    if (!gitInfo)
    {
        std::cerr << "Error: " << gitInfo.error().message << "\n";
        return 1;
    }
    gf::infra::git::NativeGitCommandExecutor executor(gitInfo->directBinaryPath);
    if (!styleFor.empty())
    {
        request.commit = styleFor;
        const auto pack = gf::ai::bl::StagedEvidenceService(executor).build(request);
        if (!pack)
        {
            std::cerr << "Error: " << pack.error().message << "\n";
            return 1;
        }
        std::vector<std::string> paths;
        for (const auto& file : pack->files) paths.push_back(file.path);
        const auto profile = gf::ai::bl::CommitStyleService(executor).profile(request.repository, styleFor + "^", paths);
        if (!profile)
        {
            std::cerr << "Error: " << profile.error().message << "\n";
            return 1;
        }
        std::cout << "{\"sampled\": " << profile->sampledCommits << ", \"expect_body\": "
                  << (profile->expectBody ? "true" : "false") << ", \"expect_scope\": "
                  << (profile->expectScope ? "true" : "false") << ", \"suggested_scope\": "
                  << jsonString(profile->suggestedScope) << ", \"frequent_scope\": " << jsonString(profile->frequentScope)
                  << ", \"language\": " << jsonString(profile->language) << ", \"median_subject_length\": "
                  << profile->medianSubjectLength << "}\n";
        return 0;
    }
    const gf::ai::bl::StagedEvidenceService service(executor);
    const auto pack = service.build(request);
    if (!pack)
    {
        std::cerr << "Error: " << pack.error().message << "\n";
        return 1;
    }

    const auto& c = pack->coverage;
    std::cout << "{\"fingerprint\": " << jsonString(pack->fingerprint) << ",\n \"budget\": " << pack->budgetTokens
              << ",\n \"estimated_tokens\": " << pack->estimatedTokens << ",\n \"header\": " << jsonString(pack->header)
              << ",\n \"rendered\": " << jsonString(pack->render()) << ",\n \"coverage\": {\"changed_files\": "
              << c.changedFiles << ", \"files_with_excerpts\": " << c.filesWithExcerpts
              << ", \"metadata_only_files\": " << c.metadataOnlyFiles << ", \"excluded_files\": " << c.excludedFiles
              << ", \"candidate_excerpts\": " << c.candidateExcerpts << ", \"selected_excerpts\": "
              << c.selectedExcerpts << ", \"inventory_summarized\": " << (c.inventorySummarized ? "true" : "false")
              << ", \"mass_change\": " << (c.massChange ? "true" : "false") << "},\n \"excerpts\": [";
    for (std::size_t i = 0; i < pack->excerpts.size(); ++i)
    {
        const auto& e = pack->excerpts[i];
        std::cout << (i ? ",\n  " : "\n  ") << "{\"id\": " << e.id << ", \"path\": "
                  << jsonString(pack->files[e.fileIndex].displayPath) << ", \"old_line\": " << e.oldLine
                  << ", \"new_line\": " << e.newLine << ", \"text\": " << jsonString(e.text) << "}";
    }
    std::cout << "\n ]}\n";
    return 0;
}
