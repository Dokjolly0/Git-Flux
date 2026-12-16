#pragma once

#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/secret_check.hpp"
#include "core/modules/plugins/bl/secret_scan_service.hpp"
#include "core/modules/plugins/bo/secret_scan.hpp"

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// Secret scan before an external send, through the Gitleaks plugin when it is installed and enabled.
    /// GitFlux adds no detector of its own besides the name rules of EvidencePathPolicy.
    ///
    /// - Scanner available: what the pack was read from is scanned with redaction on: the staged changes, the
    ///   worktree (a hunk not staged) or the pack's commits (`git log` of base..head). Only findings on lines of the
    ///   selected excerpts count; for commits, any finding in a file with excerpts, since later commits move lines. Any such finding blocks the send until the user accepts exactly those
    ///   findings for exactly that content ("Send anyway").
    /// - Scanner absent or disabled: not scanned, not blocked; the preview must say so.
    /// - Scan failed: blocked, without "Send anyway".
    ///
    /// A check belongs to one content (`contentKey`: pack fingerprint, rendered text and note). When the staging,
    /// the selection or the note change, the caller scans again. Local inference never needs this check.
    class EvidenceSecretGate
    {
    public:
        /// `scanner` may be null (no plugin support at all).
        explicit EvidenceSecretGate(const plugins::bl::SecretScanService* scanner) noexcept;

        [[nodiscard]] bo::SecretCheck check(const std::filesystem::path& repository, const bo::EvidencePack& pack,
                                            std::string_view note, std::stop_token stopToken = {}) const;

        /// Identity of what would be sent.
        [[nodiscard]] static std::string contentKey(const bo::EvidencePack& pack, std::string_view note);

        /// Findings that fall on the new-side lines of the pack's excerpts, in pack order.
        [[nodiscard]] static std::vector<bo::SecretFindingRef>
        findingsInPack(const bo::EvidencePack& pack, const std::vector<plugins::bo::SecretFinding>& findings);

        /// The override "Send anyway" records for `check` (only meaningful when it is Blocked).
        [[nodiscard]] static bo::SecretOverride acknowledge(const bo::SecretCheck& check);

        /// Whether `check` lets the content of `currentKey` be sent, given the user's override if any.
        [[nodiscard]] static bool allowsSend(const bo::SecretCheck& check, std::string_view currentKey,
                                             const std::optional<bo::SecretOverride>& override = std::nullopt);

    private:
        const plugins::bl::SecretScanService* scanner_;
    };
} // namespace gf::ai::bl
