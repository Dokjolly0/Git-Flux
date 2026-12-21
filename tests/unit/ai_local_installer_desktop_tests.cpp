#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/local_engine_catalog.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/local_engine_installer.hpp"
#include "infrastructure/process/native_external_process_runner.hpp"
#include "support/fake_file_server.hpp"
#include "support/qt_test_app.hpp"

#include <QCryptographicHash>
#include <QTest>

#include <filesystem>
#include <fstream>
#include <optional>
#include <thread>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

// Task 7.5b: downloads of the managed local engine, against a loopback server.

using gf::ai::bo::LocalInstallError;
using gf::ai::bo::LocalInstallErrorKind;
using gf::ai::bo::LocalModel;
using gf::ai::bo::LocalWorkerPackage;
using gf::ai::bo::LocalWorkerRelease;
using gf::desktop::services::LocalEngineInstaller;
namespace fs = std::filesystem;

namespace
{
    struct TempDir
    {
        fs::path path;
        explicit TempDir(const char* name) : path(fs::temp_directory_path() / name)
        {
            fs::remove_all(path);
            fs::create_directories(path);
        }
        ~TempDir()
        {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    };

    std::string sha256(const QByteArray& data)
    {
        return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().toStdString();
    }

    QByteArray payload(const int size)
    {
        QByteArray data(size, Qt::Uninitialized);
        for (int i = 0; i < size; ++i) data[i] = static_cast<char>((i * 31 + 7) % 251);
        return data;
    }

    bool loopback(const QUrl& url)
    {
        return url.scheme() == QStringLiteral("http") && url.host() == QStringLiteral("127.0.0.1");
    }

    struct QtApp
    {
        QtApp() { gf::tests::ensureQtApp(); } // before the server: its socket needs the application's dispatcher
    };

    struct Rig
    {
        QtApp app;
        TempDir dir{"gf_local_engine_installer_test"};
        FakeFileServer server;
        gf::infra::process::NativeExternalProcessRunner runner;
        std::optional<std::uint64_t> freeBytes; // nullopt: unknown
        int spaceChecks = 0;
        bool fullAfterFirstCheck = false; // the disk fills up once the download started
        LocalEngineInstaller installer{dir.path / "ai", runner,
                                       LocalEngineInstaller::Options{.modelUrls = loopback, .workerUrls = loopback,
                                                                     .freeSpace = [this](const fs::path&)
                                                                     {
                                                                         ++spaceChecks;
                                                                         if (fullAfterFirstCheck && spaceChecks > 1)
                                                                         {
                                                                             return std::optional<std::uint64_t>(1024);
                                                                         }
                                                                         return freeBytes;
                                                                     }}};
        QByteArray weights = payload(300 * 1024 + 17);
        LocalModel model;

        Rig()
        {
            server.files.insert("/m.gguf", weights);
            model = gf::ai::bl::LocalEngineCatalog::recommendedModel();
            model.artifact = {.url = server.url("/m.gguf").toStdString(),
                              .bytes = static_cast<std::uint64_t>(weights.size()),
                              .sha256 = sha256(weights)};
        }

        /// Runs a blocking install on a worker while the test thread serves the files.
        template <typename Call>
        auto run(Call call, std::stop_source* stop = nullptr, const int stopAfterMs = -1)
        {
            std::optional<decltype(call(std::stop_token{}))> result;
            std::stop_source local;
            std::stop_source& source = stop ? *stop : local;
            std::jthread worker([&]() { result = call(source.get_token()); });
            if (stopAfterMs >= 0)
            {
                QTest::qWait(stopAfterMs);
                source.request_stop();
            }
            REQUIRE(QTest::qWaitFor([&]() { return result.has_value(); }, 15000));
            return *result;
        }

        auto installModel()
        {
            return run([this](std::stop_token stop) { return installer.installModel(model, {}, stop); });
        }

        [[nodiscard]] fs::path partial() const
        {
            return dir.path / "ai" / "models" / ".partial" / gf::core::utf8ToPath(model.artifact.sha256 + ".part");
        }
    };

