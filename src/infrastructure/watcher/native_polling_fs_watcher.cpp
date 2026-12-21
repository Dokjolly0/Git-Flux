#include "infrastructure/watcher/native_polling_fs_watcher.hpp"
#include "core/shared/utf8_path.hpp"
#include "core/modules/git/bl/git_dir_resolver.hpp"

#include <algorithm>
#include <ranges>
#include <system_error>

namespace gf::infra::watcher
{
    namespace
    {
        std::filesystem::file_time_type safeGetMtime(const std::filesystem::path& p) noexcept
        {
            std::error_code ec;
            const auto t = std::filesystem::last_write_time(p, ec);
            if (ec)
            {
                return std::filesystem::file_time_type::min();
            }
            return t;
        }

        std::filesystem::file_time_type safeGetMaxRefsMtime(const std::filesystem::path& refsDir) noexcept
        {
            std::error_code ec;
            auto maxTime = safeGetMtime(refsDir);
            if (!std::filesystem::exists(refsDir, ec))
            {
                return maxTime;
            }
            for (std::filesystem::recursive_directory_iterator it(refsDir,
                                                                  std::filesystem::directory_options::skip_permission_denied,
                                                                  ec), end;
                 it != end && !ec; it.increment(ec))
            {
                // Folders too: deleting a ref (branch delete) changes only its folder's time. A folder's time is
                // read from the folder itself: on Windows the entry carries the time listed in its parent, which
                // NTFS updates lazily for folders, so a deleted branch went unseen
                const auto t = it->is_directory(ec) ? std::filesystem::last_write_time(it->path(), ec) : it->last_write_time(ec);
                if (!ec && t > maxTime)
                {
                    maxTime = t;
                }
                ec.clear();
            }
            return maxTime;
        }
    } // namespace

    NativePollingFsWatcher::NativePollingFsWatcher(const Milliseconds pollInterval)
        : m_pollInterval(pollInterval)
    {
    }

    NativePollingFsWatcher::~NativePollingFsWatcher()
    {
        stop();
    }

    std::expected<void, git::ports::FsWatcherError>
    NativePollingFsWatcher::watchRepository(const std::filesystem::path& repoPath)
    {
        if (repoPath.empty())
        {
            return std::unexpected(git::ports::FsWatcherError{"Empty repository path"});
        }

        if (std::error_code ec; !std::filesystem::exists(repoPath, ec) || !std::filesystem::is_directory(repoPath, ec))
        {
            return std::unexpected(git::ports::FsWatcherError{
                "Repository directory does not exist: " + core::pathToUtf8(repoPath)
            });
        }

        std::lock_guard lock(m_mutex);
        std::string key = core::pathToUtf8(repoPath.lexically_normal());

        if (!m_watched.contains(key))
        {
            RepoSnapshots snap;
            snap.repoPath = repoPath;
            const auto dirs = gf::git::bl::resolveGitDirs(repoPath);
            snap.gitDir = dirs ? dirs->gitDir : repoPath / ".git";
            snap.commonDir = dirs ? dirs->commonDir : snap.gitDir;
            snap.headMtime = safeGetMtime(snap.gitDir / "HEAD");
            snap.indexMtime = safeGetMtime(snap.gitDir / "index");
            snap.refsMtime = safeGetMaxRefsMtime(snap.commonDir / "refs");
            snap.packedRefsMtime = safeGetMtime(snap.commonDir / "packed-refs");
            snap.rootMtime = safeGetMtime(repoPath);
            snap.initialized = true;

            m_watched.emplace(std::move(key), std::move(snap));
        }

        return {};
    }

    std::expected<void, git::ports::FsWatcherError>
    NativePollingFsWatcher::unwatchRepository(const std::filesystem::path& repoPath)
    {
        std::lock_guard lock(m_mutex);
        const std::string key = core::pathToUtf8(repoPath.lexically_normal());
        m_watched.erase(key);
        return {};
    }

    bool NativePollingFsWatcher::isWatching(const std::filesystem::path& repoPath) const
    {
        std::lock_guard lock(m_mutex);
        const std::string key = core::pathToUtf8(repoPath.lexically_normal());
        return m_watched.contains(key);
    }

    void NativePollingFsWatcher::setEventCallback(git::ports::FsRawEventCallback callback)
    {
        std::unique_lock lock(m_mutex);
        m_callback = std::move(callback);
        const auto self = std::this_thread::get_id();
        m_callbackIdleCv.wait(lock, [this, self]
        {
            return std::ranges::all_of(m_activeCallbackThreads, [self](const std::thread::id id) { return id == self; });
        });
    }

    void NativePollingFsWatcher::start()
    {
        std::lock_guard lock(m_mutex);
        if (m_running.exchange(true))
        {
            return;
        }

        m_workerThread = std::jthread([this](std::stop_token stopToken)
        {
            workerLoop(std::move(stopToken));
        });
    }

    void NativePollingFsWatcher::stop()
    {
        std::jthread worker;
        {
            // Each worker owns its own stop_token: even if another thread immediately calls start()
            // after we release m_mutex, this worker's stop_token remains requested and exits promptly.
            std::lock_guard lock(m_mutex);
            if (!m_running.exchange(false))
            {
                return;
            }
            worker = std::move(m_workerThread);
            worker.request_stop();
        }

        m_cv.notify_all();
        if (worker.joinable())
        {
            if (worker.get_id() == std::this_thread::get_id())
            {
                // Never self-join when stop() is called re-entrantly from inside the callback.
                worker.detach();
            }
            else
            {
                worker.join();
            }
        }
    }

