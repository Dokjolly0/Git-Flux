#include "core/modules/ai/bl/evidence_selector.hpp"

#include "core/modules/ai/bl/token_estimator.hpp"

#include <algorithm>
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
                                              const std::size_t budgetTokens)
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

        bool full = left <= 3;
        for (std::size_t round = 0; round < rounds && !full; ++round)
        {
            for (std::size_t i = 0; i < candidates.size() && i < files.size() && !full; ++i)
            {
                if (files[i].kind != bo::EvidencePathKind::Evidence || round >= candidates[i].size()) continue;
                const auto& excerpt = candidates[i][round];
                const bool first = selected[i].empty();
                const std::string piece = (first ? files[i].displayPath : std::string("--")) + "\n" + excerpt.text + "\n";
                const std::size_t size = TokenEstimator::estimate(piece);
                if (size <= left)
                {
                    left -= size;
                    if (first) fileOrder.push_back(i);
                    selected[i].push_back(&excerpt);
                }
                full = left <= 3;
            }
        }

        for (const std::size_t i : fileOrder)
        {
            for (const auto* excerpt : selected[i]) pack.excerpts.push_back(*excerpt);
        }
        pack.files = std::move(files);

        // Pieces are estimated one by one: drop the last excerpts if the joined text estimates higher
        pack.estimatedTokens = TokenEstimator::estimate(pack.render());
        while (pack.estimatedTokens > budgetTokens && !pack.excerpts.empty())
        {
            pack.excerpts.pop_back();
            pack.estimatedTokens = TokenEstimator::estimate(pack.render());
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
