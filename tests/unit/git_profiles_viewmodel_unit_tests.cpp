#include "support/viewmodel_test_prelude.hpp"
#include "support/async_test_utils.hpp"
#include "support/fake_gitea_server.hpp"

TEST_CASE (
"GitProfilesViewModel derives token keys off the GUI thread"
,
"[viewmodel][profiles][async]"
)
 {
    ensureQtApp();
    using gf::desktop::viewmodels::GitProfilesViewModel;

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-profiles-async";
    std::filesystem::remove_all(baseDir);
    std::filesystem::create_directories(baseDir / "home");

    auto connRes = gf::infra::persistence::sqlite::SqliteConnection::openInMemory();
    REQUIRE(connRes.has_value());
    REQUIRE(gf::infra::persistence::sqlite::SchemaMigrator::migrateToLatest(*connRes).has_value());
    gf::infra::persistence::profiles::SqliteProfileStore store(*connRes);
    gf::infra::security::CryptoVault vault(baseDir / "vault");
    gf::infra::git::credentials::SystemCredentialDetector detector(baseDir / "home");
    QNetworkAccessManager nam;
    gf::desktop::services::GitProviderApiClient apiClient(&nam);
    FakeGiteaServer server;

    // A stored custom Gitea profile with an encrypted token
    gf::core::git::bo::GitProviderProfile profile;
    profile.id = "custom_gitea.local";
    profile.providerType = gf::core::git::bo::GitProviderType::Custom;
    profile.displayName = "Local Gitea";
    profile.host = "gitea.local";
    profile.customApiUrl = server.url().toStdString();
    auto secret = vault.encrypt("first-token");
    REQUIRE(secret.has_value());
    profile.tokenSecret = *secret;
    profile.hasToken = true;
    REQUIRE(store.saveProfile(profile).has_value());

    // Reference cost of one key derivation on this machine
    QElapsedTimer kdfTimer;
    kdfTimer.start();
    REQUIRE(vault.decrypt(profile.tokenSecret).has_value());
    const auto kdfMs = kdfTimer.elapsed();

    GitProfilesViewModel vm(store, vault, detector, &apiClient);
    vm.initialize();
    REQUIRE(vm.waitForIdle());

    SECTION("selecting a profile decrypts its token in the background") {
        QElapsedTimer timer;
        timer.start();
        vm.selectProfile("custom_gitea.local");
        const auto selectMs = timer.elapsed();
        CHECK(vm.isFetching());
        INFO("key derivation " << kdfMs << " ms, selectProfile " << selectMs << " ms");
        CHECK(selectMs * 2 < kdfMs + 2); // did not run the derivation on the calling thread

        REQUIRE(waitUntil([&] { return !vm.isFetching(); }));
        REQUIRE(server.authorizations.size() == 1);
        CHECK(server.authorizations.at(0) == "token first-token");
        CHECK(vm.fetchError().isEmpty());
    }

    SECTION("switching away before the token is ready drops the request") {
        vm.selectProfile("custom_gitea.local");
        vm.selectProfile("url");
        CHECK_FALSE(vm.isFetching());
        REQUIRE(vm.waitForIdle());
        waitUntil([] { return false; }, 200); // give a stray request the time to show up
        CHECK(server.authorizations.isEmpty());
        CHECK_FALSE(vm.isFetching());
    }

    SECTION("saving a token encrypts it in the background, then reloads with it") {
        vm.selectProfile("custom_gitea.local");
        REQUIRE(waitUntil([&] { return !vm.isFetching(); }));
        server.authorizations.clear();

        QElapsedTimer timer;
        timer.start();
        vm.saveProfileToken("custom_gitea.local", "  second-token  ", QString());
        CHECK(timer.elapsed() * 2 < kdfMs + 2);

        REQUIRE(vm.waitForIdle());
        REQUIRE(waitUntil([&] { return !server.authorizations.isEmpty() && !vm.isFetching(); }));
        CHECK(server.authorizations.last() == "token second-token");

        auto stored = store.getAllProfiles();
        REQUIRE(stored.has_value());
        const auto it = std::find_if(stored->begin(), stored->end(),
                                     [](const auto& p) { return p.id == "custom_gitea.local"; });
        REQUIRE(it != stored->end());
        auto decrypted = vault.decrypt(it->tokenSecret);
        REQUIRE(decrypted.has_value());
        CHECK(*decrypted == "second-token");
    }

    SECTION("clearing a token while it is still being encrypted keeps it cleared") {
        vm.selectProfile("custom_gitea.local");
        REQUIRE(waitUntil([&] { return !vm.isFetching(); }));
        vm.saveProfileToken("custom_gitea.local", "late-token", QString());
        vm.clearProfileToken("custom_gitea.local"); // before the encryption above finishes
        REQUIRE(vm.waitForIdle());
        waitUntil([] { return false; }, 200);

        auto stored = store.getAllProfiles();
        REQUIRE(stored.has_value());
        const auto it = std::find_if(stored->begin(), stored->end(),
                                     [](const auto& p) { return p.id == "custom_gitea.local"; });
        REQUIRE(it != stored->end());
        CHECK_FALSE(it->hasToken);
        CHECK_FALSE(vm.activeProfileHasToken());
    }

    SECTION("an answer for a superseded listing is ignored") {
        vm.selectProfile("custom_gitea.local");
        REQUIRE(waitUntil([&] { return !vm.isFetching(); }));
        const int rows = vm.remoteReposModel()->rowCount();

        // Late answers of earlier requests (plain profile id, or an old request key)
        emit apiClient.fetchFailed(QStringLiteral("custom_gitea.local"), QStringLiteral("stale failure"));
        emit apiClient.fetchFailed(QStringLiteral("custom_gitea.local") + QChar(0x1F) + QStringLiteral("1"),
                                   QStringLiteral("stale failure"));
        emit apiClient.repositoriesFetched(QStringLiteral("custom_gitea.local"), {});
        CHECK(vm.fetchError().isEmpty());
        CHECK(vm.remoteReposModel()->rowCount() == rows);
    }

    SECTION("a custom profile with a token is added once the token is encrypted") {
        vm.addCustomProfile("git.example.org", "Example Git", "third-token", server.url());
        REQUIRE(vm.waitForIdle());
        CHECK(vm.activeProfileId() == "manual_git.example.org");
        CHECK(vm.activeProfileHasToken());
        REQUIRE(waitUntil([&] { return !server.authorizations.isEmpty() && !vm.isFetching(); }));
        CHECK(server.authorizations.last() == "token third-token");
    }

    SECTION("a server added by hand survives a restart even without 'git' in its host") {
        vm.addCustomProfile("  https://Code.Example.COM/  ", "Code", QString(), server.url(), "alex");
        REQUIRE(vm.waitForIdle());
        CHECK(vm.activeProfileId() == "manual_code.example.com");
        CHECK(vm.activeProfileHost() == "code.example.com");
        CHECK(vm.activeProfileUsername() == "alex");

        // A second view model over the same store simulates restarting the app.
        GitProfilesViewModel restarted(store, vault, detector, &apiClient);
        restarted.initialize();
        REQUIRE(restarted.waitForIdle());
        const auto list = restarted.profiles();
        const auto found = std::ranges::find_if(list, [](const QVariant& v)
        {
            return v.toMap().value("id").toString() == "manual_code.example.com";
        });
        const bool foundProfile = found != list.end();
        REQUIRE(foundProfile);
        CHECK(found->toMap().value("removable").toBool());
    }

    SECTION("a server added by hand can be removed, built-in ones can't") {
        vm.addCustomProfile("forge.lan", QString(), QString(), server.url());
        REQUIRE(vm.waitForIdle());
        REQUIRE(vm.activeProfileId() == "manual_forge.lan");

        vm.removeCustomProfile("manual_forge.lan");
        CHECK(vm.activeProfileId() == "url");
        vm.removeCustomProfile("github");

        auto stored = store.getAllProfiles();
        REQUIRE(stored.has_value());
        CHECK(std::none_of(stored->begin(), stored->end(),
                           [](const auto& p) { return p.id == "manual_forge.lan"; }));
        CHECK(std::any_of(stored->begin(), stored->end(), [](const auto& p) { return p.id == "github"; }));
    }

    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
}

