#include "core/modules/ai/bl/staged_evidence_service.hpp"

#include "core/modules/ai/bl/evidence_diff_parser.hpp"
#include "core/modules/ai/bl/evidence_path_policy.hpp"
#include "core/modules/ai/bl/evidence_selector.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::ai::bl
{
    namespace
    {
        using Kind = bo::EvidenceError::Kind;

        /// Neutralize the user's diff configuration and anything that could run code or reach a remote.
        const std::vector<std::string> kConfig{
            "-c", "core.fsmonitor=false", "-c", "diff.noprefix=false", "-c", "diff.mnemonicPrefix=false",
            "-c", "diff.relative=false",
        };
        const std::vector<std::string> kDiffOptions{
            "--no-color", "--no-ext-diff", "--no-textconv", "--find-renames=50%", "--diff-algorithm=myers", "--abbrev=7",
        };

        [[nodiscard]] bo::EvidenceError error(const Kind kind, std::string message)
        {
            return bo::EvidenceError{.kind = kind, .message = std::move(message)};
        }

        /// FNV-1a, 64 bits: an identity of the bytes read, not a security measure.
        void mix(std::uint64_t& hash, const std::string_view bytes) noexcept
        {
            for (const char c : bytes)
            {
                hash ^= static_cast<unsigned char>(c);
                hash *= 0x100000001b3ULL;
            }
            hash ^= 0xffU; // field separator
            hash *= 0x100000001b3ULL;
        }

        class GitReader
        {
        public:
            GitReader(git::ports::IGitCommandExecutor& git, const bo::EvidenceRequest& request, const std::stop_token stop)
                : git_(git), request_(request), stop_(stop)
            {
            }

            /// Arguments of one diff of the request's change, `extra` placed before the revision.
            [[nodiscard]] std::vector<std::string> diff(std::initializer_list<std::string_view> extra) const
            {
                std::vector<std::string> args = kConfig;
                if (request_.commit.empty())
                {
                    args.insert(args.end(), {"diff", "--cached"});
                }
                else
                {
                    args.insert(args.end(), {"diff-tree", "--root", "--no-commit-id", "-r"});
                }
                args.insert(args.end(), kDiffOptions.begin(), kDiffOptions.end());
                for (const auto option : extra) args.emplace_back(option);
                if (!request_.commit.empty()) args.push_back(request_.commit);
                args.emplace_back("--");
                return args;
            }

            /// Runs git and returns its whole output (small outputs only).
            [[nodiscard]] std::expected<git::bo::GitProcessResult, bo::EvidenceError> run(std::vector<std::string> args) const
            {
                return execute(std::move(args), {}, stop_);
            }

            /// Streams the output to `onChunk`; `cap` stops git when the output passes `limit` bytes.
            [[nodiscard]] std::expected<std::string, bo::EvidenceError>
            readCapped(std::vector<std::string> args, const std::size_t limit, bool& overLimit) const
            {
                std::string out;
                std::stop_source cap;
                std::stop_callback forward(stop_, [&cap] { cap.request_stop(); });
                overLimit = false;
                auto result = execute(std::move(args), [&](const std::string_view chunk)
                {
                    if (overLimit) return;
                    if (out.size() + chunk.size() > limit)
                    {
                        overLimit = true;
                        cap.request_stop();
                        return;
                    }
                    out.append(chunk);
                }, cap.get_token());
                if (overLimit) return std::string{};
                if (!result) return std::unexpected(result.error());
                return out;
            }

        private:
            [[nodiscard]] std::expected<git::bo::GitProcessResult, bo::EvidenceError>
            execute(std::vector<std::string> args, std::function<void(std::string_view)> onChunk,
                    const std::stop_token stop) const
            {
                git::bo::GitCommand command{
                    .args = std::move(args),
                    .workingDirectory = request_.repository,
                    .lockPolicy = git::bo::GitLockPolicy::NoOptionalLocks,
                    .timeout = request_.limits.gitTimeout,
                    .extraEnvironment = {{"GIT_NO_LAZY_FETCH", "1"}, {"GIT_TERMINAL_PROMPT", "0"}},
                };
                if (onChunk)
                {
                    command.onStdoutChunk = std::move(onChunk);
                    command.captureStdout = false;
                }
                auto result = git_.execute(command, stop);
                if (stop_.stop_requested()) return std::unexpected(error(Kind::Cancelled, "Cancelled."));
                if (!result)
                {
                    return std::unexpected(error(
                        result.error().kind == git::bo::GitErrorKind::Cancelled ? Kind::Cancelled : Kind::GitFailed,
                        result.error().message));
                }
                if (result->cancelled && !onChunk) return std::unexpected(error(Kind::Cancelled, "Cancelled."));
                if (result->timedOut) return std::unexpected(error(Kind::GitFailed, "Git timed out."));
                if (result->exitCode != 0 && !result->cancelled)
                {
                    std::string details(core::trim(result->stderrBytes));
                    if (details.size() > 1000) details = details.substr(0, 1000);
                    return std::unexpected(error(Kind::GitFailed, details.empty() ? "Git failed." : details));
                }
                return std::move(*result);
            }

            git::ports::IGitCommandExecutor& git_;
            const bo::EvidenceRequest& request_;
            std::stop_token stop_;
        };

        /// HEAD (absent before the first commit) and the raw staged diff.
        [[nodiscard]] std::expected<std::string, bo::EvidenceError>
        stagedFingerprint(const GitReader& reader, std::vector<RawDiffEntry>* entries)
        {
            std::vector<std::string> head = kConfig;
            head.insert(head.end(), {"rev-parse", "--verify", "--quiet", "HEAD^{commit}"});
            auto headResult = reader.run(std::move(head));
            // Exit code 1 without output: no commit yet. Any other failure is reported by run().
            if (!headResult && headResult.error().kind != Kind::GitFailed) return std::unexpected(headResult.error());
            const std::string headId = headResult ? std::string(core::trim(headResult->stdoutBytes)) : std::string();

            auto raw = reader.run(reader.diff({"--raw", "-z", "--no-abbrev"}));
            if (!raw) return std::unexpected(raw.error());
            if (entries)
            {
                auto parsed = EvidenceDiffParser::parseRaw(raw->stdoutBytes);
                if (!parsed) return std::unexpected(error(Kind::GitFailed, parsed.error()));
                *entries = std::move(*parsed);
            }
            std::uint64_t hash = 0xcbf29ce484222325ULL;
            mix(hash, headId);
            mix(hash, raw->stdoutBytes);
            return std::format("{:016x}", hash);
        }
    } // namespace

    StagedEvidenceService::StagedEvidenceService(git::ports::IGitCommandExecutor& git) noexcept
        : git_(git)
    {
    }

    std::expected<bo::EvidencePack, bo::EvidenceError>
    StagedEvidenceService::build(const bo::EvidenceRequest& request, const std::stop_token stopToken) const
    {
        const GitReader reader(git_, request, stopToken);
        const bool staged = request.commit.empty();

        // 1. Identity of the change
        std::string fingerprint = request.commit;
        if (staged)
        {
            std::vector<RawDiffEntry> entries;
            auto before = stagedFingerprint(reader, &entries);
            if (!before) return std::unexpected(before.error());
            if (entries.empty()) return std::unexpected(error(Kind::NothingStaged, "Nothing is staged."));
            if (std::ranges::any_of(entries, [](const auto& e) { return e.status == 'U'; }))
            {
                return std::unexpected(error(Kind::UnresolvedConflicts, "The staged changes contain unresolved conflicts."));
            }
            fingerprint = std::move(*before);
        }

        // 2. Inventory
        auto numstat = reader.run(reader.diff({"--numstat", "-z"}));
        if (!numstat) return std::unexpected(numstat.error());
        auto files = EvidenceDiffParser::parseNumstat(numstat->stdoutBytes);
        if (!files) return std::unexpected(error(Kind::GitFailed, files.error()));
        if (staged && files->empty()) return std::unexpected(error(Kind::NothingStaged, "Nothing is staged."));
        std::uint64_t changedLines = 0;
        for (auto& file : *files)
        {
            file.kind = EvidencePathPolicy::classify(file);
            changedLines += file.changedLines();
        }

        // 3. Patch, unless the change is too large to read
        std::vector<std::vector<bo::EvidenceExcerpt>> candidates(files->size());
        bool massChange = files->size() > request.limits.maxFiles || changedLines > request.limits.maxChangedLines;
        if (!massChange)
        {
            bool overLimit = false;
            auto patch = reader.readCapped(reader.diff({"-p", "-U3"}), request.limits.maxPatchBytes, overLimit);
            if (!patch) return std::unexpected(patch.error());
            massChange = overLimit;
            if (!massChange)
            {
                const auto sections = EvidenceDiffParser::splitSections(*patch);
                if (sections.size() != files->size())
                {
                    return std::unexpected(error(Kind::GitFailed, "The patch and the inventory list different files."));
                }
                for (std::size_t i = 0; i < sections.size(); ++i)
                {
                    if ((*files)[i].kind == bo::EvidencePathKind::Evidence)
                    {
                        candidates[i] = EvidenceDiffParser::excerpts(sections[i], i);
                    }
                }
            }
        }
        if (massChange)
        {
            for (auto& list : candidates) list.clear();
        }

        // 4. The change must not have moved while it was read
        if (staged)
        {
            auto after = stagedFingerprint(reader, nullptr);
            if (!after) return std::unexpected(after.error());
            if (*after != fingerprint)
            {
                return std::unexpected(error(Kind::StagingChanged, "The staged changes changed while they were read."));
            }
        }

        auto pack = EvidenceSelector::select(std::move(*files), candidates, request.budgetTokens, request.pinned);
        pack.fingerprint = std::move(fingerprint);
        pack.coverage.massChange = massChange;
        return pack;
    }
} // namespace gf::ai::bl
