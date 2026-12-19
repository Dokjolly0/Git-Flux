#include "core/modules/ai/bl/evidence_selector.hpp"

#include "core/modules/ai/bl/token_estimator.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <map>
#include <string_view>
#include <utility>

namespace gf::ai::bl
{
    namespace
    {
        constexpr std::size_t kSummaryFolders = 8;
        constexpr std::size_t kSummaryFilesPerFolder = 3;

        /// Documentation in prose: Markdown, reStructuredText, AsciiDoc, plain text.
        [[nodiscard]] bool isProse(const std::string_view path)
        {
            const std::size_t dot = path.rfind('.');
            if (dot == std::string_view::npos || path.find('/', dot) != std::string_view::npos) return false;
            std::string ext(path.substr(dot + 1));
            std::ranges::transform(ext, ext.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return ext == "md" || ext == "markdown" || ext == "rst" || ext == "adoc" || ext == "txt";
        }

        [[nodiscard]] std::string count(const std::optional<std::uint64_t>& value)
        {
            return value ? std::to_string(*value) : std::string("-");
        }

        [[nodiscard]] std::string excludedNote(const std::size_t excluded)
        {
            if (excluded == 0) return {};
            return excluded == 1 ? std::string("1 file excluded\n") : std::format("{} files excluded\n", excluded);
        }

        /// Totals, then the busiest top-level folders (root files form the "." group) and their busiest files,
        /// adding lines only while the whole stays within `maxTokens`.
        [[nodiscard]] std::string summary(const std::vector<const bo::ChangedFile*>& shown, const std::size_t excluded,
                                          const std::size_t maxTokens)
        {
            std::uint64_t lines = 0;
            std::map<std::string, std::vector<const bo::ChangedFile*>> folders;
            for (const auto* file : shown)
            {
                lines += file->changedLines();
                const std::size_t slash = file->path.find('/');
                folders[slash == std::string::npos ? std::string(".") : file->path.substr(0, slash)].push_back(file);
            }
            std::string out = std::format("{} files, {} lines\n", shown.size(), lines) + excludedNote(excluded);

            const auto churn = [](const std::vector<const bo::ChangedFile*>& entries)
            {
                std::uint64_t total = 0;
                for (const auto* file : entries) total += file->changedLines();
                return total;
            };
            std::vector<std::pair<std::string, std::vector<const bo::ChangedFile*>>> ranked(folders.begin(), folders.end());
            std::ranges::stable_sort(ranked, [&churn](const auto& a, const auto& b) { return churn(a.second) > churn(b.second); });
            if (ranked.size() > kSummaryFolders) ranked.resize(kSummaryFolders);

            for (auto& [folder, entries] : ranked)
            {
                std::string block = std::format("{} {} files {} lines\n", folder, entries.size(), churn(entries));
                std::ranges::stable_sort(entries, [](const auto* a, const auto* b) { return a->changedLines() > b->changedLines(); });
                for (std::size_t i = 0; i < entries.size() && i < kSummaryFilesPerFolder; ++i)
                {
                    block += std::format("{} {}\n", entries[i]->changedLines(), entries[i]->displayPath);
                }
                if (TokenEstimator::estimate(out + block) > maxTokens) break;
                out += block;
            }
            return out;
        }
    } // namespace

    std::string EvidenceSelector::header(const std::vector<bo::ChangedFile>& files, const std::size_t budgetTokens,
                                         bool& summarized)
    {
        std::vector<const bo::ChangedFile*> shown;
        std::size_t excluded = 0;
        std::string listing;
        for (const auto& file : files)
        {
            if (file.kind == bo::EvidencePathKind::Excluded)
            {
                ++excluded;
                continue;
            }
            shown.push_back(&file);
            listing += std::format("{}\t{}\t{}\n", count(file.added), count(file.removed), file.displayPath);
        }
        listing += excludedNote(excluded);
        summarized = TokenEstimator::estimate(listing) > budgetTokens / 3;
        return summarized ? summary(shown, excluded, budgetTokens / 12) : listing;
    }

