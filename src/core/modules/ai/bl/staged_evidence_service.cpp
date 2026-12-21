#include "core/modules/ai/bl/staged_evidence_service.hpp"

#include "core/modules/ai/bl/evidence_diff_parser.hpp"
#include "core/modules/ai/bl/evidence_path_policy.hpp"
#include "core/modules/ai/bl/evidence_selector.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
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

            /// Arguments of one diff of the request's change, `extra` placed before the revisions. `parent` is the
            /// resolved parent of a commit (empty for a root commit).
            [[nodiscard]] std::vector<std::string> diff(std::initializer_list<std::string_view> extra,
                                                        const std::string& parent = {}) const
            {
                std::vector<std::string> args = kConfig;
                if (!request_.commit.empty())
                {
                    args.insert(args.end(), {"diff-tree", "--root", "--no-commit-id", "-r"});
                }
                else if (request_.unstaged)
                {
                    args.emplace_back("diff");
                }
                else
                {
                    args.insert(args.end(), {"diff", "--cached"});
                }
                args.insert(args.end(), kDiffOptions.begin(), kDiffOptions.end());
                for (const auto option : extra) args.emplace_back(option);
                if (!request_.commit.empty())
                {
                    if (!parent.empty()) args.push_back(parent);
                    args.push_back(request_.commit);
                }
                args.emplace_back("--");
                // Literal pathspecs: a file name is never read as a pattern or as magic
                for (const auto& path : request_.paths) args.push_back(":(literal)" + path);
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

        /// An object id as GitFlux passes it: hexadecimal only, so it can never be read as an option or a range.
        [[nodiscard]] bool isObjectId(const std::string_view id) noexcept
        {
            return id.size() >= 4 && id.size() <= 64
                && std::ranges::all_of(id, [](const char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
        }

        /// `commit` and its parents, full ids: `rev-list --parents -n 1`.
        [[nodiscard]] std::expected<std::vector<std::string>, bo::EvidenceError>
        commitWithParents(const GitReader& reader, const std::string& commit)
        {
            if (!isObjectId(commit)) return std::unexpected(error(Kind::SelectionNotFound, "Not a commit id."));
            std::vector<std::string> args = kConfig;
            args.insert(args.end(), {"rev-list", "--parents", "-n", "1", commit + "^{commit}", "--"});
            auto result = reader.run(std::move(args));
            if (!result)
            {
                if (result.error().kind == Kind::GitFailed) return std::unexpected(error(Kind::SelectionNotFound, result.error().message));
                return std::unexpected(result.error());
            }
            std::vector<std::string> ids;
            std::string_view rest = core::trim(result->stdoutBytes);
            while (!rest.empty())
            {
                const auto space = rest.find(' ');
                const auto word = rest.substr(0, space);
                if (!word.empty()) ids.emplace_back(word);
                if (space == std::string_view::npos) break;
                rest.remove_prefix(space + 1);
            }
            if (ids.empty() || !std::ranges::all_of(ids, isObjectId))
            {
                return std::unexpected(error(Kind::SelectionNotFound, "The commit was not found."));
            }
            return ids;
        }

        /// The full id of a commit given by id. SelectionNotFound when there is none.
        [[nodiscard]] std::expected<std::string, bo::EvidenceError> resolveCommit(const GitReader& reader, const std::string& id)
        {
            if (!isObjectId(id)) return std::unexpected(error(Kind::SelectionNotFound, "Not a commit id."));
            auto ids = commitWithParents(reader, id);
            if (!ids) return std::unexpected(ids.error());
            return (*ids)[0];
        }

        /// Whether `ancestor` is `commit` or one of its ancestors (both full ids).
        [[nodiscard]] bool isAncestor(const GitReader& reader, const std::string& ancestor, const std::string& commit)
        {
            std::vector<std::string> args = kConfig;
            args.insert(args.end(), {"merge-base", "--is-ancestor", ancestor, commit});
            return reader.run(std::move(args)).has_value(); // exit code 1: not an ancestor
        }

        /// A branch name GitFlux passes to git as refs/heads/<name>: never an option, a range or a revision
        /// expression. Git's own rules are stricter; a name they reject is simply not found.
        [[nodiscard]] bool isPlainBranchName(const std::string_view name) noexcept
        {
            if (name.empty() || name.size() > 255 || name.starts_with('-') || name.starts_with('/') || name.ends_with('/')
                || name.ends_with(".lock") || name.find("..") != std::string_view::npos
                || name.find("@{") != std::string_view::npos || name.find("//") != std::string_view::npos)
            {
                return false;
            }
            return std::ranges::none_of(name, [](const char c)
            {
                const auto u = static_cast<unsigned char>(c);
                return u < 0x20 || u == 0x7f || c == ' ' || c == '~' || c == '^' || c == ':' || c == '?' || c == '*'
                    || c == '[' || c == '\\';
            });
        }

        /// Splits `text` at `separator`, dropping empty pieces at the end.
        [[nodiscard]] std::vector<std::string_view> fields(const std::string_view text, const char separator)
        {
            std::vector<std::string_view> out;
            std::size_t start = 0;
            while (start <= text.size())
            {
                const auto end = text.find(separator, start);
                out.push_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
                if (end == std::string_view::npos) break;
                start = end + 1;
            }
            while (!out.empty() && out.back().empty()) out.pop_back();
            return out;
        }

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

    std::expected<std::vector<std::string>, bo::EvidenceError>
    StagedEvidenceService::parents(const std::filesystem::path& repository, const std::string& commit,
                                   const std::stop_token stopToken) const
    {
        bo::EvidenceRequest request;
        request.repository = repository;
        const GitReader reader(git_, request, stopToken);
        auto ids = commitWithParents(reader, commit);
        if (!ids) return std::unexpected(ids.error());
        ids->erase(ids->begin());
        return std::move(*ids);
    }

    std::expected<bo::RevisionRange, bo::EvidenceError>
    StagedEvidenceService::range(const std::filesystem::path& repository, const std::string& branch, const std::string& baseRef,
                                 const std::stop_token stopToken) const
    {
        bo::EvidenceRequest request;
        request.repository = repository;
        const GitReader reader(git_, request, stopToken);
        if (!isPlainBranchName(branch)) return std::unexpected(error(Kind::SelectionNotFound, "Not a branch name."));
        const std::string branchRef = "refs/heads/" + branch;

        // Every local branch and remote-tracking ref in one read: no fetch, no remote contacted
        std::vector<std::string> args = kConfig;
        args.insert(args.end(), {"for-each-ref",
                                 "--format=%(refname)%1f%(objectname)%1f%(symref)%1f%(upstream)%1f%(upstream:short)%1f%(upstream:remotename)",
                                 "refs/heads/", "refs/remotes/"});
        auto refs = reader.run(std::move(args));
        if (!refs) return std::unexpected(refs.error());

        struct Ref
        {
            std::string name;
            std::string id;
            std::string symref;
        };
        std::vector<Ref> all;
        bo::RevisionRange result;
        result.branch = branch;
        std::string upstreamRef;
        std::string upstreamRemote;
        for (const auto line : fields(refs->stdoutBytes, '\n'))
        {
            const auto parts = fields(line, '\x1f');
            if (parts.size() < 2) continue;
            Ref ref{.name = std::string(parts[0]), .id = std::string(parts[1]), .symref = parts.size() > 2 ? std::string(parts[2]) : ""};
            if (ref.name == branchRef)
            {
                result.head = ref.id;
                if (parts.size() > 3) upstreamRef = std::string(parts[3]);
                if (parts.size() > 4) result.upstreamName = std::string(parts[4]);
                if (parts.size() > 5) upstreamRemote = std::string(parts[5]);
            }
            all.push_back(std::move(ref));
        }
        if (result.head.empty() || !isObjectId(result.head))
        {
            return std::unexpected(error(Kind::SelectionNotFound, "The branch was not found."));
        }
        const auto find = [&all](const std::string_view name) -> const Ref*
        {
            const auto it = std::ranges::find_if(all, [name](const Ref& ref) { return ref.name == name; });
            return it == all.end() ? nullptr : &*it;
        };
        const auto shortName = [](const std::string_view ref)
        {
            for (const std::string_view prefix : {"refs/heads/", "refs/remotes/"})
            {
                if (ref.starts_with(prefix)) return std::string(ref.substr(prefix.size()));
            }
            return std::string(ref);
        };
        const auto add = [&result](bo::RangeBase::Kind kind, const Ref& ref, std::string name)
        {
            if (!isObjectId(ref.id)) return;
            if (std::ranges::any_of(result.bases, [&ref](const bo::RangeBase& b) { return b.ref == ref.name; })) return;
            result.bases.push_back(bo::RangeBase{.kind = kind, .ref = ref.name, .name = std::move(name), .id = ref.id});
        };

        // 1. The upstream, if its local copy exists
        if (upstreamRef.empty())
        {
            result.upstream = bo::RevisionRange::Upstream::NotSet;
            result.upstreamName.clear();
        }
        else if (const Ref* upstream = find(upstreamRef))
        {
            result.upstream = bo::RevisionRange::Upstream::Present;
            add(bo::RangeBase::Kind::Upstream, *upstream, result.upstreamName);
        }
        else
        {
            result.upstream = bo::RevisionRange::Upstream::NotFetched;
        }
        // 2. The remote's default branch, as last fetched: the upstream's remote, else origin
        const std::string remote = upstreamRemote.empty() || upstreamRemote == "." ? "origin" : upstreamRemote;
        const std::string remotePrefix = "refs/remotes/" + remote + "/";
        if (const Ref* head = find(remotePrefix + "HEAD"); head && head->symref.starts_with(remotePrefix))
        {
            if (const Ref* target = find(head->symref)) add(bo::RangeBase::Kind::RemoteDefault, *target, shortName(target->name));
        }
        else
        {
            for (const std::string_view name : {"main", "master"})
            {
                if (const Ref* target = find(remotePrefix + std::string(name)))
                {
                    add(bo::RangeBase::Kind::RemoteDefault, *target, shortName(target->name));
                    break;
                }
            }
        }
        // 3. The local main or master
        for (const std::string_view name : {"main", "master"})
        {
            if (name == branch) continue;
            if (const Ref* local = find("refs/heads/" + std::string(name)))
            {
                add(bo::RangeBase::Kind::LocalDefault, *local, std::string(name));
                break;
            }
        }
        if (result.bases.empty())
        {
            return std::unexpected(error(Kind::NoRangeBase, "No local revision to compare the branch with."));
        }
        if (!baseRef.empty())
        {
            const auto chosen = std::ranges::find_if(result.bases, [&baseRef](const bo::RangeBase& b) { return b.ref == baseRef; });
            if (chosen == result.bases.end()) return std::unexpected(error(Kind::SelectionNotFound, "Not a base of the branch."));
            result.chosen = static_cast<std::size_t>(chosen - result.bases.begin());
        }
        const auto& base = result.bases[result.chosen];

        // Where the branch left the base; the commits after it are the range
        std::vector<std::string> mergeBase = kConfig;
        mergeBase.insert(mergeBase.end(), {"merge-base", base.id, result.head});
        auto found = reader.run(std::move(mergeBase));
        if (!found)
        {
            if (found.error().kind != Kind::GitFailed) return std::unexpected(found.error());
            return std::unexpected(error(Kind::NoRangeBase, "The branch shares no history with the base."));
        }
        result.mergeBase = std::string(core::trim(found->stdoutBytes));
        if (!isObjectId(result.mergeBase)) return std::unexpected(error(Kind::NoRangeBase, "The branch shares no history with the base."));

        const std::string span = result.mergeBase + ".." + result.head;
        std::vector<std::string> count = kConfig;
        count.insert(count.end(), {"rev-list", "--count", span, "--"});
        auto counted = reader.run(std::move(count));
        if (!counted) return std::unexpected(counted.error());
        const std::string_view total = core::trim(counted->stdoutBytes);
        std::from_chars(total.data(), total.data() + total.size(), result.totalCommits);
        if (result.totalCommits == 0)
        {
            return std::unexpected(error(Kind::EmptyRange, "The branch has no commit after the base."));
        }

        // Subjects only, newest first from git, then oldest first
        std::vector<std::string> log = kConfig;
        log.insert(log.end(), {"-c", "log.showSignature=false", "log", "--no-color", "--no-decorate", "--no-show-signature",
                               "--format=%H%x1f%s%x1e", std::format("--max-count={}", bo::RevisionRange::kMaxListedCommits),
                               span, "--"});
        auto listed = reader.run(std::move(log));
        if (!listed) return std::unexpected(listed.error());
        for (auto record : fields(listed->stdoutBytes, '\x1e'))
        {
            record = core::trim(record);
            const auto parts = fields(record, '\x1f');
            if (parts.empty() || !isObjectId(parts[0])) continue;
            std::string subject(parts.size() > 1 ? parts[1] : std::string_view());
            if (subject.size() > 200) subject.resize(200);
            result.commits.push_back(bo::RangeCommit{.id = std::string(parts[0]), .subject = std::move(subject)});
        }
        std::ranges::reverse(result.commits);
        return result;
    }

    std::expected<bo::EvidencePack, bo::EvidenceError>
    StagedEvidenceService::build(const bo::EvidenceRequest& request, const std::stop_token stopToken) const
    {
        const GitReader reader(git_, request, stopToken);
        const bool commit = !request.commit.empty();
        const bool staged = !commit && !request.unstaged;
        const bool selection = request.hunk.has_value();
        if (request.unstaged && (commit || !selection || request.paths.empty()))
        {
            // The worktree is read only for a hunk the user chose, never as a whole
            return std::unexpected(error(Kind::GitFailed, "Changes that are not staged are read one chosen hunk at a time."));
        }
        if (!request.parent.empty() && !commit) return std::unexpected(error(Kind::GitFailed, "A parent needs a commit."));
        const bool range = !request.base.empty();
        if (range && (!commit || !request.parent.empty() || selection))
        {
            return std::unexpected(error(Kind::GitFailed, "A base needs a commit, and no parent or hunk."));
        }

        // 1. Identity of the change
        std::string fingerprint;
        std::string stagedIdentity; // the staging as read first, checked again at the end
        std::string parent;
        std::string head;
        if (commit)
        {
            // The commit and the parent it is compared with, as full ids: a merge is compared with one parent only
            auto ids = commitWithParents(reader, request.commit);
            if (!ids) return std::unexpected(ids.error());
            if (range)
            {
                // Any ancestor of the commit: the commits after it are what is read
                auto base = resolveCommit(reader, request.base);
                if (!base) return std::unexpected(base.error());
                if (!isAncestor(reader, *base, (*ids)[0]))
                {
                    return std::unexpected(error(Kind::SelectionNotFound, "The base is not an ancestor of the commit."));
                }
                parent = std::move(*base);
                if (parent == (*ids)[0]) return std::unexpected(error(Kind::EmptyRange, "The range has no commit."));
            }
            else if (!request.parent.empty())
            {
                const auto chosen = std::ranges::find_if(ids->begin() + 1, ids->end(), [&request](const std::string& id)
                {
                    return id.starts_with(core::toLowerAscii(request.parent));
                });
                if (!isObjectId(request.parent) || chosen == ids->end())
                {
                    return std::unexpected(error(Kind::SelectionNotFound, "The parent is not a parent of the commit."));
                }
                parent = *chosen;
            }
            else if (ids->size() > 1)
            {
                parent = (*ids)[1];
            }
            fingerprint = range ? "range:" + parent + ".." + (*ids)[0] : (*ids)[0] + ".." + parent;
            head = (*ids)[0];
        }
        else if (request.unstaged)
        {
            fingerprint = "worktree";
        }
        else
        {
            std::vector<RawDiffEntry> entries;
            auto before = stagedFingerprint(reader, &entries);
            if (!before) return std::unexpected(before.error());
            if (entries.empty())
            {
                if (selection) return std::unexpected(error(Kind::SelectionNotFound, "The chosen hunk is no longer staged."));
                return std::unexpected(error(Kind::NothingStaged, "Nothing is staged."));
            }
            if (std::ranges::any_of(entries, [](const auto& e) { return e.status == 'U'; }))
            {
                return std::unexpected(error(Kind::UnresolvedConflicts, "The staged changes contain unresolved conflicts."));
            }
            stagedIdentity = std::move(*before);
            fingerprint = stagedIdentity;
        }

        // 2. Inventory
        auto numstat = reader.run(reader.diff({"--numstat", "-z"}, parent));
        if (!numstat) return std::unexpected(numstat.error());
        auto files = EvidenceDiffParser::parseNumstat(numstat->stdoutBytes);
        if (!files) return std::unexpected(error(Kind::GitFailed, files.error()));
        if (files->empty() && selection) return std::unexpected(error(Kind::SelectionNotFound, "The chosen hunk is no longer in the diff."));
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
            auto patch = reader.readCapped(reader.diff({"-p", "-U3"}, parent), request.limits.maxPatchBytes, overLimit);
            if (!patch) return std::unexpected(patch.error());
            massChange = overLimit;
            if (!massChange)
            {
                const auto sections = EvidenceDiffParser::splitSections(*patch);
                if (sections.size() != files->size())
                {
                    return std::unexpected(error(Kind::GitFailed, "The patch and the inventory list different files."));
                }
                std::vector<std::string> kept(sections.size());
                std::vector<bool> chosen(sections.size(), true);
                if (selection)
                {
                    // Only the chosen hunk: the file's counts become the hunk's, and the identity covers its text
                    std::uint64_t hash = 0xcbf29ce484222325ULL;
                    mix(hash, fingerprint);
                    for (std::size_t i = 0; i < sections.size(); ++i)
                    {
                        auto slice = EvidenceDiffParser::keepHunk(sections[i], *request.hunk);
                        chosen[i] = slice.has_value();
                        if (!slice) continue;
                        (*files)[i].added = slice->added;
                        (*files)[i].removed = slice->removed;
                        kept[i] = std::move(slice->section);
                        mix(hash, kept[i]);
                    }
                    fingerprint = std::format("{:016x}", hash);
                }
                for (std::size_t i = 0; i < sections.size(); ++i)
                {
                    if (chosen[i] && (*files)[i].kind == bo::EvidencePathKind::Evidence)
                    {
                        candidates[i] = EvidenceDiffParser::excerpts(selection ? std::string_view(kept[i]) : sections[i], i);
                    }
                }
                if (selection)
                {
                    // Files without the hunk leave the pack (the old name of a renamed file, for one)
                    std::vector<bo::ChangedFile> keptFiles;
                    std::vector<std::vector<bo::EvidenceExcerpt>> keptCandidates;
                    for (std::size_t i = 0; i < chosen.size(); ++i)
                    {
                        if (!chosen[i]) continue;
                        for (auto& excerpt : candidates[i]) excerpt.fileIndex = keptFiles.size();
                        keptFiles.push_back(std::move((*files)[i]));
                        keptCandidates.push_back(std::move(candidates[i]));
                    }
                    *files = std::move(keptFiles);
                    candidates = std::move(keptCandidates);
                    if (files->empty()) return std::unexpected(error(Kind::SelectionNotFound, "The chosen hunk is no longer in the diff."));
                }
            }
        }
        if (massChange)
        {
            if (selection) return std::unexpected(error(Kind::GitFailed, "The diff of the chosen hunk is too large to read."));
            for (auto& list : candidates) list.clear();
        }

        // 4. The change must not have moved while it was read
        if (staged)
        {
            auto after = stagedFingerprint(reader, nullptr);
            if (!after) return std::unexpected(after.error());
            if (*after != stagedIdentity)
            {
                return std::unexpected(error(Kind::StagingChanged, "The staged changes changed while they were read."));
            }
        }

        auto pack = EvidenceSelector::select(std::move(*files), candidates, request.budgetTokens, request.pinned);
        pack.fingerprint = std::move(fingerprint);
        pack.source = commit ? bo::EvidencePack::Source::Commits
            : request.unstaged ? bo::EvidencePack::Source::Worktree : bo::EvidencePack::Source::Staged;
        pack.head = std::move(head);
        pack.base = std::move(parent);
        pack.coverage.massChange = massChange;
        return pack;
    }
} // namespace gf::ai::bl
