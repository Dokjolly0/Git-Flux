#include "core/modules/plugins/bl/history_rewrite_safety.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"
#include "core/modules/plugins/bl/python_runtime_resolver.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/time_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <system_error>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr auto kBundleTimeout = std::chrono::milliseconds{60LL * 60 * 1000};
        constexpr int kManifestFormat = 1;

        [[nodiscard]] std::unexpected<bo::PluginError> failure(std::string message)
        {
            return std::unexpected(bo::PluginError{.code = bo::PluginErrorCode::ExecutionFailed, .message = std::move(message)});
        }

        [[nodiscard]] std::string trimmed(const std::string_view text) { return std::string(core::trim(text)); }

        [[nodiscard]] std::vector<std::string_view> splitLines(const std::string_view text)
        {
            std::vector<std::string_view> lines;
            std::size_t pos = 0;
            while (pos < text.size())
            {
                const std::size_t nl = text.find('\n', pos);
                std::string_view line = text.substr(pos, nl == std::string_view::npos ? text.size() - pos : nl - pos);
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                if (!line.empty()) lines.push_back(line);
                pos = nl == std::string_view::npos ? text.size() : nl + 1;
            }
            return lines;
        }

        /// `git config -z --get-regexp`: "key\nvalue\0" entries.
        [[nodiscard]] std::vector<std::pair<std::string, std::string>> parseConfigZ(const std::string_view text)
        {
            std::vector<std::pair<std::string, std::string>> entries;
            std::size_t pos = 0;
            while (pos < text.size())
            {
                const std::size_t end = text.find('\0', pos);
                const std::string_view entry = text.substr(pos, end == std::string_view::npos ? text.size() - pos : end - pos);
                pos = end == std::string_view::npos ? text.size() : end + 1;
                if (entry.empty()) continue;
                const std::size_t nl = entry.find('\n');
                if (nl == std::string_view::npos) entries.emplace_back(std::string(entry), std::string());
                else entries.emplace_back(std::string(entry.substr(0, nl)), std::string(entry.substr(nl + 1)));
            }
            return entries;
        }

        [[nodiscard]] std::string jsonEscape(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size() + 2);
            out.push_back('"');
            for (const char c : text)
            {
                switch (c)
                {
                case '"': out.append("\\\""); break;
                case '\\': out.append("\\\\"); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20)
                    {
                        std::array<char, 8> buf{};
                        std::snprintf(buf.data(), buf.size(), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                        out.append(buf.data());
                    }
                    else
                    {
                        out.push_back(c);
                    }
                }
            }
            out.push_back('"');
            return out;
        }

        [[nodiscard]] std::string utcTimestampForFolder(const std::int64_t unixMs)
        {
            const std::time_t seconds = static_cast<std::time_t>(unixMs / 1000);
            std::tm tm{};
#ifdef _WIN32
            gmtime_s(&tm, &seconds);
#else
            gmtime_r(&seconds, &tm);
#endif
            std::array<char, 32> buf{};
            std::strftime(buf.data(), buf.size(), "%Y%m%d-%H%M%S", &tm);
            return std::string(buf.data());
        }

        [[nodiscard]] std::uint64_t fnv1a(const std::string_view text) noexcept
        {
            std::uint64_t hash = 1469598103934665603ULL;
            for (const unsigned char c : text)
            {
                hash ^= c;
                hash *= 1099511628211ULL;
            }
            return hash;
        }

        struct DirGuard
        {
            std::filesystem::path path;
            bool armed = true;
            ~DirGuard()
            {
                if (armed && !path.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove_all(path, ec);
                }
            }
        };
    } // namespace

    HistoryRewriteSafety::HistoryRewriteSafety(git::ports::IGitCommandExecutor& git) noexcept
        : git_(git)
    {
    }

    std::expected<HistoryRewriteSafety::GitRun, bo::PluginError>
    HistoryRewriteSafety::run(const std::filesystem::path& cwd,
                              std::vector<std::string> args,
                              const std::stop_token stopToken,
                              const bool write,
                              const std::chrono::milliseconds timeout) const
    {
        auto res = git_.execute(git::bo::GitCommand{
                                    .args = std::move(args),
                                    .workingDirectory = cwd,
                                    .lockPolicy = write ? git::bo::GitLockPolicy::Standard
                                                        : git::bo::GitLockPolicy::NoOptionalLocks,
                                    .timeout = timeout,
                                },
                                stopToken);
        if (!res)
        {
            if (res.error().kind == git::bo::GitErrorKind::Cancelled)
            {
                return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled, res.error().message});
            }
            return failure(res.error().message);
        }
        if (res->cancelled) return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled, "Cancelled."});
        if (res->timedOut) return failure("Git command timed out.");
        return GitRun{res->exitCode, std::move(res->stdoutBytes), std::move(res->stderrBytes)};
    }

    std::expected<std::string, bo::PluginError>
    HistoryRewriteSafety::runChecked(const std::filesystem::path& cwd,
                                     std::vector<std::string> args,
                                     const std::string_view action,
                                     const std::stop_token stopToken,
                                     const bool write,
                                     const std::chrono::milliseconds timeout) const
    {
        auto res = run(cwd, std::move(args), stopToken, write, timeout);
        if (!res) return std::unexpected(res.error());
        if (res->exitCode != 0)
        {
            std::string details = trimmed(res->err.empty() ? res->out : res->err);
            if (details.size() > 1500) details = details.substr(details.size() - 1500);
            return failure("Unable to " + std::string(action) + ": " + details);
        }
        return std::move(res->out);
    }

    std::expected<std::filesystem::path, bo::PluginError>
    HistoryRewriteSafety::gitDirectory(const std::filesystem::path& repo) const
    {
        auto out = runChecked(repo, {"rev-parse", "--absolute-git-dir"}, "find the Git directory");
        if (!out) return std::unexpected(out.error());
        return core::utf8ToPath(trimmed(*out));
    }

    std::optional<std::string> HistoryRewriteSafety::parseGitVersion(const std::string_view output)
    {
        constexpr std::string_view kPrefix = "git version ";
        const auto at = output.find(kPrefix);
        if (at == std::string_view::npos) return std::nullopt;
        std::size_t end = at + kPrefix.size();
        int dots = 0;
        while (end < output.size() && ((output[end] >= '0' && output[end] <= '9') || output[end] == '.'))
        {
            if (output[end] == '.' && ++dots > 2) break;
            ++end;
        }
        std::string version(output.substr(at + kPrefix.size(), end - at - kPrefix.size()));
        while (!version.empty() && version.back() == '.') version.pop_back();
        if (version.find('.') == std::string::npos) return std::nullopt;
        return version;
    }

    std::expected<bo::RepositorySnapshot, bo::PluginError>
    HistoryRewriteSafety::snapshot(const std::filesystem::path& repo, const std::stop_token stopToken) const
    {
        bo::RepositorySnapshot snap;

        auto head = run(repo, {"symbolic-ref", "-q", "HEAD"}, stopToken);
        if (!head) return std::unexpected(head.error());
        if (head->exitCode == 0) snap.headRef = trimmed(head->out);

        auto headCommit = run(repo, {"rev-parse", "-q", "--verify", "HEAD^{commit}"}, stopToken);
        if (!headCommit) return std::unexpected(headCommit.error());
        if (headCommit->exitCode == 0) snap.headCommit = trimmed(headCommit->out);

        auto refs = runChecked(repo, {"for-each-ref", "--format=%(objectname) %(refname)"}, "list the references",
                               stopToken);
        if (!refs) return std::unexpected(refs.error());
        for (const auto line : splitLines(*refs))
        {
            const auto space = line.find(' ');
            if (space == std::string_view::npos) continue;
            snap.refs.push_back({std::string(line.substr(space + 1)), std::string(line.substr(0, space))});
        }

        // Exit code 1 = no matching entry.
        auto remotes = run(repo, {"config", "-z", "--get-regexp", "^remote\\."}, stopToken);
        if (!remotes) return std::unexpected(remotes.error());
        if (remotes->exitCode == 0) snap.remoteConfig = parseConfigZ(remotes->out);

        auto branches = run(repo, {"config", "-z", "--get-regexp", "^branch\\..*\\.(remote|merge)$"}, stopToken);
        if (!branches) return std::unexpected(branches.error());
        if (branches->exitCode == 0)
        {
            for (const auto& [key, value] : parseConfigZ(branches->out))
            {
                // branch.<name>.remote / branch.<name>.merge: the name may contain dots.
                const auto lastDot = key.rfind('.');
                if (lastDot == std::string::npos || lastDot <= 7) continue;
                const std::string branch = key.substr(7, lastDot - 7);
                const std::string variable = key.substr(lastDot + 1);
                auto it = std::ranges::find_if(snap.upstreams, [&](const auto& u) { return u.branch == branch; });
                if (it == snap.upstreams.end())
                {
                    snap.upstreams.push_back({branch, {}, {}});
                    it = std::prev(snap.upstreams.end());
                }
                if (variable == "remote") it->remote = value;
                else if (variable == "merge") it->mergeRef = value;
            }
            std::erase_if(snap.upstreams, [](const auto& u) { return u.remote.empty() || u.mergeRef.empty(); });
        }
        return snap;
    }

    std::expected<bo::RewritePreflight, bo::PluginError>
    HistoryRewriteSafety::preflight(const std::filesystem::path& repo, const std::stop_token stopToken) const
    {
        bo::RewritePreflight result;
        const auto block = [&result](bo::PreflightIssueCode code, std::string message, std::string detail = {})
        {
            result.blockers.push_back({code, std::move(message), std::move(detail)});
        };
        const auto warn = [&result](bo::PreflightIssueCode code, std::string message, std::string detail = {})
        {
            result.warnings.push_back({code, std::move(message), std::move(detail)});
        };

        if (auto version = run(repo, {"version"}, stopToken); version && version->exitCode == 0)
        {
            result.gitVersion = parseGitVersion(version->out).value_or(std::string());
            if (result.gitVersion.empty()
                || !PythonRuntimeResolver::isVersionAtLeast(result.gitVersion, kMinimumGitVersion))
            {
                block(bo::PreflightIssueCode::GitTooOld, "Git 2.24 or newer is required to rewrite history.",
                      result.gitVersion);
            }
        }
        else if (!version)
        {
            return std::unexpected(version.error());
        }

        auto gitDirRes = run(repo, {"rev-parse", "--absolute-git-dir"}, stopToken);
        if (!gitDirRes) return std::unexpected(gitDirRes.error());
        if (gitDirRes->exitCode != 0)
        {
            block(bo::PreflightIssueCode::NotARepository, "The folder is not a Git repository.");
            return result;
        }
        const auto gitDir = core::utf8ToPath(trimmed(gitDirRes->out));

        if (auto bare = run(repo, {"rev-parse", "--is-bare-repository"}, stopToken); bare && trimmed(bare->out) == "true")
        {
            block(bo::PreflightIssueCode::BareRepository, "Bare repositories are not supported: open a clone with a working tree.");
            return result;
        }
        if (auto shallow = run(repo, {"rev-parse", "--is-shallow-repository"}, stopToken);
            shallow && trimmed(shallow->out) == "true")
        {
            block(bo::PreflightIssueCode::ShallowRepository,
                  "The repository is a shallow clone: fetch its full history first (git fetch --unshallow).");
        }

        auto snap = snapshot(repo, stopToken);
        if (!snap) return std::unexpected(snap.error());
        result.snapshot = std::move(*snap);
        if (result.snapshot.refs.empty() || result.snapshot.headCommit.empty())
        {
            block(bo::PreflightIssueCode::NoCommits, "The repository has no commits to rewrite.");
        }
        if (result.snapshot.isDetached() && !result.snapshot.headCommit.empty())
        {
            warn(bo::PreflightIssueCode::DetachedHead,
                 "HEAD is detached: after the rewrite it points to the rewritten commit.");
        }

        std::error_code ec;
        const std::array<std::pair<const char*, const char*>, 6> operations{{
            {"rebase-merge", "rebase"},
            {"rebase-apply", "rebase"},
            {"MERGE_HEAD", "merge"},
            {"CHERRY_PICK_HEAD", "cherry-pick"},
            {"REVERT_HEAD", "revert"},
            {"BISECT_LOG", "bisect"},
        }};
        for (const auto& [marker, name] : operations)
        {
            if (std::filesystem::exists(gitDir / marker, ec))
            {
                block(bo::PreflightIssueCode::OperationInProgress,
                      "Finish or abort the operation in progress first.", name);
                break;
            }
        }

        auto status = runChecked(repo, {"status", "--porcelain=v1", "-z", "--untracked-files=normal"},
                                 "read the working tree status", stopToken);
        if (!status) return std::unexpected(status.error());
        std::size_t changed = 0;
        std::size_t untracked = 0;
        for (std::size_t pos = 0; pos < status->size();)
        {
            const std::size_t end = status->find('\0', pos);
            const std::string_view entry(status->data() + pos,
                                         (end == std::string::npos ? status->size() : end) - pos);
            pos = end == std::string::npos ? status->size() : end + 1;
            if (entry.size() < 3) continue;
            if (entry.starts_with("??")) ++untracked;
            else
            {
                ++changed;
                // Renames and copies carry the original path as the next entry.
                if (entry[0] == 'R' || entry[0] == 'C')
                {
                    const std::size_t skip = status->find('\0', pos);
                    pos = skip == std::string::npos ? status->size() : skip + 1;
                }
            }
        }
        if (changed > 0)
        {
            block(bo::PreflightIssueCode::UncommittedChanges,
                  "Commit or stash your changes first.", std::to_string(changed));
        }
        if (untracked > 0)
        {
            warn(bo::PreflightIssueCode::UntrackedFiles,
                 "Untracked files are left as they are.", std::to_string(untracked));
        }

        if (auto worktrees = run(repo, {"worktree", "list", "--porcelain"}, stopToken); worktrees && worktrees->exitCode == 0)
        {
            std::size_t count = 0;
            for (const auto line : splitLines(worktrees->out))
            {
                if (line.starts_with("worktree ")) ++count;
            }
            if (count > 1)
            {
                warn(bo::PreflightIssueCode::LinkedWorktrees,
                     "Linked worktrees keep their checked-out files: check them out again after the rewrite.",
                     std::to_string(count - 1));
            }
        }

        if (!result.snapshot.headCommit.empty())
        {
            if (auto modules = run(repo, {"cat-file", "-e", "HEAD:.gitmodules"}, stopToken); modules && modules->exitCode == 0)
            {
                warn(bo::PreflightIssueCode::Submodules,
                     "Submodules are not rewritten: only this repository's history changes.");
            }
        }

        const auto remotes = result.snapshot.remoteNames();
        if (!remotes.empty())
        {
            std::string names;
            for (const auto& r : remotes)
            {
                if (!names.empty()) names.append(", ");
                names.append(r);
            }
            warn(bo::PreflightIssueCode::RemotesConfigured,
                 "Remotes keep the old history until you force-push, and every collaborator must clone again.",
                 names);
        }
        return result;
    }

    std::filesystem::path HistoryRewriteSafety::repositoryBackupDirectory(const std::filesystem::path& backupRoot,
                                                                         const std::filesystem::path& repo)
    {
        std::error_code ec;
        auto canonical = std::filesystem::weakly_canonical(repo, ec);
        if (ec) canonical = repo.lexically_normal();
        const std::string canonicalUtf8 = core::genericPathToUtf8(canonical);

        std::string name;
        for (const char c : core::pathToUtf8(canonical.filename().empty() ? canonical.parent_path().filename()
                                                                           : canonical.filename()))
        {
            const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                || c == '-' || c == '_' || c == '.';
            name.push_back(safe ? c : '_');
            if (name.size() >= 40) break;
        }
        if (name.empty() || name.front() == '.') name.insert(0, "repo");

        std::array<char, 17> hex{};
        std::snprintf(hex.data(), hex.size(), "%016llx", static_cast<unsigned long long>(fnv1a(canonicalUtf8)));
        return backupRoot / core::utf8ToPath(name + "-" + std::string(hex.data(), 8));
    }

    std::string HistoryRewriteSafety::writeManifestJson(const bo::BackupInfo& backup)
    {
        std::ostringstream oss;
        oss << "{\n";
        oss << "  \"format\": " << kManifestFormat << ",\n";
        oss << "  \"tool\": \"GitFlux\",\n";
        oss << "  \"repository\": " << jsonEscape(backup.repositoryPath) << ",\n";
        oss << "  \"createdAtUnixMs\": " << backup.createdAtUnixMs << ",\n";
        oss << "  \"bundle\": " << jsonEscape(kBundleFileName) << ",\n";
        oss << "  \"bundleBytes\": " << backup.bundleBytes << ",\n";
        oss << "  \"head\": " << jsonEscape(backup.headRef) << ",\n";
        oss << "  \"headCommit\": " << jsonEscape(backup.headCommit) << ",\n";
        const auto array = [&oss](const char* key, const std::vector<std::string>& values, const bool last)
        {
            oss << "  \"" << key << "\": [";
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                oss << (i == 0 ? "\n    " : ",\n    ") << jsonEscape(values[i]);
            }
            oss << (values.empty() ? "]" : "\n  ]") << (last ? "\n" : ",\n");
        };
        array("plan", backup.planSummary, false);
        std::vector<std::string> refs;
        for (const auto& r : backup.refs) refs.push_back(r.objectId + " " + r.name);
        array("refs", refs, false);
        std::vector<std::string> remotes;
        for (const auto& [k, v] : backup.remoteConfig) remotes.push_back(k + "=" + v);
        array("remoteConfig", remotes, false);
        std::vector<std::string> upstreams;
        for (const auto& u : backup.upstreams) upstreams.push_back(u.branch + "\t" + u.remote + "\t" + u.mergeRef);
        array("upstreams", upstreams, true);
        oss << "}\n";
        return oss.str();
    }

    std::expected<bo::BackupInfo, bo::PluginError>
    HistoryRewriteSafety::readManifestJson(const std::string_view json, const std::filesystem::path& backupDirectory)
    {
        detail::PluginJsonReader reader(json);
        const auto bad = [] { return std::unexpected(bo::PluginError{bo::PluginErrorCode::ParseError, "Invalid backup manifest."}); };
        bo::BackupInfo info;
        info.directory = backupDirectory;
        int format = 0;
        std::string bundleName;

        const auto readStringArray = [&reader](std::vector<std::string>& out) -> bool
        {
            if (!reader.consume('[')) return false;
            if (reader.consume(']')) return true;
            while (true)
            {
                auto s = reader.parseString();
                if (!s) return false;
                out.push_back(std::move(*s));
                if (reader.consume(',')) continue;
                return reader.consume(']');
            }
        };

        if (!reader.consume('{')) return bad();
        if (!reader.consume('}'))
        {
            while (true)
            {
                auto key = reader.parseString();
                if (!key || !reader.consume(':')) return bad();
                if (*key == "format" || *key == "createdAtUnixMs" || *key == "bundleBytes")
                {
                    auto n = reader.parseUint64();
                    if (!n) return bad();
                    if (*key == "format") format = static_cast<int>(*n);
                    else if (*key == "createdAtUnixMs") info.createdAtUnixMs = static_cast<std::int64_t>(*n);
                    else info.bundleBytes = *n;
                }
                else if (*key == "repository" || *key == "bundle" || *key == "head" || *key == "headCommit")
                {
                    auto s = reader.parseString();
                    if (!s) return bad();
                    if (*key == "repository") info.repositoryPath = std::move(*s);
                    else if (*key == "bundle") bundleName = std::move(*s);
                    else if (*key == "head") info.headRef = std::move(*s);
                    else info.headCommit = std::move(*s);
                }
                else if (*key == "plan" || *key == "refs" || *key == "remoteConfig" || *key == "upstreams")
                {
                    std::vector<std::string> values;
                    if (!readStringArray(values)) return bad();
                    if (*key == "plan") info.planSummary = std::move(values);
                    else if (*key == "refs")
                    {
                        for (const auto& v : values)
                        {
                            const auto space = v.find(' ');
                            if (space == std::string::npos) return bad();
                            info.refs.push_back({v.substr(space + 1), v.substr(0, space)});
                        }
                    }
                    else if (*key == "upstreams")
                    {
                        for (const auto& v : values)
                        {
                            const auto t1 = v.find('\t');
                            const auto t2 = t1 == std::string::npos ? t1 : v.find('\t', t1 + 1);
                            if (t2 == std::string::npos) return bad();
                            info.upstreams.push_back({v.substr(0, t1), v.substr(t1 + 1, t2 - t1 - 1), v.substr(t2 + 1)});
                        }
                    }
                    else
                    {
                        for (const auto& v : values)
                        {
                            const auto eq = v.find('=');
                            if (eq == std::string::npos) return bad();
                            info.remoteConfig.emplace_back(v.substr(0, eq), v.substr(eq + 1));
                        }
                    }
                }
                else if (auto skipped = reader.skipValue(1); !skipped)
                {
                    return bad();
                }
                if (reader.consume(',')) continue;
                if (reader.consume('}')) break;
                return bad();
            }
        }
        // The bundle always sits next to the manifest: a manifest cannot point elsewhere.
        if (format != kManifestFormat || bundleName != kBundleFileName) return bad();
        info.bundlePath = backupDirectory / kBundleFileName;
        info.manifestPath = backupDirectory / kManifestFileName;
        return info;
    }

    std::expected<bo::BackupInfo, bo::PluginError>
    HistoryRewriteSafety::createBackup(const std::filesystem::path& repo,
                                       const bo::RepositorySnapshot& snap,
                                       const std::filesystem::path& backupRoot,
                                       const std::vector<std::string>& planSummary,
                                       const std::stop_token stopToken) const
    {
        if (backupRoot.empty() || !backupRoot.is_absolute())
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument,
                                                   "The backup folder must be an absolute path."});
        }

        bo::BackupInfo info;
        info.createdAtUnixMs = core::currentUnixMs();
        info.repositoryPath = core::pathToUtf8(repo);
        info.headRef = snap.headRef;
        info.headCommit = snap.headCommit;
        info.planSummary = planSummary;
        info.refs = snap.refs;
        info.remoteConfig = snap.remoteConfig;
        info.upstreams = snap.upstreams;

        const auto repoDir = repositoryBackupDirectory(backupRoot, repo);
        const std::string uniqueId = core::generateUniqueId("b");
        // The random tail of the id: two backups within the same second still get distinct folders.
        info.directory = repoDir / core::utf8ToPath(utcTimestampForFolder(info.createdAtUnixMs) + "-"
                                                    + uniqueId.substr(uniqueId.size() - 8));
        info.bundlePath = info.directory / kBundleFileName;
        info.manifestPath = info.directory / kManifestFileName;

        std::error_code ec;
        std::filesystem::create_directories(info.directory, ec);
        if (ec)
        {
            return failure("Unable to create the backup folder: " + ec.message());
        }
        DirGuard guard{info.directory};

        if (auto created = runChecked(repo, {"bundle", "create", "-q", core::pathToUtf8(info.bundlePath), "--all"},
                                      "create the backup bundle", stopToken, false, kBundleTimeout);
            !created)
        {
            return std::unexpected(created.error());
        }
        if (auto verified = runChecked(repo, {"bundle", "verify", "-q", core::pathToUtf8(info.bundlePath)},
                                       "verify the backup bundle", stopToken, false, kBundleTimeout);
            !verified)
        {
            return std::unexpected(verified.error());
        }
        info.bundleBytes = std::filesystem::file_size(info.bundlePath, ec);
        if (ec || info.bundleBytes == 0) return failure("The backup bundle is empty.");

        {
            std::ofstream out(info.manifestPath, std::ios::binary | std::ios::trunc);
            out << writeManifestJson(info);
            if (!out) return failure("Unable to write the backup manifest.");
        }
        guard.armed = false;
        return info;
    }

    std::expected<std::vector<std::string>, bo::PluginError>
    HistoryRewriteSafety::restoreRemotes(const std::filesystem::path& repo,
                                         const std::vector<std::pair<std::string, std::string>>& remoteConfig,
                                         const std::vector<bo::BranchUpstream>& upstreams) const
    {
        bo::RepositorySnapshot wanted;
        wanted.remoteConfig = remoteConfig;
        const auto wantedNames = wanted.remoteNames();
        if (wantedNames.empty()) return std::vector<std::string>{};

        auto current = run(repo, {"config", "-z", "--get-regexp", "^remote\\."});
        if (!current) return std::unexpected(current.error());
        bo::RepositorySnapshot existing;
        if (current->exitCode == 0) existing.remoteConfig = parseConfigZ(current->out);
        const auto existingNames = existing.remoteNames();

        std::vector<std::string> restored;
        for (const auto& name : wantedNames)
        {
            if (std::ranges::find(existingNames, name) != existingNames.end()) continue;
            const std::string prefix = "remote." + name + ".";
            for (const auto& [key, value] : remoteConfig)
            {
                if (!key.starts_with(prefix) || key.find('.', prefix.size()) != std::string::npos) continue;
                if (auto added = runChecked(repo, {"config", "--add", key, value}, "restore the remote configuration",
                                            {}, true);
                    !added)
                {
                    return std::unexpected(added.error());
                }
            }
            restored.push_back(name);
        }

        for (const auto& upstream : upstreams)
        {
            if (std::ranges::find(wantedNames, upstream.remote) == wantedNames.end()) continue;
            const std::string base = "branch." + upstream.branch;
            auto existing = run(repo, {"config", "--get", base + ".remote"});
            if (!existing) return std::unexpected(existing.error());
            if (existing->exitCode == 0) continue;
            auto branchExists = run(repo, {"show-ref", "--verify", "-q", "refs/heads/" + upstream.branch});
            if (!branchExists || branchExists->exitCode != 0) continue;
            for (const auto& [key, value] : {std::pair{base + ".remote", upstream.remote},
                                             std::pair{base + ".merge", upstream.mergeRef}})
            {
                if (auto set = runChecked(repo, {"config", key, value}, "restore the branch upstream", {}, true); !set)
                {
                    return std::unexpected(set.error());
                }
            }
        }
        return restored;
    }

    std::expected<void, bo::PluginError>
    HistoryRewriteSafety::restoreBackup(const std::filesystem::path& repo,
                                        const bo::BackupInfo& backup,
                                        const std::stop_token stopToken) const
    {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(backup.bundlePath, ec))
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::NotFound, "The backup bundle is missing."});
        }
        const std::string bundle = core::pathToUtf8(backup.bundlePath);
        if (auto verified = runChecked(repo, {"bundle", "verify", "-q", bundle}, "verify the backup bundle", stopToken,
                                       false, kBundleTimeout);
            !verified)
        {
            return std::unexpected(verified.error());
        }

        // Every ref back exactly as bundled; refs the rewrite created (e.g. refs/replace/*) are pruned.
        if (auto fetched = runChecked(repo,
                                      {"fetch", "--quiet", "--force", "--prune", "--update-head-ok", "--no-tags",
                                       "--no-recurse-submodules", bundle, "+refs/*:refs/*"},
                                      "restore the references from the backup", stopToken, true, kBundleTimeout);
            !fetched)
        {
            return std::unexpected(fetched.error());
        }

        if (!backup.headRef.empty())
        {
            if (auto head = runChecked(repo, {"symbolic-ref", "HEAD", backup.headRef}, "restore HEAD", {}, true); !head)
                return std::unexpected(head.error());
        }
        else if (!backup.headCommit.empty())
        {
            if (auto head = runChecked(repo, {"update-ref", "--no-deref", "HEAD", backup.headCommit}, "restore HEAD", {}, true);
                !head)
                return std::unexpected(head.error());
        }
        if (auto reset = runChecked(repo, {"reset", "--hard", "-q", "HEAD"}, "restore the working tree", {}, true); !reset)
        {
            return std::unexpected(reset.error());
        }

        if (auto remotes = restoreRemotes(repo, backup.remoteConfig, backup.upstreams); !remotes)
        {
            return std::unexpected(remotes.error());
        }

        // filter-repo's bookkeeping describes the rewrite that was undone.
        if (auto gitDir = run(repo, {"rev-parse", "--absolute-git-dir"}); gitDir && gitDir->exitCode == 0)
        {
            std::filesystem::remove_all(core::utf8ToPath(trimmed(gitDir->out)) / "filter-repo", ec);
        }
        return {};
    }

    std::vector<bo::BackupInfo> HistoryRewriteSafety::listBackups(const std::filesystem::path& backupRoot,
                                                                 const std::filesystem::path& repo)
    {
        std::vector<bo::BackupInfo> backups;
        const auto dir = repositoryBackupDirectory(backupRoot, repo);
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
        {
            if (!entry.is_directory(ec)) continue;
            const auto manifest = entry.path() / kManifestFileName;
            std::ifstream in(manifest, std::ios::binary);
            if (!in) continue;
            std::string json((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (json.size() > 16U * 1024U * 1024U) continue;
            auto info = readManifestJson(json, entry.path());
            if (!info || !std::filesystem::is_regular_file(info->bundlePath, ec)) continue;
            backups.push_back(std::move(*info));
        }
        std::ranges::sort(backups, [](const auto& a, const auto& b) { return a.createdAtUnixMs > b.createdAtUnixMs; });
        return backups;
    }

    std::size_t HistoryRewriteSafety::pruneBackups(const std::filesystem::path& backupRoot,
                                                   const std::filesystem::path& repo,
                                                   const std::size_t keep)
    {
        if (keep == 0) return 0;
        auto backups = listBackups(backupRoot, repo);
        std::size_t removed = 0;
        for (std::size_t i = keep; i < backups.size(); ++i)
        {
            std::error_code ec;
            std::filesystem::remove_all(backups[i].directory, ec);
            if (!ec) ++removed;
        }
        return removed;
    }
} // namespace gf::plugins::bl