    QByteArray readAll(const fs::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return QByteArray::fromStdString(std::string(std::istreambuf_iterator<char>(in), {}));
    }
} // namespace

TEST_CASE("A model downloads, verifies and lands as data", "[desktop][ai][local]")
{
    Rig rig;
    std::vector<LocalEngineInstaller::Progress> progress;
    const auto installed = rig.run([&](std::stop_token stop)
    { return rig.installer.installModel(rig.model, [&](const auto& p) { progress.push_back(p); }, stop); });
    REQUIRE(installed.has_value());
    CHECK(*installed == rig.dir.path / "ai" / "models" / "qwen3-1.7b-q8_0" / "Qwen3-1.7B-Q8_0.gguf");
    CHECK(readAll(*installed) == rig.weights);
    CHECK_FALSE(fs::exists(rig.partial()));
    REQUIRE_FALSE(progress.empty());
    CHECK(progress.back().verifying);
    CHECK(progress.back().total == static_cast<std::uint64_t>(rig.weights.size()));
#ifndef _WIN32
    const auto perms = fs::status(*installed).permissions();
    CHECK((perms & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) == fs::perms::none);
#endif
    CHECK(rig.installer.installedModel(rig.model) == *installed);

    // A second install does not download again
    const auto requests = rig.server.served.size();
    CHECK(rig.installModel().has_value());
    CHECK(rig.server.served.size() == requests);

    REQUIRE(rig.installer.removeModel(rig.model).has_value());
    CHECK_FALSE(rig.installer.installedModel(rig.model).has_value());
    CHECK_FALSE(fs::exists(installed->parent_path()));
}

TEST_CASE("An interrupted model download resumes with Range", "[desktop][ai][local]")
{
    Rig rig;
    rig.server.cutAfter = 100 * 1024;
    const auto first = rig.installModel();
    REQUIRE_FALSE(first.has_value());
    CHECK(first.error().kind == LocalInstallErrorKind::Network);
    CHECK(rig.installer.partialBytes(rig.model) == 100 * 1024);
    CHECK_FALSE(rig.installer.installedModel(rig.model).has_value());

    rig.server.cutAfter = -1;
    const auto second = rig.installModel();
    REQUIRE(second.has_value());
    CHECK(readAll(*second) == rig.weights);
    CHECK(rig.server.served.back().range == "bytes=102400-");
    CHECK(rig.installer.partialBytes(rig.model) == 0);
}

TEST_CASE("Resuming survives a server that ignores Range or redirects", "[desktop][ai][local]")
{
    Rig rig;
    rig.server.cutAfter = 50 * 1024;
    REQUIRE_FALSE(rig.installModel().has_value());

    SECTION("200 instead of 206: the download starts again")
    {
        rig.server.cutAfter = -1;
        rig.server.ignoreRange = true;
        const auto installed = rig.installModel();
        REQUIRE(installed.has_value());
        CHECK(readAll(*installed) == rig.weights);
    }
    SECTION("a redirect keeps the Range header")
    {
        rig.server.cutAfter = -1;
        rig.server.redirects.insert("/start", rig.server.url("/m.gguf").toUtf8());
        rig.model.artifact.url = rig.server.url("/start").toStdString();
        const auto installed = rig.installModel();
        REQUIRE(installed.has_value());
        CHECK(rig.server.served.back().path == "/m.gguf");
        CHECK(rig.server.served.back().range == "bytes=51200-");
    }
    SECTION("a resume at the wrong offset drops the partial file")
    {
        rig.server.cutAfter = -1;
        rig.server.wrongRangeStart = 0;
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(rig.installer.partialBytes(rig.model) == 0);
        rig.server.wrongRangeStart = -1;
        CHECK(rig.installModel().has_value());
    }
}

TEST_CASE("Bad downloads never become a model", "[desktop][ai][local]")
{
    Rig rig;
    SECTION("wrong digest")
    {
        rig.model.artifact.sha256 = std::string(64, 'a');
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::ChecksumMismatch);
        CHECK(rig.installer.partialBytes(rig.model) == 0); // a corrupt file is not resumed
    }
    SECTION("truncated: the server ends early with a short body")
    {
        rig.model.artifact.bytes += 10; // the catalog expects more than the server has
        rig.model.artifact.sha256 = sha256(rig.weights + QByteArray(10, 'x'));
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::ChecksumMismatch);
    }
    SECTION("more bytes than declared")
    {
        rig.server.trailing = QByteArray(4096, 'z');
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::TooLarge);
        CHECK(rig.installer.partialBytes(rig.model) == 0);
    }
    SECTION("not enough space: nothing is requested")
    {
        rig.freeBytes = LocalEngineInstaller::kSpaceMargin + 1000;
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::NotEnoughSpace);
        CHECK(rig.server.served.empty());
    }
    SECTION("a host outside the policy, also after a redirect")
    {
        rig.server.redirects.insert("/start", "https://example.com/m.gguf");
        rig.model.artifact.url = rig.server.url("/start").toStdString();
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::Network);
        CHECK(rig.server.served.size() == 1);
    }
    SECTION("an invalid catalog entry")
    {
        rig.model.fileName = "../escape.gguf";
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::InvalidCatalog);
    }
    CHECK_FALSE(rig.installer.installedModel(rig.model).has_value());
}