TEST_CASE (
"GitProfilesViewModel links a server added by hand to its ssh config Host alias"
,
"[viewmodel][profiles]"
)
 {
    ensureQtApp();
    using gf::desktop::viewmodels::GitProfilesViewModel;

    // Home LAN setup: the public domain is a Host alias pointing at the LAN IP, SSH on 2222.
    const auto baseDir = std::filesystem::temp_directory_path() / "gf-profiles-ssh-alias";
    std::filesystem::remove_all(baseDir);
    std::filesystem::create_directories(baseDir / "home" / ".ssh");
    { std::ofstream(baseDir / "home" / ".ssh" / "id_ed25519") << "dummy"; }
    {
        std::ofstream cfg(baseDir / "home" / ".ssh" / "config");
        cfg << "Host git.example.dev\n"
               "    HostName 192.168.1.10\n"
               "    Port 2222\n"
               "    User git\n"
               "    IdentityFile ~/.ssh/id_ed25519\n";
    }

    auto connRes = gf::infra::persistence::sqlite::SqliteConnection::openInMemory();
    REQUIRE(connRes.has_value());
    REQUIRE(gf::infra::persistence::sqlite::SchemaMigrator::migrateToLatest(*connRes).has_value());
    gf::infra::persistence::profiles::SqliteProfileStore store(*connRes);
    gf::infra::security::CryptoVault vault(baseDir / "vault");
    gf::infra::git::credentials::SystemCredentialDetector detector(baseDir / "home");
    QNetworkAccessManager nam;
    gf::desktop::services::GitProviderApiClient apiClient(&nam);
    FakeGiteaServer server;

    GitProfilesViewModel vm(store, vault, detector, &apiClient);
    vm.initialize();
    REQUIRE(vm.waitForIdle());

    vm.addCustomProfile("https://git.example.dev/", "Casa", QString(), server.url());
    REQUIRE(vm.waitForIdle());
    CHECK(vm.activeProfileId() == "manual_git.example.dev");
    CHECK(vm.activeProfileHasSsh());

    // After a restart the detected block augments the manual profile instead of duplicating it.
    GitProfilesViewModel restarted(store, vault, detector, &apiClient);
    restarted.initialize();
    REQUIRE(restarted.waitForIdle());
    int customCount = 0;
    for (const auto& v : restarted.profiles())
    {
        const auto id = v.toMap().value("id").toString();
        if (id.startsWith("custom_") || id.startsWith("manual_")) ++customCount;
    }
    CHECK(customCount == 1);
    restarted.selectProfile("manual_git.example.dev");
    CHECK(restarted.activeProfileHasSsh());

    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
}

