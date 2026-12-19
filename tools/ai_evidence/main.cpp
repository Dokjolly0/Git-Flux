// Prints the evidence pack GitFlux builds for a change, as JSON, for scripts/benchmarks/ai/engine_harness.py.
// Read-only: it runs the same StagedEvidenceService as the application.
//
//   gf_ai_evidence <repository> [--commit <id>] [--budget <tokens>]
//   gf_ai_evidence <repository> --style-for <commit>
//   gf_ai_evidence <repository> --request-for <commit> [--model <id>] [--note <text>] [--budget <tokens>]
//   gf_ai_evidence <repository> --request-for <commit> --draft <message> [--review-answer <file>]
//   gf_ai_evidence <repository> --explain <commit> [--parent <id>] [--path <file> --hunk <o>,<oc>,<n>,<nc>]
//                  [--model <id>] [--explain-answer <file>]
//   gf_ai_evidence <repository> --range <branch> [--base <full ref>] [--model <id>] [--explain-answer <file>]
//   gf_ai_evidence <repository> --request-for <commit> --digest plan|<answers file>
//   gf_ai_evidence --parse [<subject characters>] < answer.txt
//
// Without --commit it reads the staged changes. --style-for prints the style profile the engine would use for
// that commit: the window starts at its parent and the paths are the commit's own. --request-for prints the
// /chat/completions body the application would send for that commit (pack, style from the parent, note,
// language "auto"), with the style aggregates and the local engine's commit grammar, for
// scripts/benchmarks/ai/model_benchmark.py (tasks 7.4a and 7.5).
// With --draft, --request-for prints the "Check the draft" request instead (task 7b.1), and --review-answer reads a
// model's answer from a file and prints the findings GitFlux keeps.
// --explain prints the "Explain selection" request (task 7b.2) for a commit against a parent (the first by default),
// or for one hunk of it with --path and --hunk; --explain-answer reads a model's answer and prints what GitFlux keeps.
// --range does the same for "Summarize before push" (task 7b.3): the commits of a local branch after a base (the
// upstream's local copy first), with the range itself; nothing is fetched.
// --digest (task 7.8) prints the part requests of a digest ("plan"), or, given the parts' answers separated by
// lines holding only \x1e, the summaries GitFlux keeps and the final request.
// --parse cleans a model answer read from stdin as the local engine does: LocalMessageRepair, the body reflowed
// at 72 columns, then CommitProposalParser.

#include "core/modules/ai/bl/commit_digest.hpp"
#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bl/commit_proposal_parser.hpp"
#include "core/modules/ai/bl/local_message_repair.hpp"
#include "core/modules/ai/bl/commit_splitter.hpp"
#include "core/modules/ai/bl/commit_style_service.hpp"
#include "core/modules/ai/bl/draft_review.hpp"
#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/modules/ai/bl/provider_protocol.hpp"
#include "core/modules/ai/bl/selection_explainer.hpp"
#include "core/modules/ai/bl/staged_evidence_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"