    void NativePollingFsWatcher::pollOnce()
    {
        git::ports::FsRawEventCallback cb;
        std::vector<git::bo::FsRawEvent> eventsToEmit;

        // 1. What to look at, copied under the lock
        struct Probe
        {
            std::string key;
            std::filesystem::path repoPath, gitDir, commonDir;
            std::filesystem::file_time_type head, index, refs, packedRefs, root;
        };
        std::vector<Probe> probes;
        {
            std::lock_guard lock(m_mutex);
            probes.reserve(m_watched.size());
            for (const auto& [key, snap] : m_watched)
            {
                probes.push_back(Probe{.key = key, .repoPath = snap.repoPath, .gitDir = snap.gitDir,
                                       .commonDir = snap.commonDir});
            }
        }
        // 2. The file system scan (recursive refs walk) without the lock: watch/unwatch/isWatching, called
        //    from the GUI thread, no longer wait for it
        for (auto& probe : probes)
        {
            probe.head = safeGetMtime(probe.gitDir / "HEAD");
            probe.index = safeGetMtime(probe.gitDir / "index");
            probe.refs = safeGetMaxRefsMtime(probe.commonDir / "refs");
            probe.packedRefs = safeGetMtime(probe.commonDir / "packed-refs");
            probe.root = safeGetMtime(probe.repoPath);
        }
        // 3. Compare and update under the lock (a repository unwatched meanwhile is skipped)
        {
            std::lock_guard lock(m_mutex);
            cb = m_callback;

            for (const auto& probe : probes)
            {
                const auto found = m_watched.find(probe.key);
                if (found == m_watched.end()) continue;
                auto& snap = found->second;
                // Events still name ".git/..." under the working tree: the classifier only needs the role
                const auto currentHead = probe.head;
                const auto currentIndex = probe.index;
                const auto currentRefs = probe.refs;
                const auto currentPackedRefs = probe.packedRefs;
                const auto currentRoot = probe.root;

                if (!snap.initialized)
                {
                    snap.headMtime = currentHead;
                    snap.indexMtime = currentIndex;
                    snap.refsMtime = currentRefs;
                    snap.packedRefsMtime = currentPackedRefs;
                    snap.rootMtime = currentRoot;
                    snap.initialized = true;
                    continue;
                }

                if (currentHead != snap.headMtime)
                {
                    snap.headMtime = currentHead;
                    eventsToEmit.push_back(git::bo::FsRawEvent{
                        .repositoryPath = snap.repoPath,
                        .changedPath = snap.repoPath / ".git" / "HEAD",
                        .changeType = git::bo::FsChangeType::Modified
                    });
                }

                if (currentIndex != snap.indexMtime)
                {
                    snap.indexMtime = currentIndex;
                    eventsToEmit.push_back(git::bo::FsRawEvent{
                        .repositoryPath = snap.repoPath,
                        .changedPath = snap.repoPath / ".git" / "index",
                        .changeType = git::bo::FsChangeType::Modified
                    });
                }

                if (currentRefs != snap.refsMtime)
                {
                    snap.refsMtime = currentRefs;
                    eventsToEmit.push_back(git::bo::FsRawEvent{
                        .repositoryPath = snap.repoPath,
                        .changedPath = snap.repoPath / ".git" / "refs",
                        .changeType = git::bo::FsChangeType::Modified
                    });
                }

                if (currentPackedRefs != snap.packedRefsMtime)
                {
                    snap.packedRefsMtime = currentPackedRefs;
                    eventsToEmit.push_back(git::bo::FsRawEvent{
                        .repositoryPath = snap.repoPath,
                        .changedPath = snap.repoPath / ".git" / "packed-refs",
                        .changeType = git::bo::FsChangeType::Modified
                    });
                }

                if (currentRoot != snap.rootMtime)
                {
                    snap.rootMtime = currentRoot;
                    eventsToEmit.push_back(git::bo::FsRawEvent{
                        .repositoryPath = snap.repoPath,
                        .changedPath = snap.repoPath,
                        .changeType = git::bo::FsChangeType::Modified
                    });
                }
            }
        }

        if (cb && !eventsToEmit.empty())
        {
            git::ports::FsRawEventCallback current;
            const auto self = std::this_thread::get_id();
            {
                std::lock_guard lock(m_mutex);
                current = m_callback; // may have been replaced or cleared meanwhile
                if (current)
                {
                    m_activeCallbackThreads.push_back(self);
                }
            }
            if (current)
            {
                struct CallbackScope
                {
                    NativePollingFsWatcher* watcher;
                    std::thread::id tid;
                    ~CallbackScope()
                    {
                        {
                            std::lock_guard lock(watcher->m_mutex);
                            if (const auto it = std::ranges::find(watcher->m_activeCallbackThreads, tid);
                                it != watcher->m_activeCallbackThreads.end())
                            {
                                watcher->m_activeCallbackThreads.erase(it);
                            }
                        }
                        watcher->m_callbackIdleCv.notify_all();
                    }
                } scope{this, self};

                for (const auto& ev : eventsToEmit)
                {
                    current(ev);
                }
            }
        }
    }

    void NativePollingFsWatcher::workerLoop(std::stop_token stopToken)
    {
        std::unique_lock lock(m_mutex);

        while (!stopToken.stop_requested())
        {
            m_cv.wait_for(lock, stopToken, m_pollInterval, [&stopToken]
            {
                return stopToken.stop_requested();
            });

            if (stopToken.stop_requested())
            {
                break;
            }

            lock.unlock();
            pollOnce();
            lock.lock();
        }
    }
} // namespace gf::infra::watcher
