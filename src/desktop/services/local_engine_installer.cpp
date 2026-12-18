#include "desktop/services/local_engine_installer.hpp"

#include "core/modules/ai/bl/local_engine_catalog.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/plugin_prebuilt_installer.hpp"
#include "desktop/services/qt_path.hpp"

#include <QCryptographicHash>
#include <QEventLoop>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>
#include <array>
#include <system_error>

namespace gf::desktop::services
{
    namespace
    {
        using ai::bo::LocalInstallError;
        using ai::bo::LocalInstallErrorKind;
        namespace fs = std::filesystem;

        constexpr int kMaxRedirects = 5;
        constexpr std::size_t kMaxArchiveMembers = 64;

        std::unexpected<LocalInstallError> failure(const LocalInstallErrorKind kind, std::string message)
        {
            return std::unexpected(LocalInstallError{.kind = kind, .message = std::move(message)});
        }

        struct FolderGuard
        {
            fs::path dir;
            ~FolderGuard()
            {
                std::error_code ec;
                if (!dir.empty()) fs::remove_all(dir, ec);
            }
        };

        void setDataPermissions([[maybe_unused]] const fs::path& file, [[maybe_unused]] const bool executable)
        {
#ifndef _WIN32
            using fs::perms;
            perms mode = perms::owner_read | perms::owner_write | perms::group_read | perms::others_read;
            if (executable) mode |= perms::owner_exec | perms::group_exec | perms::others_exec;
            std::error_code ec;
            fs::permissions(file, mode, fs::perm_options::replace, ec);
#endif
        }

        std::optional<std::uint64_t> systemFreeSpace(const fs::path& folder)
        {
            std::error_code ec;
            const auto info = fs::space(folder, ec);
            if (ec) return std::nullopt;
            return static_cast<std::uint64_t>(info.available);
        }

        /// "bytes <start>-<end>/<total>" starting at `start`.
        bool contentRangeStartsAt(const QByteArray& header, const std::uint64_t start)
        {
            const QByteArray prefix = "bytes " + QByteArray::number(static_cast<qulonglong>(start)) + "-";
            return header.trimmed().startsWith(prefix);
        }

        std::string normalizedMember(std::string_view raw)
        {
            while (raw.starts_with("./")) raw.remove_prefix(2);
            while (!raw.empty() && (raw.back() == '\r' || raw.back() == ' ')) raw.remove_suffix(1);
            return std::string(raw);
        }
    } // namespace

    LocalEngineInstaller::LocalEngineInstaller(fs::path root, plugins::ports::IExternalProcessRunner& processRunner, Options options)
        : m_root(std::move(root))
        , m_processRunner(processRunner)
        , m_options(std::move(options))
    {
        if (!m_options.modelUrls)
        {
            m_options.modelUrls = [](const QUrl& url)
            { return ai::bl::LocalEngineCatalog::isAllowedModelUrl(url.toString(QUrl::FullyEncoded).toStdString()); };
        }
        if (!m_options.workerUrls)
        {
            m_options.workerUrls = [](const QUrl& url)
            { return ai::bl::LocalEngineCatalog::isAllowedWorkerUrl(url.toString(QUrl::FullyEncoded).toStdString()); };
        }
        if (!m_options.freeSpace) m_options.freeSpace = systemFreeSpace;
    }

    std::string LocalEngineInstaller::workerFileName()
    {
#ifdef _WIN32
        return "gf_llm_worker.exe";
#else
        return "gf_llm_worker";
#endif
    }

    std::expected<std::string, LocalInstallError> LocalEngineInstaller::sha256Of(const fs::path& file, const std::stop_token stop)
    {
        QFile input(pathToQString(file));
        if (!input.open(QIODevice::ReadOnly)) return failure(LocalInstallErrorKind::Io, "The downloaded file cannot be read.");
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray buffer(4 * 1024 * 1024, Qt::Uninitialized);
        while (true)
        {
            if (stop.stop_requested()) return failure(LocalInstallErrorKind::Cancelled, "Cancelled.");
            const qint64 read = input.read(buffer.data(), buffer.size());
            if (read < 0) return failure(LocalInstallErrorKind::Io, "The downloaded file cannot be read.");
            if (read == 0) break;
            hash.addData(QByteArrayView(buffer.constData(), read));
        }
        return hash.result().toHex().toStdString();
    }

    std::expected<void, LocalInstallError> LocalEngineInstaller::checkSpace(const fs::path& folder, const std::uint64_t needed) const
    {
        const auto available = m_options.freeSpace(folder);
        if (available && *available < needed + kSpaceMargin)
        {
            return failure(LocalInstallErrorKind::NotEnoughSpace, "Not enough free disk space.");
        }
        return {};
    }

