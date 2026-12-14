#include "core/modules/plugins/bl/history_inventory_reader.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <functional>
#include <limits>
#include <tuple>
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
            /// Identities (ids of the log pass) of the authors who changed it, sorted.
            std::vector<std::uint32_t> authors;
        };

        constexpr std::size_t kMaxGitignores = 200;
        constexpr std::size_t kMaxGitignoreBytes = 256 * 1024;

        [[nodiscard]] std::vector<std::string_view> splitFields(const std::string_view line, const char separator)
        {
            std::vector<std::string_view> fields;
            std::size_t start = 0;
            for (std::size_t sep = line.find(separator); sep != std::string_view::npos; sep = line.find(separator, start))
            {
                fields.push_back(line.substr(start, sep - start));
                start = sep + 1;
            }
            fields.push_back(line.substr(start));
            return fields;
        }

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

        // 2. Every path ever changed by a commit of any ref, who changed it, and the identities of the history.
        // NUL-separated: any file name is safe. Each commit starts with a "\x1e<author>\x1f...<committer>" record.
        using Identity = std::pair<std::string, std::string>;
        std::map<Identity, std::uint32_t> identityIds;
        std::vector<Identity> identityById;
        std::vector<std::uint64_t> identityCommits;
        const auto identityId = [&](std::string_view name, std::string_view email) -> std::uint32_t
        {
            Identity key{std::string(name), std::string(email)};
            if (auto it = identityIds.find(key); it != identityIds.end()) return it->second;
            const auto id = static_cast<std::uint32_t>(identityById.size());
            identityIds.emplace(key, id);
            identityById.push_back(std::move(key));
            identityCommits.push_back(0);
            return id;
        };
        std::uint32_t currentAuthor = 0;
        bool hasAuthor = false;
        if (auto log = stream({"log", "--all", "--format=%x1e%an%x1f%ae%x1f%cn%x1f%ce", "--name-only", "--no-renames", "-z"},
                              '\0',
                              [&](const std::string_view record)
                              {
                                  // The first path of a commit follows a newline: names keep their own spaces.
                                  std::string_view text = record;
                                  while (!text.empty() && (text.front() == '\n' || text.front() == '\r')) text.remove_prefix(1);
                                  if (text.empty()) return;
                                  if (text.front() == '\x1e')
                                  {
                                      const auto f = splitFields(text.substr(1), '\x1f');
                                      if (f.size() != 4) return;
                                      currentAuthor = identityId(f[0], f[1]);
                                      hasAuthor = true;
                                      ++identityCommits[currentAuthor];
                                      if (f[2] != f[0] || f[3] != f[1]) ++identityCommits[identityId(f[2], f[3])];
                                      return;
                                  }
                                  FileStats* stats = fileFor(text);
                                  if (stats == nullptr || !hasAuthor) return;
                                  auto& authors = stats->authors;
                                  if (const auto at = std::ranges::lower_bound(authors, currentAuthor);
                                      at == authors.end() || *at != currentAuthor)
                                  {
                                      authors.insert(at, currentAuthor);
                                  }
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

        // 4. What HEAD still has (no HEAD = empty repository: nothing), and its .gitignore files.
        std::vector<std::pair<std::string, std::string>> gitignoreBlobs; // directory, object id
        if (auto head = stream({"ls-tree", "-r", "-z", "HEAD"}, '\0',
                               [&files, &gitignoreBlobs](const std::string_view entry)
                               {
                                   // "<mode> <type> <object>\t<path>"
                                   const auto tab = entry.find('\t');
                                   if (tab == std::string_view::npos) return;
                                   const std::string_view path = entry.substr(tab + 1);
                                   if (auto it = files.find(path); it != files.end()) it->second.inHead = true;
                                   const auto meta = splitFields(entry.substr(0, tab), ' ');
                                   const auto slash = path.rfind('/');
                                   const std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
                                   if (meta.size() == 3 && meta[1] == "blob" && name == ".gitignore" && gitignoreBlobs.size() < kMaxGitignores)
                                   {
                                       gitignoreBlobs.emplace_back(slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash)),
                                                                   std::string(meta[2]));
                                   }
                               },
                               {});
            !head)
        {
            return std::unexpected(head.error());
        }
        std::ranges::sort(gitignoreBlobs, [](const auto& a, const auto& b) { return pathLess(a.first, b.first); });
        for (const auto& [directory, object] : gitignoreBlobs)
        {
            std::string text;
            auto blob = stream({"cat-file", "blob", object}, '\0',
                               [&text](const std::string_view chunk)
                               {
                                   if (text.size() < kMaxGitignoreBytes) text.append(chunk.substr(0, kMaxGitignoreBytes - text.size()));
                               },
                               {});
            if (!blob) return std::unexpected(blob.error());
            if (*blob == 0) inventory.gitignores.push_back({directory, std::move(text)});
        }

        // Identities, most commits first; the authors of each file follow the final order.
        std::vector<std::uint32_t> order(identityById.size());
        for (std::uint32_t i = 0; i < order.size(); ++i) order[i] = i;
        std::ranges::sort(order, [&](const std::uint32_t a, const std::uint32_t b)
        {
            if (identityCommits[a] != identityCommits[b]) return identityCommits[a] > identityCommits[b];
            return std::tie(identityById[a].second, identityById[a].first) < std::tie(identityById[b].second, identityById[b].first);
        });
        if (order.size() > kMaxIdentities)
        {
            order.resize(kMaxIdentities);
            inventory.truncated = true;
        }
        constexpr auto kDropped = std::numeric_limits<std::uint32_t>::max();
        std::vector<std::uint32_t> finalId(identityById.size(), kDropped);
        for (std::uint32_t i = 0; i < order.size(); ++i)
        {
            finalId[order[i]] = i;
            inventory.identities.push_back({identityById[order[i]].first, identityById[order[i]].second, identityCommits[order[i]]});
        }
        const auto remapAuthors = [&finalId](const std::vector<std::uint32_t>& ids)
        {
            std::vector<std::uint32_t> out;
            out.reserve(ids.size());
            for (const auto id : ids)
                if (finalId[id] != kDropped) out.push_back(finalId[id]);
            std::ranges::sort(out);
            return out;
        };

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
                                                          .maxBlobBytes = stats.maxBlobBytes,
                                                          .authors = remapAuthors(stats.authors)});
        }
        std::ranges::sort(inventory.paths, [](const auto& a, const auto& b)
        {
            if (a.path == b.path) return a.isDirectory && !b.isDirectory;
            return pathLess(a.path, b.path);
        });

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
