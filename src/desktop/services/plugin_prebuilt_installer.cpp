#include "desktop/services/plugin_prebuilt_installer.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/repo_path_safety.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"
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
#include <chrono>
#include <filesystem>
#include <system_error>

namespace gf::desktop::services
{
    namespace
    {
        using plugins::bo::ArchiveKind;
        using plugins::bo::PluginDescriptor;
        using plugins::bo::PluginError;
        using plugins::bo::PluginErrorCode;
        using plugins::bo::PluginOrigin;
        using plugins::bo::PluginReleaseAsset;
        using plugins::ports::ExternalProcessRequest;
        using plugins::ports::PluginInstallProgress;
        using plugins::ports::PluginInstallProgressCallback;
        using plugins::ports::PluginInstallResult;
        using plugins::ports::PluginInstallStage;

        constexpr std::uint64_t kMaxDownloadBytes = 100ULL * 1024ULL * 1024ULL; // 100 MiB safety cap
        constexpr int kMaxRedirects = 5;

        [[nodiscard]] bool isAllowedHost(const QString& lowerHost)
        {
            return lowerHost == QStringLiteral("github.com")
                || lowerHost == QStringLiteral("objects.githubusercontent.com")
                || lowerHost == QStringLiteral("release-assets.githubusercontent.com")
                // Single-file script plugins (git-filter-repo) are published as a file of the release tag.
                || lowerHost == QStringLiteral("raw.githubusercontent.com");
        }

        [[nodiscard]] std::string normalizedArchiveMember(const std::string_view raw)
        {
            std::string_view trimmed = core::trim(raw);
            while (trimmed.starts_with("./"))
            {
                trimmed.remove_prefix(2);
            }
            std::string out(trimmed);
            std::replace(out.begin(), out.end(), '\\', '/');
            return out;
        }

        [[nodiscard]] std::filesystem::path findSystemTarExecutable(
            const plugins::ports::IExternalProcessRunner& runner)
        {
#ifdef _WIN32
            std::error_code ec;
            if (const auto sysRootEnv = core::getEnvVar("SystemRoot"); sysRootEnv && !sysRootEnv->empty())
            {
                const auto candidate = core::utf8ToPath(*sysRootEnv) / "System32" / "tar.exe";
                if (candidate.is_absolute() && std::filesystem::is_regular_file(candidate, ec) && !ec)
                {
                    return candidate;
                }
            }
            if (const auto fallback = core::utf8ToPath(std::string("C:/Windows/System32/tar.exe"));
                std::filesystem::is_regular_file(fallback, ec) && !ec)
            {
                return fallback;
            }
            if (auto found = runner.findExecutableInPath("tar"))
            {
                return *found;
            }
            return {};
#else
            if (auto found = runner.findExecutableInPath("tar"))
            {
                return *found;
            }
            return {};
#endif
        }

        struct StagingDirGuard
        {
            std::filesystem::path dir;
            ~StagingDirGuard()
            {
                if (!dir.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove_all(dir, ec);
                }
            }
        };
    } // namespace

    PluginPrebuiltInstaller::PluginPrebuiltInstaller(std::filesystem::path pluginsRoot,
                                                     plugins::ports::IExternalProcessRunner& processRunner,
                                                     DownloadTransport customTransport)
        : m_pluginsRoot(std::move(pluginsRoot))
        , m_processRunner(processRunner)
        , m_customTransport(std::move(customTransport))
    {
    }

    std::filesystem::path PluginPrebuiltInstaller::findSystemTar(const plugins::ports::IExternalProcessRunner& runner)
    {
        return findSystemTarExecutable(runner);
    }