TEST_CASE("Cancelling a model download keeps the partial file", "[desktop][ai][local]")
{
    Rig rig;
    std::stop_source stop;
    stop.request_stop();
    const auto failed = rig.run([&](std::stop_token token) { return rig.installer.installModel(rig.model, {}, token); }, &stop);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().kind == LocalInstallErrorKind::Cancelled);
    CHECK_FALSE(rig.installer.installedModel(rig.model).has_value());
}

#ifndef _WIN32
namespace
{
    /// A full disk, for this process only: files cannot grow past `bytes` (EFBIG instead of the SIGXFSZ signal).
    struct FileSizeLimit
    {
        rlimit previous{};
        void (*previousHandler)(int) = SIG_DFL;
        explicit FileSizeLimit(const rlim_t bytes)
        {
            REQUIRE(getrlimit(RLIMIT_FSIZE, &previous) == 0);
            previousHandler = std::signal(SIGXFSZ, SIG_IGN);
            rlimit limited = previous;
            limited.rlim_cur = bytes;
            REQUIRE(setrlimit(RLIMIT_FSIZE, &limited) == 0);
        }
        ~FileSizeLimit()
        {
            setrlimit(RLIMIT_FSIZE, &previous);
            std::signal(SIGXFSZ, previousHandler);
        }
    };
} // namespace

TEST_CASE("A disk that fills up mid-download keeps a resumable partial file", "[desktop][ai][local]")
{
    Rig rig;
    const fs::path partial = rig.dir.path / "ai" / "models" / ".partial" / (rig.model.artifact.sha256 + ".part");
    {
        const FileSizeLimit limit(100 * 1024);
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::Io);
    }
    REQUIRE(fs::exists(partial));
    const auto kept = fs::file_size(partial);
    CHECK(kept > 0);
    CHECK(kept <= 100 * 1024);
    CHECK_FALSE(rig.installer.installedModel(rig.model).has_value());

    // When the free space really ran out the error says so: free space is checked again after the failure
    {
        const FileSizeLimit limit(200 * 1024);
        rig.spaceChecks = 0;
        rig.fullAfterFirstCheck = true;
        const auto failed = rig.installModel();
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == LocalInstallErrorKind::NotEnoughSpace);
        CHECK(rig.spaceChecks == 2); // before the download and after the failed write
        rig.fullAfterFirstCheck = false;
    }
    CHECK(fs::file_size(partial) >= kept); // resumed, never truncated

    // Room again: the download resumes and the digest holds
    const auto installed = rig.installModel();
    REQUIRE(installed.has_value());
    CHECK(readAll(*installed) == rig.weights);
    CHECK_FALSE(fs::exists(partial));
}

namespace
{
    LocalWorkerRelease releaseNamed(const std::string& version)
    {
        LocalWorkerRelease release;
        release.version = version;
        return release;
    }

    /// A worker package built with the system tar from `files` (name -> content).
    QByteArray tarGz(const fs::path& scratch, const std::vector<std::pair<std::string, std::string>>& files,
                     const std::string& extraTarArgs = {})
    {
        const fs::path src = scratch / "pkg-src";
        fs::remove_all(src);
        fs::create_directories(src);
        std::string names;
        for (const auto& [name, content] : files)
        {
            if (content == "@link") fs::create_symlink("/etc/hostname", src / name);
            else
            {
                fs::create_directories((src / name).parent_path());
                std::ofstream(src / name, std::ios::binary) << content;
            }
            names += " '" + name + "'";
        }
        const fs::path archive = scratch / "pkg.tar.gz";
        const std::string command = "tar -czf '" + archive.string() + "' -C '" + src.string() + "' " + extraTarArgs + names;
        REQUIRE(std::system(command.c_str()) == 0);
        return readAll(archive);
    }
} // namespace

