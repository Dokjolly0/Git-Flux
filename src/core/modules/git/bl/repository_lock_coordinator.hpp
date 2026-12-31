#pragma once

#include <filesystem>
#include "core/shared/utf8_path.hpp"
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace gf::git::bl
{
    /// Thread-safe coordinator for per-repository mutual exclusion locks.
/// Ensures that concurrent write operations (stage, commit, discard)
/// on the same physical repository are serialized deterministically,
/// while allowing full concurrency across distinct repositories.
    class RepositoryLockCoordinator
    {
    public:
        static RepositoryLockCoordinator& instance()
        {
            static RepositoryLockCoordinator coordinator;
            return coordinator;
        }

        [[nodiscard]] std::unique_lock<std::mutex> acquire(const std::filesystem::path& repoPath)
        {
            return std::unique_lock(*mutexFor(repoPath));
        }

        /// Non-blocking variant: returns an unlocked guard when another operation holds this repository's lock.
        [[nodiscard]] std::unique_lock<std::mutex> tryAcquire(const std::filesystem::path& repoPath)
        {
            return std::unique_lock(*mutexFor(repoPath), std::try_to_lock);
        }

    private:
        RepositoryLockCoordinator() = default;
        ~RepositoryLockCoordinator() = default;

        [[nodiscard]] std::shared_ptr<std::mutex> mutexFor(const std::filesystem::path& repoPath)
        {
            std::error_code ec;
            const auto canonicalPath = std::filesystem::weakly_canonical(repoPath, ec);
            std::string key = core::pathToUtf8(ec ? repoPath.lexically_normal() : canonicalPath);

            std::scoped_lock lock(m_mapMutex);
            if (const auto it = m_locks.find(key); it == m_locks.end())
            {
                auto repoMutex = std::make_shared<std::mutex>();
                m_locks.emplace(std::move(key), repoMutex);
                return repoMutex;
            }
            else
            {
                return it->second;
            }
        }

        std::mutex m_mapMutex;
        std::unordered_map<std::string, std::shared_ptr<std::mutex>> m_locks;
    };
} // namespace gf::git::bl
