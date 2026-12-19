#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bo
{
    enum class SecretScanScope
    {
        Staged,
        WorkingTree,
        GitHistory
    };

    [[nodiscard]] constexpr std::string_view toCode(const SecretScanScope scope) noexcept
    {
        switch (scope)
        {
        case SecretScanScope::Staged: return "staged";
        case SecretScanScope::WorkingTree: return "working_tree";
        case SecretScanScope::GitHistory: return "git_history";
        }
        return "working_tree";
    }

    [[nodiscard]] inline std::optional<SecretScanScope> parseSecretScanScope(const std::string_view text) noexcept
    {
        if (text == "staged") return SecretScanScope::Staged;
        if (text == "working_tree") return SecretScanScope::WorkingTree;
        if (text == "git_history") return SecretScanScope::GitHistory;
        return std::nullopt;
    }

    struct SecretScanProgress
    {
        std::string message;
    };

    using SecretScanProgressCallback = std::function<void(const SecretScanProgress&)>;

    struct SecretScanOptions
    {
        SecretScanScope scope = SecretScanScope::WorkingTree;
        bool redactSecrets = true;
        bool respectGitIgnore = true;  // WorkingTree only: skip .gitignore paths and .git/
        int maxTargetMegabytes = 5;    // 0 = unlimited per-file size
        int historyCommitLimit = 500;  // GitHistory only: 0 = scan entire commit history
        /// GitHistory only: the commits to scan instead of the history, "<base>..<head>" or "-1 <commit>" with
        /// hexadecimal ids (anything else is refused). Used by the AI secret check (task 7b.2/7b.3).
        std::string revisions{};
        int timeoutSeconds = 300;      // clamped to [30, 1800]
        int maxCpuThreads = 0;         // 0 = auto-throttle to max(1, hw_threads / 2) via GOMAXPROCS

        [[nodiscard]] bool operator==(const SecretScanOptions&) const = default;
    };

    struct SecretFinding
    {
        std::string ruleId;
        std::string description;
        std::string file;
        std::uint64_t startLine = 0;
        std::uint64_t endLine = 0;
        std::string secretPreview; // redacted / masked by default
        std::string commit;
        std::string author;
        std::string date;
        double entropy = 0.0;
        std::string matchedText; // The scan's source excerpt, with the detected value masked by default

        [[nodiscard]] bool operator==(const SecretFinding&) const = default;
    };

    struct SecretScanReport
    {
        std::string repositoryPath;
        std::string providerPluginId;
        std::string providerVersion;
        SecretScanScope scope = SecretScanScope::WorkingTree;
        std::int64_t elapsedMs = 0;
        std::vector<SecretFinding> findings;
    };
} // namespace gf::plugins::bo