TEST_CASE("The worker package installs flat, with only the worker executable", "[desktop][ai][local]")
{
    Rig rig;
    const LocalWorkerRelease release = releaseNamed("1");
    const auto package = [&](const QByteArray& archive)
    {
        rig.server.files.insert("/w.tar.gz", archive);
        return LocalWorkerPackage{.platform = gf::plugins::bo::PlatformTarget::LinuxX64,
                                  .archive = gf::plugins::bo::ArchiveKind::TarGz,
                                  .artifact = {.url = rig.server.url("/w.tar.gz").toStdString(),
                                               .bytes = static_cast<std::uint64_t>(archive.size()),
                                               .sha256 = sha256(archive)}};
    };
    const auto install = [&](const LocalWorkerPackage& p)
    { return rig.run([&](std::stop_token stop) { return rig.installer.installWorker(release, p, {}, stop); }); };

    const auto good = package(tarGz(rig.dir.path, {{"gf_llm_worker", "#!/bin/sh\n"}, {"libllama.so.0", "lib"},
                                                   {"libggml-cpu-haswell.so", "cpu"}}));
    const auto installed = install(good);
    REQUIRE(installed.has_value());
    CHECK(*installed == rig.dir.path / "ai" / "engine" / "1" / "gf_llm_worker");
    CHECK(rig.installer.installedWorker(release) == *installed);
    CHECK((fs::status(*installed).permissions() & fs::perms::owner_exec) != fs::perms::none);
    CHECK((fs::status(installed->parent_path() / "libllama.so.0").permissions() & fs::perms::owner_exec) == fs::perms::none);
    CHECK_FALSE(fs::exists(rig.dir.path / "ai" / ".staging" / "x")); // staging cleaned
    std::size_t staged = 0;
    for ([[maybe_unused]] const auto& entry : fs::directory_iterator(rig.dir.path / "ai" / ".staging")) ++staged;
    CHECK(staged == 0);

    SECTION("a package with a folder, a link or no worker is refused and the installed one stays")
    {
        const auto nested = package(tarGz(rig.dir.path, {{"gf_llm_worker", "x"}, {"lib/evil.so", "x"}}));
        CHECK(install(nested).error().kind == LocalInstallErrorKind::UnsafeArchive);
        const auto linked = package(tarGz(rig.dir.path, {{"gf_llm_worker", "x"}, {"libggml.so", "@link"}}));
        CHECK(install(linked).error().kind == LocalInstallErrorKind::UnsafeArchive);
        const auto missing = package(tarGz(rig.dir.path, {{"libllama.so", "x"}}));
        CHECK(install(missing).error().kind == LocalInstallErrorKind::UnsafeArchive);
        auto tampered = good;
        tampered.artifact.sha256 = std::string(64, '0');
        rig.server.files.insert("/w.tar.gz", tarGz(rig.dir.path, {{"gf_llm_worker", "#!/bin/sh\n"}, {"libllama.so.0", "lib"},
                                                                  {"libggml-cpu-haswell.so", "cpu"}}));
        // The declared size must match, or the download stops as TooLarge before the hash is checked
        tampered.artifact.bytes = static_cast<std::uint64_t>(rig.server.files.value("/w.tar.gz").size());
        CHECK(install(tampered).error().kind == LocalInstallErrorKind::ChecksumMismatch);
        CHECK(rig.installer.installedWorker(release) == *installed);
        CHECK(readAll(installed->parent_path() / "libllama.so.0") == "lib");
    }
    SECTION("a newer version replaces the older one")
    {
        const LocalWorkerRelease next = releaseNamed("2");
        // Task 7.9: until the update the v1 answers as the older worker; a folder in progress is never one
        CHECK_FALSE(rig.installer.olderWorker(release).has_value());
        CHECK(rig.installer.olderWorker(next) == *installed);
        fs::create_directories(rig.dir.path / "ai" / "engine" / ".9.incoming");
        std::ofstream(rig.dir.path / "ai" / "engine" / ".9.incoming" / LocalEngineInstaller::workerFileName()) << "x";
        CHECK(rig.installer.olderWorker(next) == *installed);
        const auto updated = rig.run([&](std::stop_token stop) { return rig.installer.installWorker(next, good, {}, stop); });
        REQUIRE(updated.has_value());
        CHECK_FALSE(fs::exists(rig.dir.path / "ai" / "engine" / "1"));
        CHECK_FALSE(rig.installer.installedWorker(release).has_value());
        CHECK_FALSE(rig.installer.olderWorker(next).has_value());
        REQUIRE(rig.installer.removeWorker().has_value());
        CHECK_FALSE(rig.installer.installedWorker(next).has_value());
    }
    SECTION("an invalid release is refused before any download")
    {
        const LocalWorkerRelease bad = releaseNamed("../1");
        const auto requests = rig.server.served.size();
        CHECK(install(good).has_value());
        const auto refused = rig.run([&](std::stop_token stop) { return rig.installer.installWorker(bad, good, {}, stop); });
        CHECK(refused.error().kind == LocalInstallErrorKind::InvalidCatalog);
        CHECK(rig.server.served.size() == requests + 1);
    }
}
#endif