TEST_CASE (
"GitProfilesViewModel resolves provider icon sources for built-in and custom providers"
,
"[viewmodel][profiles]"
)
 {
    ensureQtApp();
    using gf::desktop::viewmodels::GitProfilesViewModel;

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-profiles-icons";
    std::filesystem::remove_all(baseDir);
    std::filesystem::create_directories(baseDir / "home");

    auto connRes = gf::infra::persistence::sqlite::SqliteConnection::openInMemory();
    REQUIRE(connRes.has_value());
    REQUIRE(gf::infra::persistence::sqlite::SchemaMigrator::migrateToLatest(*connRes).has_value());
    gf::infra::persistence::profiles::SqliteProfileStore store(*connRes);
    gf::infra::security::CryptoVault vault(baseDir / "vault");
    gf::infra::git::credentials::SystemCredentialDetector detector(baseDir / "home");
    QNetworkAccessManager nam;
    gf::desktop::services::GitProviderApiClient apiClient(&nam);
    FakeGiteaServer server;

    GitProfilesViewModel vm(store, vault, detector, &apiClient);
    vm.initialize();
    REQUIRE(vm.waitForIdle());

    vm.addCustomProfile("gitea.example.com", "My Gitea", QString(), server.url());
    REQUIRE(vm.waitForIdle());
    vm.addCustomProfile("forgejo.example.com", "My Forgejo", QString(), server.url());
    REQUIRE(vm.waitForIdle());
    vm.addCustomProfile("codeberg.org", "Codeberg", QString(), server.url());
    REQUIRE(vm.waitForIdle());
    vm.addCustomProfile("git.internal.lan", "Internal Git", QString(), server.url());
    REQUIRE(vm.waitForIdle());

    auto findIcon = [&](const QString& id) -> QString
    {
        for (const auto& entry : vm.profiles())
        {
            const auto map = entry.toMap();
            if (map.value("id").toString() == id) return map.value("iconSource").toString();
        }
        return {};
    };

    const QString prefix = QStringLiteral("qrc:/qt/qml/GitFlux/Desktop/assets/icons/providers/");
    CHECK(findIcon("url") == prefix + "url.png");
    CHECK(findIcon("github") == prefix + "github.png");
    CHECK(findIcon("bitbucket") == prefix + "bitbucket.png");
    CHECK(findIcon("gitlab") == prefix + "gitlab.png");
    CHECK(findIcon("manual_gitea.example.com") == prefix + "gitea.png");
    CHECK(findIcon("manual_forgejo.example.com") == prefix + "forgejo.png");
    CHECK(findIcon("manual_codeberg.org") == prefix + "codeberg.png");
    CHECK(findIcon("manual_git.internal.lan") == prefix + "server.png");

    vm.selectProfile("bitbucket");
    CHECK(vm.activeProfileIconSource() == prefix + "bitbucket.png");
    vm.selectProfile("url");
    CHECK(vm.activeProfileIconSource() == prefix + "url.png");

    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
}

