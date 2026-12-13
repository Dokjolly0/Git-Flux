#include "core/modules/plugins/bl/history_inventory_reader.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr auto kTimeout = std::chrono::milliseconds{30LL * 60 * 1000};

        struct BlobInfo
        {
            std::uint64_t size = 0;
            std::uint64_t disk = 0;
        };

        struct FileStats
        {
            bool inHead = false;
            std::uint32_t versions = 0;
            std::uint64_t diskBytes = 0;
            std::uint64_t maxBlobBytes = 0;
        };

        [[nodiscard]] std::uint64_t toUint(const std::string_view text) noexcept
        {
            std::uint64_t value = 0;
            for (const char c : text)
            {
                if (c < '0' || c > '9') return 0;
                value = value * 10 + static_cast<std::uint64_t>(c - '0');
            }
            return value;
        }
    } // namespace

    HistoryInventoryReader::HistoryInventoryReader(git::ports::IGitCommandExecutor& git) noexcept
        : git_(git)
    {
    }

    bool HistoryInventoryReader::pathLess(const std::string_view a, const std::string_view b) noexcept
    {
        const std::size_t n = std::min(a.size(), b.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            if (a[i] == b[i]) continue;
            if (a[i] == '/') return true;
            if (b[i] == '/') return false;
            return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[i]);
        }
        return a.size() < b.size();
    }

    std::expected<bo::HistoryInventory, bo::PluginError>
    HistoryInventoryReader::read(const std::filesystem::path& repo, const std::stop_token stopToken) const
    {
        // Runs git and hands each `separator`-terminated record to `onRecord` while the output arrives.
        const auto stream = [&](std::vector<std::string> args, const char separator,
                                const std::function<void(std::string_view)>& onRecord,
                                const std::string_view action) -> std::expected<int, bo::PluginError>
        {
            std::string pending;
            git::bo::GitCommand command{
                .args = std::move(args),
                .workingDirectory = repo,
                .lockPolicy = git::bo::GitLockPolicy::NoOptionalLocks,
                .timeout = kTimeout,
            };
            command.captureStdout = false;
            command.onStdoutChunk = [&pending, &onRecord, separator](const std::string_view chunk)
            {
                pending.append(chunk);
                std::size_t start = 0;
                for (std::size_t end = pending.find(separator); end != std::string::npos;
                     end = pending.find(separator, start))
                {
                    std::string_view record(pending.data() + start, end - start);
                    if (separator == '\n' && !record.empty() && record.back() == '\r') record.remove_suffix(1);
                    onRecord(record);
                    start = end + 1;
                }
                pending.erase(0, start);
            };
            auto res = git_.execute(command, stopToken);
            if (!res)
            {
                if (res.error().kind == git::bo::GitErrorKind::Cancelled)
                    return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled, "Cancelled."});
                return std::unexpected(bo::PluginError{bo::PluginErrorCode::ExecutionFailed, res.error().message});
            }
            if (res->cancelled) return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled, "Cancelled."});
            if (res->timedOut)
                return std::unexpected(bo::PluginError{bo::PluginErrorCode::ExecutionFailed, "Git command timed out."});
            if (!pending.empty()) onRecord(pending);
            if (res->exitCode != 0 && !action.empty())
            {
                std::string details(core::trim(res->stderrBytes));
                if (details.size() > 1500) details = details.substr(details.size() - 1500);
                return std::unexpected(bo::PluginError{bo::PluginErrorCode::ExecutionFailed,
                                                       "Unable to " + std::string(action) + ": " + details});
            }
            return res->exitCode;
        };

        bo::HistoryInventory inventory;

        // 1. Size of every blob (and which objects are trees), packed size when available.
        std::unordered_map<std::string, BlobInfo> blobs;
        const auto onObject = [&blobs](const std::string_view line)
        {
            // "<id> <type> <size> [<disk size>]"
            const auto s1 = line.find(' ');
            const auto s2 = s1 == std::string_view::npos ? s1 : line.find(' ', s1 + 1);
            if (s2 == std::string_view::npos || line.substr(s1 + 1, s2 - s1 - 1) != "blob") return;
            const auto s3 = line.find(' ', s2 + 1);
            BlobInfo info;
            info.size = toUint(line.substr(s2 + 1, s3 == std::string_view::npos ? std::string_view::npos : s3 - s2 - 1));
            info.disk = s3 == std::string_view::npos ? info.size : toUint(line.substr(s3 + 1));
            blobs.emplace(std::string(line.substr(0, s1)), info);
        };
        auto objects = stream({"cat-file", "--batch-all-objects",
                               "--batch-check=%(objectname) %(objecttype) %(objectsize) %(objectsize:disk)"},
                              '\n', onObject, {});
        if (!objects) return std::unexpected(objects.error());
        if (*objects != 0)
        {
            blobs.clear();
            objects = stream({"cat-file", "--batch-all-objects", "--batch-check=%(objectname) %(objecttype) %(objectsize)"},
                             '\n', onObject, "read the objects of the repository");
            if (!objects) return std::unexpected(objects.error());
        }

        std::map<std::string, FileStats, std::less<>> files;
        const auto fileFor = [&files, &inventory](const std::string_view path) -> FileStats*
        {
            if (path.empty()) return nullptr;
            if (auto it = files.find(path); it != files.end()) return &it->second;
            if (files.size() >= kMaxPaths)
            {
                inventory.truncated = true;
                return nullptr;
            }
            return &files.emplace(std::string(path), FileStats{}).first->second;
        };

        // 2. Every path ever changed by a commit of any ref (NUL-separated: any file name is safe).
        if (auto log = stream({"log", "--all", "--format=", "--name-only", "--no-renames", "-z"}, '\0',
                              [&fileFor](const std::string_view path)
                              {
                                  // Commits are separated by a newline before their first path: names keep
                                  // their own spaces.
                                  std::string_view name = path;
                                  while (!name.empty() && (name.front() == '\n' || name.front() == '\r')) name.remove_prefix(1);
                                  if (!name.empty()) (void)fileFor(name);
                              },
                              "read the history");
            !log)
        {
            return std::unexpected(log.error());
        }

        // 3. Each blob attributed to the first path it was seen at: versions and sizes.
        if (auto objectsWithPaths = stream({"rev-list", "--objects", "--all"}, '\n',
                                           [&blobs, &fileFor](const std::string_view line)
                                           {
                                               const auto space = line.find(' ');
                                               if (space == std::string_view::npos) return;
                                               const auto it = blobs.find(std::string(line.substr(0, space)));
                                               if (it == blobs.end()) return;
                                               if (FileStats* stats = fileFor(line.substr(space + 1)))
                                               {
                                                   ++stats->versions;
                                                   stats->diskBytes += it->second.disk;
                                                   stats->maxBlobBytes = std::max(stats->maxBlobBytes, it->second.size);
                                               }
                                           },
                                           "list the objects of the history");
            !objectsWithPaths)
        {
            return std::unexpected(objectsWithPaths.error());
        }
        blobs.clear();

        // 4. What HEAD still has (no HEAD = empty repository: nothing).
        if (auto head = stream({"ls-tree", "-r", "-z", "--name-only", "HEAD"}, '\0',
                               [&files](const std::string_view path)
                               {
                                   if (auto it = files.find(path); it != files.end()) it->second.inHead = true;
                               },
                               {});
            !head)
        {
            return std::unexpected(head.error());
        }

        // Directories: every ancestor of a file, with totals of what is below.
        std::map<std::string, bo::HistoryPathEntry, std::less<>> dirs;
        for (const auto& [path, stats] : files)
        {
            for (std::size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1))
            {
                auto& dir = dirs[path.substr(0, slash)];
                dir.isDirectory = true;
                dir.inHead = dir.inHead || stats.inHead;
                ++dir.fileCount;
                dir.versions += stats.versions;
                dir.diskBytes += stats.diskBytes;
                dir.maxBlobBytes = std::max(dir.maxBlobBytes, stats.maxBlobBytes);
            }
        }
        inventory.paths.reserve(files.size() + dirs.size());
        for (auto& [path, dir] : dirs)
        {
            dir.path = path;
            inventory.paths.push_back(std::move(dir));
        }
        for (const auto& [path, stats] : files)
        {
            inventory.paths.push_back(bo::HistoryPathEntry{.path = path,
                                                          .isDirectory = false,
                                                          .inHead = stats.inHead,
                                                          .versions = stats.versions,
                                                          .fileCount = 1,
                                                          .diskBytes = stats.diskBytes,
                                                          .maxBlobBytes = stats.maxBlobBytes});
        }
        std::ranges::sort(inventory.paths, [](const auto& a, const auto& b)
        {
            if (a.path == b.path) return a.isDirectory && !b.isDirectory;
            return pathLess(a.path, b.path);
        });

        // 5. Identities of authors and committers.
        std::map<std::pair<std::string, std::string>, std::uint64_t> identities;
        if (auto log = stream({"log", "--all", "--format=%an%x1f%ae%x1f%cn%x1f%ce"}, '\n',
                              [&identities](const std::string_view line)
                              {
                                  std::vector<std::string_view> f;
                                  std::size_t start = 0;
                                  for (std::size_t sep = line.find('\x1f'); f.size() < 3 && sep != std::string_view::npos;
                                       sep = line.find('\x1f', start))
                                  {
                                      f.push_back(line.substr(start, sep - start));
                                      start = sep + 1;
                                  }
                                  f.push_back(line.substr(start));
                                  if (f.size() != 4) return;
                                  const std::pair<std::string, std::string> author{std::string(f[0]), std::string(f[1])};
                                  const std::pair<std::string, std::string> committer{std::string(f[2]), std::string(f[3])};
                                  ++identities[author];
                                  if (committer != author) ++identities[committer];
                              },
                              "read the authors of the history");
            !log)
        {
            return std::unexpected(log.error());
        }
        for (const auto& [identity, commits] : identities)
        {
            inventory.identities.push_back({identity.first, identity.second, commits});
        }
        std::ranges::sort(inventory.identities, [](const auto& a, const auto& b)
        {
            if (a.commits != b.commits) return a.commits > b.commits;
            return std::tie(a.email, a.name) < std::tie(b.email, b.name);
        });
        if (inventory.identities.size() > kMaxIdentities)
        {
            inventory.identities.resize(kMaxIdentities);
            inventory.truncated = true;
        }

        // 6. Tags.
        if (auto tags = stream({"for-each-ref", "--format=%(refname:strip=2)", "refs/tags"}, '\n',
                               [&inventory](const std::string_view tag)
                               {
                                   if (!tag.empty()) inventory.tags.emplace_back(tag);
                               },
                               "list the tags");
            !tags)
        {
            return std::unexpected(tags.error());
        }
        return inventory;
    }
} // namespace gf::plugins::bl
