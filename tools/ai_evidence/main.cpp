// Prints the evidence pack GitFlux builds for a change, as JSON, for scripts/benchmarks/ai/engine_harness.py.
// Read-only: it runs the same StagedEvidenceService as the application.
//
//   gf_ai_evidence <repository> [--commit <id>] [--budget <tokens>]
//   gf_ai_evidence <repository> --style-for <commit>
//   gf_ai_evidence <repository> --request-for <commit> [--model <id>] [--note <text>] [--budget <tokens>]
//   gf_ai_evidence <repository> --request-for <commit> --draft <message> [--review-answer <file>]
//   gf_ai_evidence --parse < answer.txt
//
// Without --commit it reads the staged changes. --style-for prints the style profile the engine would use for
// that commit: the window starts at its parent and the paths are the commit's own. --request-for prints the
// /chat/completions body the application would send for that commit (pack, style from the parent, note,
// language "auto"), with the style aggregates and the local engine's commit grammar, for
// scripts/benchmarks/ai/model_benchmark.py (tasks 7.4a and 7.5).
// With --draft, --request-for prints the "Check the draft" request instead (task 7b.1), and --review-answer reads a
// model's answer from a file and prints the findings GitFlux keeps.
// --parse cleans a model answer read from stdin with the application's CommitProposalParser.

#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bl/commit_proposal_parser.hpp"
#include "core/modules/ai/bl/commit_style_service.hpp"
#include "core/modules/ai/bl/draft_review.hpp"
#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/modules/ai/bl/provider_protocol.hpp"
#include "core/modules/ai/bl/staged_evidence_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"

#include <charconv>
#include <format>
#include <fstream>
#include <optional>
#include <iostream>
#include <iterator>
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
    if (std::string_view(argv[1]) == "--parse")
    {
        const std::string text((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
        const auto proposal = gf::ai::bl::CommitProposalParser::parse(text);
        if (!proposal)
        {
            std::cout << "{\"error\": \"empty\"}\n";
            return 0;
        }
        std::cout << "{\"subject\": " << jsonString(proposal->subject) << ", \"body\": " << jsonString(proposal->body) << "}\n";
        return 0;
    }
    gf::ai::bo::EvidenceRequest request;
    request.repository = gf::core::utf8ToPath(argv[1]);
    std::string styleFor;
    bool requestMode = false;
    std::string model = "local";
    std::string note;
    std::optional<gf::ai::bo::CommitProposal> draft;
    std::string reviewAnswer;
    for (int i = 2; i + 1 < argc; i += 2)
    {
        const std::string_view option = argv[i];
        const std::string_view value = argv[i + 1];
        if (option == "--commit")
        {
            request.commit = std::string(value);
        }
        else if (option == "--style-for" || option == "--request-for")
        {
            styleFor = std::string(value);
            requestMode = option == "--request-for";
        }
        else if (option == "--model")
        {
            model = std::string(value);
        }
        else if (option == "--note")
        {
            note = std::string(value);
        }
        else if (option == "--draft")
        {
            auto parsed = gf::ai::bl::CommitProposalParser::parse(value);
            if (!parsed)
            {
                std::cerr << "The draft is empty\n";
                return 2;
            }
            draft = std::move(*parsed);
        }
        else if (option == "--review-answer")
        {
            std::ifstream in{gf::core::utf8ToPath(value), std::ios::binary};
            reviewAnswer.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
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
        if (requestMode && draft)
        {
            namespace bl = gf::ai::bl;
            if (!reviewAnswer.empty())
            {
                const auto review = bl::DraftReviewer::parse(reviewAnswer, *draft, *pack);
                if (!review)
                {
                    std::cout << "{\"error\": " << static_cast<int>(review.error().kind) << "}\n";
                    return 0;
                }
                std::cout << "{\"discarded\": " << review->discarded << ", \"unchecked\": " << review->unchecked << ", \"findings\": [";
                for (std::size_t i = 0; i < review->findings.size(); ++i)
                {
                    const auto& f = review->findings[i];
                    std::cout << (i ? ",\n  " : "\n  ") << "{\"kind\": " << static_cast<int>(f.kind) << ", \"quote\": " << jsonString(f.quote)
                              << ", \"path\": " << jsonString(f.path) << ", \"reason\": " << jsonString(f.reason) << "}";
                }
                std::cout << "],\n \"suggestion\": "
                          << (review->suggestion ? jsonString(review->suggestion->subject + "\n\n" + review->suggestion->body) : "null") << "}\n";
                return 0;
            }
            const auto prompt = bl::DraftReviewer::buildPrompt(*pack, *profile, *draft, note, "auto");
            const auto body = bl::ProviderProtocol::body(gf::ai::bo::ProviderKind::OpenAiCompatible, model, prompt,
                                                         bl::DraftReviewer::kMaxAnswerTokens);
            std::cout << "{\"body\": " << jsonString(body) << ",\n \"estimated_tokens\": " << pack->estimatedTokens
                      << ",\n \"grammar\": " << jsonString(bl::DraftReviewer::grammar(*draft)) << "}\n";
            return 0;
        }
        if (requestMode)
        {
            const auto prompt = gf::ai::bl::CommitPromptBuilder::build(*pack, *profile, note, "auto");
            const auto body = gf::ai::bl::ProviderProtocol::body(gf::ai::bo::ProviderKind::OpenAiCompatible, model, prompt, 256);
            std::string types = "[";
            for (std::size_t i = 0; i < profile->types.size(); ++i)
            {
                types += (i ? ", " : "") + jsonString(profile->types[i].first);
            }
            types += "]";
            std::cout << "{\"body\": " << jsonString(body) << ",\n \"estimated_tokens\": " << pack->estimatedTokens
                      << ",\n \"conventional\": "
                      << (profile->sampledCommits > 0 && profile->conventionalCommits * 2 > profile->sampledCommits ? "true" : "false")
                      << ", \"types\": " << types << ", \"expect_body\": " << (profile->expectBody ? "true" : "false")
                      << ", \"expect_scope\": " << (profile->expectScope ? "true" : "false")
                      << ", \"suggested_scope\": " << jsonString(profile->suggestedScope)
                      << ", \"language\": " << jsonString(profile->language)
                      << ",\n \"grammar\": " << jsonString(gf::ai::bl::LocalEngineProtocol::commitGrammar(*profile)) << "}\n";
            return 0;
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