TEST_CASE (
"GitProfilesViewModel checks the SSH key and guides the user when it is rejected"
,
"[viewmodel][profiles][ssh]"
)
 {
    ensureQtApp();
    using gf::desktop::viewmodels::GitProfilesViewModel;

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-profiles-ssh-check";
    std::filesystem::remove_all(baseDir);
    std::filesystem::create_directories(baseDir / "home" / ".ssh");
    { std::ofstream(baseDir / "home" / ".ssh" / "id_ed25519") << "dummy"; }

    // Fake "ssh": answers like GitHub does for an unregistered key (or a greeting when told so).
    // A batch file on Windows (CreateProcess runs .cmd files, not shell scripts), a shell script elsewhere.
    const auto modeFile = baseDir / "mode";
    { std::ofstream(modeFile) << "reject"; }
#ifdef _WIN32
    const auto fakeSsh = baseDir / "fake-ssh.cmd";
    {
        std::ofstream script(fakeSsh);
        script << "@echo off\n"
                  "set /p mode=<\"" << modeFile.string() << "\"\n"
                  "if \"%mode%\"==\"ok\" (\n"
                  "  echo Hi octocat! You've successfully authenticated, but GitHub does not provide shell access.\n"
                  "  exit /b 1\n"
                  ")\n"
                  "echo git@github.com: Permission denied (publickey). 1>&2\n"
                  "exit /b 255\n";
    }
#else
    const auto fakeSsh = baseDir / "fake-ssh.sh";
    {
        std::ofstream script(fakeSsh);
        script << "#!/bin/sh\n"
                  "if [ \"$(cat '" << modeFile.string() << "')\" = ok ]; then\n"
                  "  echo \"Hi octocat! You've successfully authenticated, but GitHub does not provide shell access.\"\n"
                  "  exit 1\n"
                  "fi\n"
                  "echo 'git@github.com: Permission denied (publickey).' >&2\n"
                  "exit 255\n";
    }
#endif
    std::filesystem::permissions(fakeSsh, std::filesystem::perms::owner_all);

    auto connRes = gf::infra::persistence::sqlite::SqliteConnection::openInMemory();
    REQUIRE(connRes.has_value());
    REQUIRE(gf::infra::persistence::sqlite::SchemaMigrator::migrateToLatest(*connRes).has_value());
    gf::infra::persistence::profiles::SqliteProfileStore store(*connRes);
    gf::infra::security::CryptoVault vault(baseDir / "vault");
    gf::infra::git::credentials::SystemCredentialDetector detector(baseDir / "home");
    QNetworkAccessManager nam;
    gf::desktop::services::GitProviderApiClient apiClient(&nam);
    gf::desktop::services::SshConnectionProbe probe;
    probe.setProgram(QString::fromStdString(fakeSsh.string()));

    GitProfilesViewModel vm(store, vault, detector, &apiClient, nullptr, &probe);

    // Whoever reacts to a protocol change (the clone dialog re-reads the clone URL) sees the repository model
    // already on the new protocol. Connected before initialize(): the SSH check can finish, and switch to HTTPS,
    // while waitForIdle() runs the event loop.
    QList<std::pair<QString, QString>> protocolsAtSignal; // (view model, repository model)
    QObject::connect(&vm, &GitProfilesViewModel::selectedProtocolChanged, &vm, [&]
                     { protocolsAtSignal.append({vm.selectedProtocol(), vm.remoteReposModel()->selectedProtocol()}); });

    vm.initialize(); // selects "github", which has the default key ~/.ssh/id_ed25519
    REQUIRE(vm.waitForIdle());
    REQUIRE(vm.activeProfileHasSsh());

    REQUIRE(waitUntil([&] { return vm.sshCheckState() != "checking" && !vm.sshCheckState().isEmpty(); }));
    CHECK(vm.sshCheckState() == "sshKeyRejected");
    CHECK(vm.sshCheckOutput().contains("Permission denied"));
    CHECK(vm.selectedProtocol() == "https"); // switched away from the failing protocol
    CHECK(vm.sshAutoSwitchedToHttps());
    REQUIRE_FALSE(protocolsAtSignal.isEmpty());
    for (const auto& [vmProtocol, modelProtocol] : protocolsAtSignal)
    {
        CHECK(modelProtocol == vmProtocol);
    }
    CHECK(protocolsAtSignal.back().first == QStringLiteral("https"));
    // On HTTPS because of the SSH problem: the SSH card stays, it explains why
    CHECK(vm.sshCheckRelevant());

    // "Host not found": the lookup command suggested must exist on this platform
    const auto dnsSteps = vm.troubleshootingGuide("hostNotFound").value("steps").toList();
    REQUIRE_FALSE(dnsSteps.isEmpty());
    const QString lookup = dnsSteps.first().toMap().value("command").toString();
#if defined(Q_OS_LINUX)
    CHECK(lookup.startsWith("getent hosts "));
#else
    CHECK(lookup.startsWith("nslookup "));
#endif
    CHECK(lookup.endsWith("github.com"));

    const auto guide = vm.troubleshootingGuide("sshKeyRejected");
    CHECK(guide.value("title").toString().contains("GitHub"));
    const auto steps = guide.value("steps").toList();
    REQUIRE(steps.size() >= 3);
    bool hasSettingsLink = false;
    bool hasRecheck = false;
    for (const auto& step : steps)
    {
        const auto m = step.toMap();
        hasSettingsLink = hasSettingsLink || m.value("url").toString() == "https://github.com/settings/keys";
        hasRecheck = hasRecheck || m.value("action").toString() == "recheckSsh";
    }
    CHECK(hasSettingsLink);
    CHECK(hasRecheck);

    // A failure isn't cached: selecting the provider again checks again.
    vm.selectProfile("url");
    vm.selectProfile("github");
    CHECK(vm.sshCheckState() == "checking");
    REQUIRE(waitUntil([&] { return vm.sshCheckState() == "sshKeyRejected"; }));
    CHECK(vm.selectedProtocol() == "https");
    CHECK(vm.sshAutoSwitchedToHttps());

    // The user registers the key: the background re-check picks it up without "checking" flashes
    // and goes back to SSH, since it was the app that moved to HTTPS.
    { std::ofstream(modeFile) << "ok"; }
    vm.recheckSshIfFailing();
    CHECK(vm.sshCheckState() == "sshKeyRejected");
    REQUIRE(waitUntil([&] { return vm.sshCheckState() == "ok"; }));
    CHECK(vm.sshCheckAccount() == "octocat");
    CHECK(vm.selectedProtocol() == "ssh");
    CHECK_FALSE(vm.sshAutoSwitchedToHttps());

    // Once accepted, it's cached and not checked again.
    vm.recheckSshIfFailing();
    vm.selectProfile("url");
    vm.selectProfile("github");
    CHECK(vm.sshCheckState() == "ok");

    // A protocol picked by the user sticks: a failing check no longer moves SSH to HTTPS...
    { std::ofstream(modeFile) << "reject"; }
    vm.chooseProtocol("ssh");
    vm.recheckSsh();
    REQUIRE(waitUntil([&] { return vm.sshCheckState() == "sshKeyRejected"; }));
    CHECK(vm.selectedProtocol() == "ssh");
    CHECK_FALSE(vm.sshAutoSwitchedToHttps());

    // ...and a passing one doesn't move HTTPS back to SSH
    vm.chooseProtocol("https");
    { std::ofstream(modeFile) << "ok"; }
    vm.recheckSsh();
    REQUIRE(waitUntil([&] { return vm.sshCheckState() == "ok"; }));
    CHECK(vm.selectedProtocol() == "https");

    // HTTPS picked by the user: the SSH card ("key accepted" included) is not relevant, and the UI is told when
    // that changes
    CHECK_FALSE(vm.sshCheckRelevant());
    int sshCheckSignals = 0;
    QObject::connect(&vm, &GitProfilesViewModel::sshCheckChanged, &vm, [&] { ++sshCheckSignals; });
    vm.chooseProtocol("ssh");
    CHECK(vm.sshCheckRelevant());
    CHECK(sshCheckSignals == 1);
    vm.chooseProtocol("https");
    CHECK_FALSE(vm.sshCheckRelevant());
    CHECK(sshCheckSignals == 2);

    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
}