    std::expected<void, LocalInstallError> LocalEngineInstaller::download(const QUrl& initialUrl, const fs::path& file,
                                                                         const std::uint64_t expectedBytes, const UrlPolicy& policy,
                                                                         const ProgressCallback& onProgress,
                                                                         const std::stop_token stop) const
    {
        std::error_code ec;
        std::uint64_t have = fs::is_regular_file(file, ec) ? static_cast<std::uint64_t>(fs::file_size(file, ec)) : 0;
        if (ec || have > expectedBytes)
        {
            fs::remove(file, ec);
            have = 0;
        }
        if (have == expectedBytes && have > 0) return {};

        QNetworkAccessManager network;
        QUrl url = initialUrl;
        for (int redirects = 0; redirects <= kMaxRedirects; ++redirects)
        {
            if (stop.stop_requested()) return failure(LocalInstallErrorKind::Cancelled, "Cancelled.");
            if (!policy(url)) return failure(LocalInstallErrorKind::Network, "The download URL is not on an allowed HTTPS host.");

            QNetworkRequest request(url);
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
            request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("GitFlux-LocalEngine"));
            if (have > 0) request.setRawHeader("Range", "bytes=" + QByteArray::number(static_cast<qulonglong>(have)) + "-");

            QFile output(pathToQString(file));
            QNetworkReply* reply = network.get(request);
            QEventLoop loop;
            QTimer stopPoll;
            stopPoll.setInterval(50);
            bool opened = false;
            bool cancelled = false;
            bool tooLarge = false;
            bool writeFailed = false;
            bool badRange = false;
            std::uint64_t received = have;

            QObject::connect(&stopPoll, &QTimer::timeout, reply, [&]()
            {
                if (stop.stop_requested())
                {
                    cancelled = true;
                    reply->abort();
                }
            });
            QObject::connect(reply, &QNetworkReply::readyRead, reply, [&]()
            {
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (status != 200 && status != 206)
                {
                    reply->readAll(); // redirect or error body: never written
                    return;
                }
                if (!opened)
                {
                    if (status == 206 && !contentRangeStartsAt(reply->rawHeader("Content-Range"), have))
                    {
                        badRange = true;
                        reply->abort();
                        return;
                    }
                    if (status == 200) received = 0; // the server ignored Range: start again
                    // Unbuffered: a full disk fails this write, not a later flush whose result is easy to lose
                    const auto mode = (status == 206 ? QIODevice::Append : QIODevice::WriteOnly | QIODevice::Truncate)
                        | QIODevice::Unbuffered;
                    if (!output.open(mode))
                    {
                        writeFailed = true;
                        reply->abort();
                        return;
                    }
                    opened = true;
                }
                const QByteArray chunk = reply->readAll();
                received += static_cast<std::uint64_t>(chunk.size());
                if (received > expectedBytes)
                {
                    tooLarge = true;
                    reply->abort();
                    return;
                }
                if (output.write(chunk) != chunk.size())
                {
                    writeFailed = true;
                    reply->abort();
                    return;
                }
                if (onProgress) onProgress(Progress{.received = received, .total = expectedBytes});
            });
            QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            stopPoll.start();
            if (!reply->isFinished()) loop.exec();
            stopPoll.stop();
            if (opened)
            {
                if (!output.flush()) writeFailed = true;
                output.close();
            }

            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QUrl target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            const auto error = reply->error();
            reply->deleteLater();

            if (cancelled || stop.stop_requested()) return failure(LocalInstallErrorKind::Cancelled, "Cancelled.");
            if (tooLarge)
            {
                fs::remove(file, ec);
                return failure(LocalInstallErrorKind::TooLarge, "The server sent more bytes than the catalog declares.");
            }
            if (writeFailed)
            {
                // What was written is a valid prefix and stays for a resume once there is room again
                const auto have = fs::is_regular_file(file, ec) ? static_cast<std::uint64_t>(fs::file_size(file, ec)) : 0;
                if (!checkSpace(file.parent_path(), expectedBytes - std::min(have, expectedBytes)))
                {
                    return failure(LocalInstallErrorKind::NotEnoughSpace, "The disk filled up during the download.");
                }
                return failure(LocalInstallErrorKind::Io, "The download cannot be written to disk.");
            }
            if (badRange)
            {
                fs::remove(file, ec); // the next attempt starts from zero
                return failure(LocalInstallErrorKind::Network, "The server resumed the download at the wrong offset.");
            }
            if (status >= 300 && status < 400 && target.isValid())
            {
                url = url.resolved(target);
                continue;
            }
            if (status == 416)
            {
                fs::remove(file, ec);
                return failure(LocalInstallErrorKind::Network, "The server refused to resume the download.");
            }
            if (error != QNetworkReply::NoError || (status != 200 && status != 206))
            {
                // The partial file stays: the next attempt resumes it
                return failure(LocalInstallErrorKind::Network, "The download failed (HTTP " + std::to_string(status) + ").");
            }
            return {};
        }
        return failure(LocalInstallErrorKind::Network, "Too many redirects.");
    }

    // ----- models -----

    fs::path LocalEngineInstaller::partialPath(const ai::bo::LocalModel& model) const
    {
        return m_root / "models" / ".partial" / core::utf8ToPath(model.artifact.sha256 + ".part");
    }

    std::expected<fs::path, LocalInstallError> LocalEngineInstaller::installModel(const ai::bo::LocalModel& model,
                                                                                 const ProgressCallback& onProgress,
                                                                                 const std::stop_token stop)
    {
        if (!ai::bl::LocalEngineCatalog::isWellFormed(model)) return failure(LocalInstallErrorKind::InvalidCatalog, "Invalid model entry.");
        if (auto installed = installedModel(model)) return *installed;

        std::error_code ec;
        const fs::path part = partialPath(model);
        fs::create_directories(part.parent_path(), ec);
        if (ec) return failure(LocalInstallErrorKind::Io, "The models folder cannot be created.");
        const std::uint64_t have = partialBytes(model);
        if (auto space = checkSpace(part.parent_path(), model.artifact.bytes - std::min(have, model.artifact.bytes)); !space)
        {
            return std::unexpected(space.error());
        }

        const QUrl url(QString::fromStdString(model.artifact.url), QUrl::StrictMode);
        if (auto downloaded = download(url, part, model.artifact.bytes, m_options.modelUrls, onProgress, stop); !downloaded)
        {
            return std::unexpected(downloaded.error());
        }

        if (onProgress) onProgress(Progress{.received = model.artifact.bytes, .total = model.artifact.bytes, .verifying = true});
        const auto size = fs::file_size(part, ec);
        if (ec || size != model.artifact.bytes)
        {
            fs::remove(part, ec);
            return failure(LocalInstallErrorKind::ChecksumMismatch, "The downloaded model has the wrong size.");
        }
        const auto digest = sha256Of(part, stop);
        if (!digest) return std::unexpected(digest.error()); // cancelled while verifying: the file is kept
        if (*digest != model.artifact.sha256)
        {
            fs::remove(part, ec);
            return failure(LocalInstallErrorKind::ChecksumMismatch, "The downloaded model does not match its SHA-256.");
        }

        const fs::path folder = m_root / "models" / core::utf8ToPath(model.id);
        const fs::path target = folder / core::utf8ToPath(model.fileName);
        fs::create_directories(folder, ec);
        setDataPermissions(part, false);
        fs::rename(part, target, ec);
        if (ec) return failure(LocalInstallErrorKind::Io, "The model cannot be moved into place.");
        return target;
    }

    std::optional<fs::path> LocalEngineInstaller::installedModel(const ai::bo::LocalModel& model) const
    {
        if (!ai::bl::LocalEngineCatalog::isWellFormed(model)) return std::nullopt;
        const fs::path target = m_root / "models" / core::utf8ToPath(model.id) / core::utf8ToPath(model.fileName);
        std::error_code ec;
        const auto status = fs::symlink_status(target, ec);
        if (ec || !fs::is_regular_file(status)) return std::nullopt;
        if (fs::file_size(target, ec) != model.artifact.bytes || ec) return std::nullopt;
        return target;
    }

    std::uint64_t LocalEngineInstaller::partialBytes(const ai::bo::LocalModel& model) const
    {
        if (!ai::bl::LocalEngineCatalog::isWellFormed(model)) return 0;
        std::error_code ec;
        const fs::path part = partialPath(model);
        if (!fs::is_regular_file(fs::symlink_status(part, ec))) return 0;
        const auto size = fs::file_size(part, ec);
        return ec ? 0 : static_cast<std::uint64_t>(size);
    }

    std::expected<void, LocalInstallError> LocalEngineInstaller::removeModel(const ai::bo::LocalModel& model)
    {
        if (!ai::bl::LocalEngineCatalog::isWellFormed(model)) return failure(LocalInstallErrorKind::InvalidCatalog, "Invalid model entry.");
        std::error_code ec;
        fs::remove(partialPath(model), ec);
        fs::remove_all(m_root / "models" / core::utf8ToPath(model.id), ec);
        if (ec) return failure(LocalInstallErrorKind::Io, "The model cannot be removed.");
        return {};
    }

    // ----- worker -----

    std::expected<void, LocalInstallError> LocalEngineInstaller::extractFlat(const plugins::bo::ArchiveKind kind,
                                                                            const fs::path& archive, const fs::path& into,
                                                                            const std::stop_token stop) const
    {
        const auto tar = PluginPrebuiltInstaller::findSystemTar(m_processRunner);
        if (tar.empty()) return failure(LocalInstallErrorKind::Io, "The system 'tar' utility is required.");

        plugins::ports::ExternalProcessRequest list;
        list.executable = tar;
        list.arguments = PluginPrebuiltInstaller::buildTarListArguments(kind, archive);
        list.timeout = std::chrono::seconds(30);
        list.maxOutputBytes = 1024 * 1024;
        const auto listed = m_processRunner.run(list, stop);
        if (stop.stop_requested()) return failure(LocalInstallErrorKind::Cancelled, "Cancelled.");
        if (!listed || listed->exitCode != 0) return failure(LocalInstallErrorKind::UnsafeArchive, "The archive cannot be read.");

        // Only plain names at the top level: no folders, no traversal, no drive letters
        std::vector<std::string> members;
        std::size_t start = 0;
        const std::string& text = listed->stdOut;
        while (start < text.size())
        {
            std::size_t end = text.find('\n', start);
            if (end == std::string::npos) end = text.size();
            const std::string member = normalizedMember(std::string_view(text).substr(start, end - start));
            start = end + 1;
            if (member.empty()) continue;
            if (!PluginPrebuiltInstaller::isSafeArchiveMemberName(member) || member.find_first_of("/\\:") != std::string::npos)
            {
                return failure(LocalInstallErrorKind::UnsafeArchive, "The archive contains a path that is not a plain file name.");
            }
            members.push_back(member);
        }
        if (members.empty() || members.size() > kMaxArchiveMembers)
        {
            return failure(LocalInstallErrorKind::UnsafeArchive, "The archive has an unexpected number of files.");
        }

        std::error_code ec;
        fs::create_directories(into, ec);
        if (ec) return failure(LocalInstallErrorKind::Io, "The staging folder cannot be created.");
        plugins::ports::ExternalProcessRequest extract;
        extract.executable = tar;
        extract.arguments = {kind == plugins::bo::ArchiveKind::TarGz ? "-xzf" : "-xf", core::pathToUtf8(archive), "-C",
                             core::pathToUtf8(into)};
        extract.timeout = std::chrono::seconds(120);
        extract.maxOutputBytes = 1024 * 1024;
        const auto extracted = m_processRunner.run(extract, stop);
        if (stop.stop_requested()) return failure(LocalInstallErrorKind::Cancelled, "Cancelled.");
        if (!extracted || extracted->exitCode != 0) return failure(LocalInstallErrorKind::UnsafeArchive, "The archive cannot be extracted.");

        // What landed must be exactly regular files: a link or a folder fails the whole install
        for (const auto& entry : fs::directory_iterator(into, ec))
        {
            const auto status = fs::symlink_status(entry.path(), ec);
            if (ec || !fs::is_regular_file(status))
            {
                return failure(LocalInstallErrorKind::UnsafeArchive, "The archive contains a link or a folder.");
            }
        }
        return {};
    }

    std::expected<fs::path, LocalInstallError> LocalEngineInstaller::installWorker(const ai::bo::LocalWorkerRelease& release,
                                                                                  const ai::bo::LocalWorkerPackage& package,
                                                                                  const ProgressCallback& onProgress,
                                                                                  const std::stop_token stop)
    {
        const bool versionOk = !release.version.empty() && release.version.size() <= 32
            && std::ranges::all_of(release.version, [](const char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '.' || c == '-'; })
            && !release.version.starts_with('.');
        if (!versionOk || release.protocol != ai::bo::LocalEngineRequest::kProtocol)
        {
            return failure(LocalInstallErrorKind::InvalidCatalog, "Invalid worker release.");
        }
        // The default policy also validates the URL; a test policy (loopback) replaces only that check
        const bool shapeOk = package.artifact.bytes > 0 && package.artifact.sha256.size() == 64
            && package.archive != plugins::bo::ArchiveKind::RawExecutable;
        if (!shapeOk) return failure(LocalInstallErrorKind::InvalidCatalog, "Invalid worker package.");

        std::error_code ec;
        const fs::path staging = m_root / ".staging" / core::utf8ToPath(core::generateUniqueId("worker"));
        FolderGuard guard{staging};
        fs::create_directories(staging, ec);
        if (ec) return failure(LocalInstallErrorKind::Io, "The staging folder cannot be created.");
        // The archive, then its files (libraries and CPU variants are about the archive's size again)
        if (auto space = checkSpace(staging, package.artifact.bytes * 4); !space) return std::unexpected(space.error());

        const fs::path archive = staging / "package.bin";
        const QUrl url(QString::fromStdString(package.artifact.url), QUrl::StrictMode);
        if (auto downloaded = download(url, archive, package.artifact.bytes, m_options.workerUrls, onProgress, stop); !downloaded)
        {
            return std::unexpected(downloaded.error());
        }
        if (onProgress) onProgress(Progress{.received = package.artifact.bytes, .total = package.artifact.bytes, .verifying = true});
        if (fs::file_size(archive, ec) != package.artifact.bytes || ec)
        {
            return failure(LocalInstallErrorKind::ChecksumMismatch, "The downloaded worker has the wrong size.");
        }
        const auto digest = sha256Of(archive, stop);
        if (!digest) return std::unexpected(digest.error());
        if (*digest != package.artifact.sha256)
        {
            return failure(LocalInstallErrorKind::ChecksumMismatch, "The downloaded worker does not match its SHA-256.");
        }

        const fs::path files = staging / "files";
        if (auto extracted = extractFlat(package.archive, archive, files, stop); !extracted) return std::unexpected(extracted.error());
        const std::string executable = workerFileName();
        if (!fs::is_regular_file(fs::symlink_status(files / executable, ec)))
        {
            return failure(LocalInstallErrorKind::UnsafeArchive, "The archive does not contain the worker.");
        }
        for (const auto& entry : fs::directory_iterator(files, ec))
        {
            setDataPermissions(entry.path(), entry.path().filename() == core::utf8ToPath(executable));
        }

        // Swap: the previous version stays until the new one is in place
        const fs::path engine = m_root / "engine";
        const fs::path target = engine / core::utf8ToPath(release.version);
        const fs::path incoming = engine / core::utf8ToPath("." + release.version + ".incoming");
        fs::create_directories(engine, ec);
        fs::remove_all(incoming, ec);
        fs::rename(files, incoming, ec);
        if (ec) return failure(LocalInstallErrorKind::Io, "The worker cannot be moved into place.");
        fs::remove_all(target, ec);
        fs::rename(incoming, target, ec);
        if (ec)
        {
            fs::remove_all(incoming, ec);
            return failure(LocalInstallErrorKind::Io, "The worker cannot be moved into place.");
        }
        for (const auto& entry : fs::directory_iterator(engine, ec))
        {
            if (entry.path() != target)
            {
                std::error_code removeEc;
                fs::remove_all(entry.path(), removeEc); // older versions
            }
        }
        return target / executable;
    }

    std::optional<fs::path> LocalEngineInstaller::installedWorker(const ai::bo::LocalWorkerRelease& release) const
    {
        if (release.version.empty() || release.version.find_first_of("/\\") != std::string::npos || release.version.starts_with('.'))
        {
            return std::nullopt;
        }
        const fs::path worker = m_root / "engine" / core::utf8ToPath(release.version) / workerFileName();
        std::error_code ec;
        return fs::is_regular_file(fs::symlink_status(worker, ec)) ? std::optional(worker) : std::nullopt;
    }

    std::optional<fs::path> LocalEngineInstaller::olderWorker(const ai::bo::LocalWorkerRelease& release) const
    {
        std::optional<fs::path> best;
        unsigned long bestVersion = 0;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(m_root / "engine", ec))
        {
            const std::string name = core::pathToUtf8(entry.path().filename());
            // Version folders only: digits, never the folder of an install in progress (".2.incoming")
            if (name.empty() || name == release.version || !std::ranges::all_of(name, [](const char c) { return c >= '0' && c <= '9'; }))
            {
                continue;
            }
            const fs::path worker = entry.path() / workerFileName();
            std::error_code fileEc;
            if (!fs::is_regular_file(fs::symlink_status(worker, fileEc))) continue;
            const unsigned long version = std::stoul(name.size() > 9 ? name.substr(0, 9) : name);
            if (!best || version > bestVersion)
            {
                best = worker;
                bestVersion = version;
            }
        }
        return best;
    }

    std::expected<void, LocalInstallError> LocalEngineInstaller::removeWorker()
    {
        std::error_code ec;
        fs::remove_all(m_root / "engine", ec);
        if (ec) return failure(LocalInstallErrorKind::Io, "The worker cannot be removed.");
        return {};
    }
} // namespace gf::desktop::services