    bool PluginPrebuiltInstaller::isAllowedDownloadUrl(const QUrl& url)
    {
        if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0)
        {
            return false;
        }
        if (url.port() != -1 && url.port() != 443)
        {
            return false;
        }
        return isAllowedHost(url.host().toLower());
    }

    bool PluginPrebuiltInstaller::isSafeArchiveMemberName(const std::string_view memberName) noexcept
    {
        if (memberName.empty()) return false;
        for (const unsigned char ch : memberName)
        {
            if (ch < 0x20u) return false;
        }
        if (memberName.front() == '/' || memberName.front() == '\\') return false;
        if (memberName.size() >= 2 && memberName[1] == ':') return false; // Windows drive prefix

        std::size_t pos = 0;
        while (pos <= memberName.size())
        {
            std::size_t sep = memberName.find_first_of("/\\", pos);
            if (sep == std::string_view::npos) sep = memberName.size();
            const std::string_view segment = memberName.substr(pos, sep - pos);
            if (segment == "..") return false;
            if (sep == memberName.size()) break;
            pos = sep + 1;
        }
        return true;
    }

    std::expected<std::string, PluginError>
    PluginPrebuiltInstaller::computeFileSha256Hex(const std::filesystem::path& filePath)
    {
        QFile file(pathToQString(filePath));
        if (!file.open(QIODevice::ReadOnly))
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Unable to open downloaded plugin file for checksum verification."
            });
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file))
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Failed while computing SHA-256 checksum."
            });
        }
        return hash.result().toHex().toLower().toStdString();
    }

    std::expected<void, PluginError>
    PluginPrebuiltInstaller::downloadWithQt(const QUrl& initialUrl,
                                            const std::filesystem::path& destinationFile,
                                            const std::uint64_t maxBytes,
                                            const PluginInstallProgressCallback& onProgress,
                                            const std::stop_token stopToken) const
    {
        QNetworkAccessManager nam;
        QUrl currentUrl = initialUrl;

        for (int redirectCount = 0; redirectCount <= kMaxRedirects; ++redirectCount)
        {
            if (stopToken.stop_requested())
            {
                return std::unexpected(PluginError{PluginErrorCode::Cancelled, "Download cancelled."});
            }
            if (!isAllowedDownloadUrl(currentUrl))
            {
                return std::unexpected(PluginError{
                    .code = PluginErrorCode::NetworkError,
                    .message = "Download URL is not in the official HTTPS host allowlist."
                });
            }

            QFile outFile(pathToQString(destinationFile));
            if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                return std::unexpected(PluginError{
                    .code = PluginErrorCode::ExtractionError,
                    .message = "Unable to create staging file for plugin download."
                });
            }

            QNetworkRequest req(currentUrl);
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
            req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("GitFlux-PluginInstaller"));

            QNetworkReply* reply = nam.get(req);
            QEventLoop loop;
            QTimer stopPollTimer;
            stopPollTimer.setInterval(50);

            std::uint64_t receivedBytes = 0;
            bool sizeExceeded = false;
            bool writeFailed = false;
            bool cancelled = false;

            QObject::connect(&stopPollTimer, &QTimer::timeout, [&]()
            {
                if (stopToken.stop_requested())
                {
                    cancelled = true;
                    reply->abort();
                }
            });

            QObject::connect(reply, &QNetworkReply::readyRead, [&]()
            {
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (status >= 300 && status < 400)
                {
                    // Discard redirect body; we will follow Location manually.
                    reply->readAll();
                    return;
                }
                const QByteArray chunk = reply->readAll();
                if (chunk.isEmpty()) return;
                receivedBytes += static_cast<std::uint64_t>(chunk.size());
                if (receivedBytes > maxBytes)
                {
                    sizeExceeded = true;
                    reply->abort();
                    return;
                }
                if (outFile.write(chunk) != chunk.size())
                {
                    writeFailed = true;
                    reply->abort();
                }
            });

            QObject::connect(reply, &QNetworkReply::downloadProgress,
                             [&](const qint64 bytesRec, const qint64 bytesTot)
                             {
                                 if (onProgress && bytesRec >= 0)
                                 {
                                     onProgress(PluginInstallProgress{
                                         .stage = PluginInstallStage::Downloading,
                                         .bytesReceived = static_cast<std::uint64_t>(bytesRec),
                                         .bytesTotal = bytesTot > 0 ? static_cast<std::uint64_t>(bytesTot) : 0ULL
                                     });
                                 }
                             });

            QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            stopPollTimer.start();
            loop.exec();
            stopPollTimer.stop();

            outFile.flush();
            outFile.close();

            const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QUrl redirectTarget = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            const auto netErr = reply->error();
            const QString errString = reply->errorString();
            reply->deleteLater();

            if (cancelled || stopToken.stop_requested())
            {
                return std::unexpected(PluginError{PluginErrorCode::Cancelled, "Download cancelled."});
            }
            if (sizeExceeded)
            {
                return std::unexpected(PluginError{
                    .code = PluginErrorCode::NetworkError,
                    .message = "Downloaded plugin exceeds the maximum allowed file size."
                });
            }
            if (writeFailed)
            {
                return std::unexpected(PluginError{
                    .code = PluginErrorCode::ExtractionError,
                    .message = "Failed to write downloaded plugin payload to disk."
                });
            }
            if (httpStatus >= 300 && httpStatus < 400 && redirectTarget.isValid())
            {
                currentUrl = currentUrl.resolved(redirectTarget);
                continue;
            }
            if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300)
            {
                return std::unexpected(PluginError{
                    .code = PluginErrorCode::NetworkError,
                    .message = "Plugin download failed (HTTP " + std::to_string(httpStatus) + "): "
                        + errString.toStdString()
                });
            }
            return {};
        }

        return std::unexpected(PluginError{
            .code = PluginErrorCode::NetworkError,
            .message = "Too many HTTP redirects while downloading plugin."
        });
    }

    std::vector<std::string> PluginPrebuiltInstaller::buildTarListArguments(
        const ArchiveKind archiveKind, const std::filesystem::path& archivePath)
    {
        return {
            archiveKind == ArchiveKind::TarGz ? "-tzf" : "-tf",
            core::pathToUtf8(archivePath)
        };
    }

    std::vector<std::string> PluginPrebuiltInstaller::buildTarExtractArguments(
        const ArchiveKind archiveKind,
        const std::filesystem::path& archivePath,
        const std::filesystem::path& extractDir,
        const std::string_view exactMember)
    {
        return {
            archiveKind == ArchiveKind::TarGz ? "-xzf" : "-xf",
            core::pathToUtf8(archivePath),
            "-C",
            core::pathToUtf8(extractDir),
            "--",
            std::string(exactMember)
        };
    }

    std::expected<std::filesystem::path, PluginError>
    PluginPrebuiltInstaller::extractSingleBinaryFromArchive(const ArchiveKind archiveKind,
                                                            const std::filesystem::path& archivePath,
                                                            const std::filesystem::path& extractDir,
                                                            const std::string_view expectedMember,
                                                            const std::stop_token stopToken) const
    {
        if (!isSafeArchiveMemberName(expectedMember))
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Archive binary member name failed safety validation."
            });
        }

        const auto tarExe = findSystemTarExecutable(m_processRunner);
        if (tarExe.empty())
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "System 'tar' utility is required to extract this plugin archive."
            });
        }

        // 1. Inspect archive table of contents before extracting anything (Zip-Slip / traversal defense).
        ExternalProcessRequest listReq;
        listReq.executable = tarExe;
        listReq.arguments = buildTarListArguments(archiveKind, archivePath);
        listReq.timeout = std::chrono::seconds(30);
        listReq.maxOutputBytes = 4U * 1024U * 1024U;

        const auto listRes = m_processRunner.run(listReq, stopToken);
        if (!listRes || listRes->exitCode != 0)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Unable to inspect plugin archive contents."
            });
        }

        const std::string targetNorm = normalizedArchiveMember(expectedMember);
        bool foundTarget = false;
        std::string exactMemberInArchive;
        std::size_t pos = 0;
        const std::string_view listing = listRes->stdOut;
        while (pos < listing.size())
        {
            std::size_t nl = listing.find('\n', pos);
            if (nl == std::string_view::npos) nl = listing.size();
            std::string_view line = listing.substr(pos, nl - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (!line.empty())
            {
                if (!isSafeArchiveMemberName(line))
                {
                    return std::unexpected(PluginError{
                        .code = PluginErrorCode::ExtractionError,
                        .message = "Plugin archive contains an unsafe entry path (Zip-Slip rejected)."
                    });
                }
                if (normalizedArchiveMember(line) == targetNorm)
                {
                    foundTarget = true;
                    exactMemberInArchive = std::string(line);
                }
            }
            pos = nl + 1;
        }

        if (!foundTarget)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Expected plugin binary was not found inside the downloaded archive."
            });
        }

        // 2. Extract only the single validated binary member into extractDir.
        std::error_code ec;
        std::filesystem::create_directories(extractDir, ec);
        if (ec)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Unable to create temporary extraction directory."
            });
        }

        ExternalProcessRequest extractReq;
        extractReq.executable = tarExe;
        extractReq.arguments = buildTarExtractArguments(archiveKind, archivePath, extractDir, exactMemberInArchive);
        extractReq.timeout = std::chrono::seconds(60);
        extractReq.maxOutputBytes = 1024U * 1024U;

        const auto extractRes = m_processRunner.run(extractReq, stopToken);
        if (!extractRes || extractRes->exitCode != 0)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Failed to extract plugin binary from archive."
            });
        }

        const auto resolved = core::resolvePathInsideRepo(
            extractDir, targetNorm, core::RepoSymlinkPolicy::RejectAll);
        if (!resolved || !std::filesystem::is_regular_file(*resolved, ec) || ec)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Extracted plugin binary failed regular-file/symlink verification."
            });
        }
        return *resolved;
    }

    std::expected<PluginInstallResult, PluginError>
    PluginPrebuiltInstaller::installPrebuilt(const PluginDescriptor& descriptor,
                                             const PluginReleaseAsset& asset,
                                             const PluginInstallProgressCallback onProgress,
                                             const std::stop_token stopToken)
    {
        if (descriptor.origin != PluginOrigin::Official)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ThirdPartyPluginsDisabled,
                .message = "Third-party plugin installation is disabled."
            });
        }
        if (!plugins::bl::PluginSettingsCodec::isValidIdentifier(descriptor.id)
            || descriptor.latestVersion.empty()
            || descriptor.latestVersion.find_first_of("/\\") != std::string::npos
            || descriptor.latestVersion.find("..") != std::string::npos)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::InvalidArgument,
                .message = "Invalid plugin identifier or version."
            });
        }

        const QUrl downloadUrl(QString::fromStdString(asset.downloadUrl));
        if (!m_customTransport && !isAllowedDownloadUrl(downloadUrl))
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::NetworkError,
                .message = "Plugin release URL is not on an allowed official HTTPS host."
            });
        }

        std::error_code ec;
        std::filesystem::create_directories(m_pluginsRoot, ec);
        if (ec)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Unable to create plugins directory: " + ec.message()
            });
        }

        const std::filesystem::path stagingDir =
            m_pluginsRoot / ".staging" / core::utf8ToPath(core::generateUniqueId(descriptor.id));
        StagingDirGuard stagingGuard{stagingDir};
        std::filesystem::create_directories(stagingDir, ec);
        if (ec)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Unable to create staging directory: " + ec.message()
            });
        }

        const std::filesystem::path downloadedFile = stagingDir / "payload.bin";
        if (onProgress)
        {
            onProgress(PluginInstallProgress{PluginInstallStage::Downloading, 0, asset.expectedSizeBytes});
        }

        const auto dlRes = m_customTransport
                               ? m_customTransport(downloadUrl, downloadedFile, kMaxDownloadBytes, onProgress, stopToken)
                               : downloadWithQt(downloadUrl, downloadedFile, kMaxDownloadBytes, onProgress, stopToken);
        if (!dlRes) return std::unexpected(dlRes.error());

        if (stopToken.stop_requested())
        {
            return std::unexpected(PluginError{PluginErrorCode::Cancelled, "Installation cancelled."});
        }

        // Verify SHA-256 digest before touching or extracting anything.
        if (onProgress)
        {
            onProgress(PluginInstallProgress{PluginInstallStage::VerifyingChecksum, 0, 0});
        }
        const auto actualHash = computeFileSha256Hex(downloadedFile);
        if (!actualHash) return std::unexpected(actualHash.error());

        const std::string expectedHash = core::toLowerAscii(asset.sha256Hex);
        if (expectedHash.size() != 64 || *actualHash != expectedHash)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ChecksumMismatch,
                .message = "SHA-256 checksum mismatch for downloaded plugin binary."
            });
        }

        // Prepare binary from raw executable or archive.
        std::filesystem::path stagedBinary;
        if (asset.archiveKind == ArchiveKind::RawExecutable)
        {
            stagedBinary = downloadedFile;
        }
        else
        {
            if (onProgress)
            {
                onProgress(PluginInstallProgress{PluginInstallStage::Extracting, 0, 0});
            }
            auto extracted = extractSingleBinaryFromArchive(
                asset.archiveKind, downloadedFile, stagingDir / "extracted", asset.binaryRelativePathInArchive,
                stopToken);
            if (!extracted) return std::unexpected(extracted.error());
            stagedBinary = std::move(*extracted);
        }

        if (onProgress)
        {
            onProgress(PluginInstallProgress{PluginInstallStage::Finalizing, 0, 0});
        }

        std::string binaryFileName = descriptor.executableBaseName;