#include <array>
#include <charconv>
#include <cstring>
#include <cstdint>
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
        std::size_t subjectChars = 0; // --parse [<subject characters of the grammar>]
        if (argc > 2) std::from_chars(argv[2], argv[2] + std::strlen(argv[2]), subjectChars);
        // As the local engine's single pass: mended, reflowed at 72, parsed (task 7.9)
        const auto proposal = gf::ai::bl::CommitProposalParser::parse(gf::ai::bl::CommitDigest::reflowBody(
            gf::ai::bl::LocalMessageRepair::repair(text, subjectChars), gf::ai::bl::LocalEngineProtocol::kBodyLineChars));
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
    std::optional<gf::ai::bo::ExplainSelection> explain;
    std::string explainAnswer;
    std::string rangeBranch;
    std::string rangeBase;
    std::string splitFor;
    std::string splitBase;
    std::string splitAnswer;
    std::string digest;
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
        else if (option == "--digest")
        {
            digest = std::string(value);
        }
        else if (option == "--review-answer")
        {
            std::ifstream in{gf::core::utf8ToPath(value), std::ios::binary};
            reviewAnswer.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        else if (option == "--explain")
        {
            explain = gf::ai::bo::ExplainSelection{};
            request.commit = std::string(value);
        }
        else if (option == "--range")
        {
            explain = gf::ai::bo::ExplainSelection{.kind = gf::ai::bo::ExplainSelection::Kind::Range};
            rangeBranch = std::string(value);
        }
        else if (option == "--base")
        {
            rangeBase = std::string(value);
        }
        else if (option == "--split-for")
        {
            // "Assess two commits" on the changes <split-base>..<split-for> as if they were staged together
            splitFor = std::string(value);
        }
        else if (option == "--split-base")
        {
            splitBase = std::string(value);
        }
        else if (option == "--split-answer")
        {
            std::ifstream in{gf::core::utf8ToPath(value), std::ios::binary};
            splitAnswer.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        else if (option == "--parent")
        {
            request.parent = std::string(value);
        }
        else if (option == "--path")
        {
            request.paths.emplace_back(value);
        }
        else if (option == "--hunk")
        {
            // As the hunk header reads: <oldStart>,<oldCount>,<newStart>,<newCount>
            std::array<std::uint32_t, 4> numbers{};
            std::string_view rest = value;
            for (std::size_t k = 0; k < numbers.size(); ++k)
            {
                const auto comma = rest.find(',');
                const auto field = rest.substr(0, comma);
                if (std::from_chars(field.data(), field.data() + field.size(), numbers[k]).ec != std::errc{}
                    || (k + 1 < numbers.size() && comma == std::string_view::npos))
                {
                    std::cerr << "--hunk takes <oldStart>,<oldCount>,<newStart>,<newCount>\n";
                    return 2;
                }
                rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
            }
            request.hunk = gf::ai::bo::HunkSelector{.oldStart = numbers[0], .oldCount = numbers[1],
                                                    .newStart = numbers[2], .newCount = numbers[3]};
        }
        else if (option == "--explain-answer")
        {
            std::ifstream in{gf::core::utf8ToPath(value), std::ios::binary};
            explainAnswer.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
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
    if (explain)
    {
        namespace bl = gf::ai::bl;
        const bl::StagedEvidenceService service(executor);
        auto& selection = *explain;
        std::string rangeJson;
        if (!rangeBranch.empty())
        {
            const auto range = service.range(request.repository, rangeBranch, rangeBase);
            if (!range)
            {
                std::cerr << "Error: " << range.error().message << "\n";
                return 1;
            }
            request.commit = range->head;
            request.base = range->mergeBase;
            selection.commit = range->head;
            selection.parent = range->mergeBase;
            selection.branch = range->branch;
            selection.baseName = range->bases[range->chosen].name;
            selection.commits = range->commits;
            selection.totalCommits = range->totalCommits;
            const char* upstream = range->upstream == gf::ai::bo::RevisionRange::Upstream::Present ? "present"
                : range->upstream == gf::ai::bo::RevisionRange::Upstream::NotFetched ? "not_fetched" : "not_set";
            rangeJson = std::string("{\"upstream\": \"") + upstream + "\", \"upstream_name\": " + jsonString(range->upstreamName)
                + ", \"base\": " + jsonString(range->bases[range->chosen].ref) + ", \"merge_base\": " + jsonString(range->mergeBase)
                + ", \"commits\": " + std::to_string(range->totalCommits) + ", \"bases\": [";
            for (std::size_t i = 0; i < range->bases.size(); ++i) rangeJson += (i ? ", " : "") + jsonString(range->bases[i].ref);
            rangeJson += "]}";
        }
        const auto pack = service.build(request);
        if (!pack)
        {
            std::cerr << "Error: " << pack.error().message << "\n";
            return 1;
        }
        if (rangeBranch.empty())
        {
            const auto parents = service.parents(request.repository, request.commit);
            if (!parents)
            {
                std::cerr << "Error: " << parents.error().message << "\n";
                return 1;
            }
            selection.commit = request.commit;
            selection.parent = request.parent.empty() ? (parents->empty() ? std::string() : parents->front()) : request.parent;
        }
        if (request.hunk)
        {
            selection.kind = gf::ai::bo::ExplainSelection::Kind::Hunk;
            selection.path = request.paths.empty() ? std::string() : request.paths.front();
            selection.oldStart = request.hunk->oldStart;
            selection.oldCount = request.hunk->oldCount;
            selection.newStart = request.hunk->newStart;
            selection.newCount = request.hunk->newCount;
        }
        if (!explainAnswer.empty())
        {
            const auto explanation = bl::SelectionExplainer::parse(explainAnswer, *pack);
            if (!explanation)
            {
                std::cout << "{\"error\": " << static_cast<int>(explanation.error().kind) << "}\n";
                return 0;
            }
            std::cout << "{\"summary\": " << jsonString(explanation->summary) << ", \"discarded\": " << explanation->discarded
                      << ", \"test_claims\": " << explanation->testClaims << ", \"items\": [";
            for (std::size_t i = 0; i < explanation->items.size(); ++i)
            {
                const auto& item = explanation->items[i];
                std::cout << (i ? ",\n  " : "\n  ") << "{\"kind\": " << (item.kind == gf::ai::bo::ExplanationItem::Kind::Change ? "\"change\"" : "\"check\"")
                          << ", \"path\": " << jsonString(item.path) << ", \"line\": " << item.line
                          << ", \"old_side\": " << (item.oldSide ? "true" : "false") << ", \"text\": " << jsonString(item.text) << "}";
            }
            std::cout << "],\n \"tests\": [";
            for (std::size_t i = 0; i < explanation->tests.size(); ++i)
            {
                const auto& test = explanation->tests[i];
                std::cout << (i ? ", " : "") << "{\"path\": " << jsonString(test.path) << ", \"added\": " << test.added
                          << ", \"removed\": " << test.removed << "}";
            }
            std::cout << "]}\n";
            return 0;
        }
        const auto prompt = bl::SelectionExplainer::buildPrompt(*pack, selection, {}, "auto");
        const auto body = bl::ProviderProtocol::body(gf::ai::bo::ProviderKind::OpenAiCompatible, model, prompt,
                                                     bl::SelectionExplainer::kMaxAnswerTokens);
        if (!rangeJson.empty()) std::cout << "{\"range\": " << rangeJson << ",\n \"body\": " << jsonString(body);
        else std::cout << "{\"body\": " << jsonString(body);
        std::cout << ",\n \"estimated_tokens\": " << pack->estimatedTokens
                  << ",\n \"grammar\": " << jsonString(bl::SelectionExplainer::grammar()) << "}\n";
        return 0;
    }
    if (!splitFor.empty())
    {
        namespace bl = gf::ai::bl;
        request.commit = splitFor;
        request.base = splitBase;
        const auto pack = bl::StagedEvidenceService(executor).build(request);
        if (!pack)
        {
            std::cerr << "Error: " << pack.error().message << "\n";
            return 1;
        }
        const auto labelled = bl::CommitSplitter::labelledFiles(*pack);
        std::string files = "[";
        for (std::size_t i = 0; i < labelled.size(); ++i) files += (i ? ", " : "") + jsonString(pack->files[labelled[i]].path);
        files += "]";
        if (!splitAnswer.empty())
        {
            const auto split = bl::CommitSplitter::parse(splitAnswer, *pack);
            if (!split)
            {
                std::cout << "{\"error\": " << static_cast<int>(split.error().kind) << "}\n";
                return 0;
            }
            const char* verdict = split->verdict == gf::ai::bo::CommitSplit::Verdict::Split ? "split"
                : split->verdict == gf::ai::bo::CommitSplit::Verdict::Together ? "together" : "unclear";
            const auto list = [](const std::vector<std::string>& paths)
            {
                std::string out = "[";
                for (std::size_t i = 0; i < paths.size(); ++i) out += (i ? ", " : "") + jsonString(paths[i]);
                return out + "]";
            };
            std::cout << "{\"verdict\": \"" << verdict << "\", \"reason\": " << jsonString(split->reason)
                      << ", \"discarded\": " << split->discarded << ", \"groups\": [";
            for (std::size_t i = 0; i < split->groups.size(); ++i)
            {
                std::cout << (i ? ", " : "") << "{\"paths\": " << list(split->groups[i].paths)
                          << ", \"reason\": " << jsonString(split->groups[i].reason)
                          << ", \"only_tests\": " << (split->groups[i].onlyTests ? "true" : "false") << "}";
            }
            std::cout << "], \"unassigned\": " << list(split->unassigned) << ", \"not_shown\": " << list(split->notShown) << "}\n";
            return 0;
        }
        std::vector<std::string> paths;
        for (const auto& file : pack->files) paths.push_back(file.path);
        const auto profile = gf::ai::bl::CommitStyleService(executor).profile(
            request.repository, splitBase.empty() ? splitFor + "^" : splitBase, paths);
        if (!profile)
        {
            std::cerr << "Error: " << profile.error().message << "\n";
            return 1;
        }
        const auto prompt = bl::CommitSplitter::buildPrompt(*pack, *profile, note, "auto");
        const auto body = bl::ProviderProtocol::body(gf::ai::bo::ProviderKind::OpenAiCompatible, model, prompt,
                                                     bl::CommitSplitter::kMaxAnswerTokens);
        std::cout << "{\"body\": " << jsonString(body) << ",\n \"files\": " << files
                  << ",\n \"estimated_tokens\": " << pack->estimatedTokens
                  << ",\n \"extra_context\": " << bl::CommitSplitter::extraContextTokens(*pack)
                  << ",\n \"grammar\": " << jsonString(bl::CommitSplitter::grammar(*pack)) << "}\n";
        return 0;
    }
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
        if (requestMode && !digest.empty())
        {
            namespace bl = gf::ai::bl;
            const auto plan = bl::CommitDigest::plan(*pack);
            const auto strings = [](const std::vector<std::string>& list)
            {
                std::string out = "[";
                for (std::size_t i = 0; i < list.size(); ++i) out += (i ? ", " : "") + jsonString(list[i]);
                return out + "]";
            };
            if (digest == "plan")
            {
                std::cout << "{\"applies\": " << (bl::CommitDigest::applies(*pack, plan) ? "true" : "false")
                          << ",\n \"grammar\": " << jsonString(bl::CommitDigest::partGrammar())
                          << ",\n \"catalogs\": " << strings(plan.catalogLines) << ",\n \"parts\": [";
                for (std::size_t i = 0; i < plan.parts.size(); ++i)
                {
                    const auto prompt = bl::CommitDigest::partPrompt(*pack, plan, i, note);
                    std::vector<std::string> files;
                    for (const auto f : plan.parts[i].files) files.push_back(pack->files[f].path);
                    std::cout << (i ? ",\n  " : "\n  ") << "{\"files\": " << strings(files)
                              << ", \"estimated_tokens\": " << plan.parts[i].estimatedTokens
                              << ", \"system\": " << jsonString(prompt.system) << ", \"user\": " << jsonString(prompt.user) << "}";
                }
                std::cout << "]}\n";
                return 0;
            }
            std::ifstream in(digest, std::ios::binary);
            const std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            std::vector<std::vector<std::string>> summaries;
            std::size_t start = 0;
            for (std::size_t i = 0; i < plan.parts.size(); ++i)
            {
                const auto end = all.find("\n\x1e\n", start);
                const std::string answer = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
                summaries.push_back(bl::CommitDigest::parsePart(answer, *pack, plan.parts[i]));
                start = end == std::string::npos ? all.size() : end + 3;
            }
            const auto prompt = bl::CommitDigest::finalPrompt(*pack, plan, summaries, *profile, note, "auto");
            std::cout << "{\"summaries\": [";
            for (std::size_t i = 0; i < summaries.size(); ++i) std::cout << (i ? ", " : "") << strings(summaries[i]);
            std::cout << "],\n \"system\": " << jsonString(prompt.system) << ",\n \"user\": " << jsonString(prompt.user)
                      << ",\n \"grammar\": " << jsonString(bl::CommitDigest::messageGrammar(*profile)) << "}\n";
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