    bo::EvidencePack EvidenceSelector::select(std::vector<bo::ChangedFile> files,
                                              const std::vector<std::vector<bo::EvidenceExcerpt>>& candidates,
                                              const std::size_t budgetTokens, const std::vector<bo::ExcerptRef>& pinned)
    {
        bo::EvidencePack pack;
        pack.budgetTokens = budgetTokens;
        pack.header = header(files, budgetTokens, pack.coverage.inventorySummarized);
        pack.coverage.changedFiles = files.size();

        const std::size_t headerTokens = TokenEstimator::estimate(pack.header);
        std::size_t left = budgetTokens > headerTokens ? budgetTokens - headerTokens : 0;

        // Selected excerpts per file, files in the order of their first selected excerpt
        std::vector<std::size_t> fileOrder;
        std::vector<std::vector<const bo::EvidenceExcerpt*>> selected(files.size());
        std::size_t rounds = 0;
        for (std::size_t i = 0; i < candidates.size() && i < files.size(); ++i)
        {
            if (files[i].kind != bo::EvidencePathKind::Evidence) continue;
            rounds = std::max(rounds, candidates[i].size());
            pack.coverage.candidateExcerpts += candidates[i].size();
        }

        const auto isSelected = [&selected](const std::size_t file, const bo::EvidenceExcerpt& excerpt)
        {
            return std::ranges::find(selected[file], &excerpt) != selected[file].end();
        };
        // Keeps `excerpt` of file `i` if it fits; true when it was kept
        const auto take = [&](const std::size_t i, const bo::EvidenceExcerpt& excerpt)
        {
            const bool first = selected[i].empty();
            const std::string piece = (first ? files[i].displayPath : std::string("--")) + "\n" + excerpt.text + "\n";
            const std::size_t size = TokenEstimator::estimate(piece);
            if (size > left) return false;
            left -= size;
            if (first) fileOrder.push_back(i);
            selected[i].push_back(&excerpt);
            return true;
        };

        // The user's choices first
        for (const auto& ref : pinned)
        {
            for (std::size_t i = 0; i < candidates.size() && i < files.size(); ++i)
            {
                if (files[i].kind != bo::EvidencePathKind::Evidence || files[i].displayPath != ref.path) continue;
                const auto it = std::ranges::find_if(candidates[i], [&ref](const auto& e) { return e.id == ref.id; });
                if (it != candidates[i].end() && !isSelected(i, *it) && take(i, *it)) pack.pinned.push_back(ref);
            }
        }

        bool full = left <= 3;
        for (std::size_t round = 0; round < rounds && !full; ++round)
        {
            for (std::size_t i = 0; i < candidates.size() && i < files.size() && !full; ++i)
            {
                if (files[i].kind != bo::EvidencePathKind::Evidence || round >= candidates[i].size()) continue;
                const auto& excerpt = candidates[i][round];
                if (!isSelected(i, excerpt)) take(i, excerpt);
                full = left <= 3;
            }
        }

        // Prose after code (task 7.9): a document often says what earlier commits did, and the 8B model, reading it
        // first, credited the commit with it. Code first also makes the trim below drop prose before code.
        const auto prose = [&files](const std::size_t i) { return isProse(files[i].path); };
        if (!std::ranges::all_of(fileOrder, prose)) std::ranges::stable_partition(fileOrder, [&prose](const std::size_t i) { return !prose(i); });

        // Grouped by file in the order of the first selection; within a file, in diff order
        for (const std::size_t i : fileOrder)
        {
            auto group = selected[i];
            std::ranges::sort(group, [](const auto* a, const auto* b) { return a->id < b->id; });
            for (const auto* excerpt : group) pack.excerpts.push_back(*excerpt);
        }
        pack.files = std::move(files);

        // Pieces are estimated one by one: drop the last excerpts if the joined text estimates higher
        pack.estimatedTokens = TokenEstimator::estimate(pack.render());
        while (pack.estimatedTokens > budgetTokens && !pack.excerpts.empty())
        {
            pack.excerpts.pop_back();
            pack.estimatedTokens = TokenEstimator::estimate(pack.render());
        }
        std::erase_if(pack.pinned, [&pack](const bo::ExcerptRef& ref)
        {
            return std::ranges::none_of(pack.excerpts, [&](const auto& e)
            {
                return e.id == ref.id && pack.files[e.fileIndex].displayPath == ref.path;
            });
        });
        for (std::size_t i = 0; i < candidates.size() && i < pack.files.size(); ++i)
        {
            if (pack.files[i].kind != bo::EvidencePathKind::Evidence) continue;
            for (const auto& excerpt : candidates[i])
            {
                const bool kept = std::ranges::any_of(pack.excerpts, [&](const auto& e)
                {
                    return e.fileIndex == i && e.id == excerpt.id;
                });
                if (!kept) pack.omittedExcerpts.push_back(excerpt);
            }
        }

        pack.coverage.selectedExcerpts = pack.excerpts.size();
        for (std::size_t i = 0; i < pack.files.size(); ++i)
        {
            const bool withExcerpts = std::ranges::any_of(pack.excerpts, [i](const auto& e) { return e.fileIndex == i; });
            if (pack.files[i].kind == bo::EvidencePathKind::Excluded) ++pack.coverage.excludedFiles;
            else if (withExcerpts) ++pack.coverage.filesWithExcerpts;
            else ++pack.coverage.metadataOnlyFiles;
        }
        return pack;
    }
} // namespace gf::ai::bl