#ifdef _WIN32
        // A script plugin keeps its own name: it is run by an interpreter, never by Windows itself.
        if (descriptor.runtime == plugins::bo::PluginRuntime::Native
            && !core::toLowerAscii(binaryFileName).ends_with(".exe"))
        {
            binaryFileName.append(".exe");
        }
#endif

        const std::filesystem::path pluginDir = m_pluginsRoot / core::utf8ToPath(descriptor.id);
        const std::filesystem::path versionDir = pluginDir / core::utf8ToPath(descriptor.latestVersion);
        const std::filesystem::path finalBinaryPath = versionDir / core::utf8ToPath(binaryFileName);

        std::filesystem::create_directories(versionDir, ec);
        if (ec)
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::ExtractionError,
                .message = "Unable to create plugin destination directory."
            });
        }

        // Replace existing target binary cleanly.
        std::filesystem::remove(finalBinaryPath, ec);
        ec.clear();
        std::filesystem::rename(stagedBinary, finalBinaryPath, ec);
        if (ec)
        {
            ec.clear();
            std::filesystem::copy_file(stagedBinary, finalBinaryPath,
                                       std::filesystem::copy_options::overwrite_existing, ec);
            if (ec)
            {
                return std::unexpected(PluginError{
                    .code = PluginErrorCode::ExtractionError,
                    .message = "Unable to place verified plugin binary in destination folder."
                });
            }
        }

