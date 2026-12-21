#include "core/modules/ai/bl/evidence_secret_gate.hpp"

#include <algorithm>
#include <cstdint>
#include <format>

namespace gf::ai::bl
{
    namespace
    {
        void mix(std::uint64_t& hash, const std::string_view bytes) noexcept
        {
            for (const char c : bytes)
            {
                hash ^= static_cast<unsigned char>(c);
                hash *= 0x100000001b3ULL;
            }
            hash ^= 0xffU;
            hash *= 0x100000001b3ULL;
        }
    } // namespace

    EvidenceSecretGate::EvidenceSecretGate(const plugins::bl::SecretScanService* scanner) noexcept
        : scanner_(scanner)
    {
    }

    std::string EvidenceSecretGate::contentKey(const bo::EvidencePack& pack, const std::string_view note)
    {
        std::uint64_t hash = 0xcbf29ce484222325ULL;
        mix(hash, pack.fingerprint);
        mix(hash, pack.render());
        mix(hash, note);
        return std::format("{:016x}", hash);
    }

    std::vector<bo::SecretFindingRef>
    EvidenceSecretGate::findingsInPack(const bo::EvidencePack& pack, const std::vector<plugins::bo::SecretFinding>& findings)
    {
        std::vector<bo::SecretFindingRef> result;
        for (const auto& excerpt : pack.excerpts)
        {
            if (excerpt.addedLines == 0 || excerpt.fileIndex >= pack.files.size()) continue;
            const auto& file = pack.files[excerpt.fileIndex];
            if (pack.source == bo::EvidencePack::Source::Commits)
            {
                // A finding in history carries the line of the commit that added it, which later commits of a range
                // (or the other side of a merge) may have moved: any finding in a file with excerpts counts
                for (const auto& finding : findings)
                {
                    if (finding.file != file.path) continue;
                    const std::uint64_t end = std::max(finding.startLine, finding.endLine);
                    bo::SecretFindingRef ref{.path = finding.file, .startLine = finding.startLine, .endLine = end,
                                             .ruleId = finding.ruleId, .description = finding.description};
                    if (std::ranges::find(result, ref) == result.end()) result.push_back(std::move(ref));
                }
                continue;
            }
            const std::uint64_t first = excerpt.newLine;
            const std::uint64_t last = first + excerpt.addedLines - 1;
            for (const auto& finding : findings)
            {
                const std::uint64_t end = std::max(finding.startLine, finding.endLine);
                if (finding.file != file.path || finding.startLine > last || end < first) continue;
                bo::SecretFindingRef ref{.path = finding.file, .startLine = finding.startLine, .endLine = end,
                                         .ruleId = finding.ruleId, .description = finding.description};
                if (std::ranges::find(result, ref) == result.end()) result.push_back(std::move(ref));
            }
        }
        return result;
    }

    bo::SecretCheck EvidenceSecretGate::check(const std::filesystem::path& repository, const bo::EvidencePack& pack,
                                              const std::string_view note, const std::stop_token stopToken) const
    {
        bo::SecretCheck result;
        result.contentKey = contentKey(pack, note);
        if (!scanner_) return result;

        const auto available = scanner_->isAvailable();
        if (!available || !*available) return result; // absent or disabled: not scanned, not blocked

        // The scan reads what the pack was read from: the staging, the worktree, or the commits of the pack
        plugins::bo::SecretScanOptions options;
        options.redactSecrets = true;
        switch (pack.source)
        {
        case bo::EvidencePack::Source::Staged: options.scope = plugins::bo::SecretScanScope::Staged; break;
        case bo::EvidencePack::Source::Worktree: options.scope = plugins::bo::SecretScanScope::WorkingTree; break;
        case bo::EvidencePack::Source::Commits:
            options.scope = plugins::bo::SecretScanScope::GitHistory;
            options.revisions = pack.base.empty() ? "-1 " + pack.head : pack.base + ".." + pack.head;
            break;
        }
        const auto report = scanner_->scanRepository(repository, options, stopToken);
        if (!report)
        {
            result.state = bo::SecretCheck::State::Failed;
            result.message = report.error().message;
            return result;
        }
        result.findings = findingsInPack(pack, report->findings);
        result.state = result.findings.empty() ? bo::SecretCheck::State::Clear : bo::SecretCheck::State::Blocked;
        return result;
    }

    bo::SecretOverride EvidenceSecretGate::acknowledge(const bo::SecretCheck& check)
    {
        return bo::SecretOverride{.contentKey = check.contentKey, .acknowledged = check.findings};
    }

    bool EvidenceSecretGate::allowsSend(const bo::SecretCheck& check, const std::string_view currentKey,
                                        const std::optional<bo::SecretOverride>& override)
    {
        if (check.contentKey != currentKey) return false; // stale: scan again
        switch (check.state)
        {
        case bo::SecretCheck::State::NotScanned:
        case bo::SecretCheck::State::Clear: return true;
        case bo::SecretCheck::State::Failed: return false;
        case bo::SecretCheck::State::Blocked:
            return override && override->contentKey == check.contentKey && override->acknowledged == check.findings;
        }
        return false;
    }
} // namespace gf::ai::bl