TEST_CASE (
"GitProfilesViewModel provides the saved token for HTTPS clones of the same host"
,
"[viewmodel][profiles][https]"
)
 {
    ensureQtApp();
    using gf::desktop::viewmodels::GitProfilesViewModel;

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-profiles-https-cred";
    std::filesystem::remove_all(baseDir);
    std::filesystem::create_directories(baseDir / "home");

    auto connRes = gf::infra::persistence::sqlite::SqliteConnection::openInMemory();
    REQUIRE(connRes.has_value());
    REQUIRE(gf::infra::persistence::sqlite::SchemaMigrator::migrateToLatest(*connRes).has_value());
    gf::infra::persistence::profiles::SqliteProfileStore store(*connRes);
    gf::infra::security::CryptoVault vault(baseDir / "vault");
    gf::infra::git::credentials::SystemCredentialDetector detector(baseDir / "home");
    QNetworkAccessManager nam;
    gf::desktop::services::GitProviderApiClient apiClient(&nam);
    FakeGiteaServer server;

    GitProfilesViewModel vm(store, vault, detector, &apiClient);
    vm.initialize();
    REQUIRE(vm.waitForIdle());

    vm.saveProfileToken("github", "ghp_saved", "octocat");
    vm.addCustomProfile("git.example.dev", "Forgejo", "forgejo-token", server.url(), "alex");
    REQUIRE(vm.waitForIdle());

    SECTION("GitHub: saved token with the account name") {
        const auto loader = vm.httpsCredentialLoader("https://github.com/octocat/hello-world.git");
        REQUIRE(loader);
        const auto cred = loader();
        REQUIRE(cred.has_value());
        CHECK(cred->username == "octocat");
        CHECK(cred->password == "ghp_saved");
    }

    SECTION("self-hosted server matched by host, even with the API on a LAN address") {
        const auto loader = vm.httpsCredentialLoader("https://Git.Example.dev/alex/repo.git");
        REQUIRE(loader);
        const auto cred = loader();
        REQUIRE(cred.has_value());
        CHECK(cred->username == "alex");
        CHECK(cred->password == "forgejo-token");
    }

    SECTION("no token for SSH URLs or unknown hosts") {
        CHECK_FALSE(vm.httpsCredentialLoader("git@github.com:octocat/hello-world.git"));
        CHECK_FALSE(vm.httpsCredentialLoader("https://example.org/a/b.git"));
    }

    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
}