#ifndef _WIN32
        std::filesystem::permissions(
            finalBinaryPath,
            std::filesystem::perms::owner_read | std::filesystem::perms::owner_write | std::filesystem::perms::owner_exec
                | std::filesystem::perms::group_read | std::filesystem::perms::group_exec
                | std::filesystem::perms::others_read | std::filesystem::perms::others_exec,
            std::filesystem::perm_options::replace, ec);
#endif

        // Remove older managed versions of this plugin.
        for (const auto& entry : std::filesystem::directory_iterator(pluginDir, ec))
        {
            if (entry.path() != versionDir)
            {
                std::error_code rmEc;
                std::filesystem::remove_all(entry.path(), rmEc);
            }
        }

        return PluginInstallResult{
            .version = descriptor.latestVersion,
            .installedBinaryPath = finalBinaryPath
        };
    }

    std::expected<void, PluginError>
    PluginPrebuiltInstaller::uninstallManaged(const std::string_view pluginId)
    {
        if (!plugins::bl::PluginSettingsCodec::isValidIdentifier(pluginId))
        {
            return std::unexpected(PluginError{
                .code = PluginErrorCode::InvalidArgument,
                .message = "Invalid plugin identifier."
            });
        }
        const std::filesystem::path pluginDir = m_pluginsRoot / core::utf8ToPath(pluginId);
        std::error_code ec;
        if (std::filesystem::exists(pluginDir, ec) && !ec)
        {
            std::filesystem::remove_all(pluginDir, ec);
            if (ec)
            {
                return std::unexpected(PluginError{
                    .code = PluginErrorCode::ExtractionError,
                    .message = "Unable to remove managed plugin directory: " + ec.message()
                });
            }
        }
        return {};
    }
} // namespace gf::desktop::services