TEST_CASE("GitProfilesViewModel ignores stale encryption errors when a newer token write supersedes them",
          "[viewmodel][profiles][regression]")
{
    ensureQtApp();
    using gf::desktop::viewmodels::GitProfilesViewModel;

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-profiles-stale-enc-err";
    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
    std::filesystem::create_directories(baseDir / "home", ec);
    // Make CryptoVault::encrypt fail by placing a directory at `.vault_key`
    REQUIRE(std::filesystem::create_directories(baseDir / "vault" / ".vault_key", ec));

    auto connRes = gf::infra::persistence::sqlite::SqliteConnection::openInMemory();
    REQUIRE(connRes.has_value());
    REQUIRE(gf::infra::persistence::sqlite::SchemaMigrator::migrateToLatest(*connRes).has_value());
    gf::infra::persistence::profiles::SqliteProfileStore store(*connRes);
    gf::infra::security::CryptoVault vault(baseDir / "vault");
    gf::infra::git::credentials::SystemCredentialDetector detector(baseDir / "home");

    GitProfilesViewModel vm(store, vault, detector, nullptr);
    vm.initialize();
    REQUIRE(vm.waitForIdle());

    // Queue an encryption that will fail, then immediately clear the token (bumping m_tokenWriteGeneration)
    vm.saveProfileToken(QStringLiteral("github"), QStringLiteral("ghp_will_fail"), QStringLiteral("octocat"));
    vm.clearProfileToken(QStringLiteral("github"));
    REQUIRE(vm.waitForIdle());

    // The superseded encryption error must NOT pollute m_fetchError
    CHECK(vm.fetchError().isEmpty());

    std::filesystem::remove_all(baseDir, ec);
}

