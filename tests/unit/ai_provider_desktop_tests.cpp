#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "core/modules/ai/bl/evidence_secret_gate.hpp"
#include "core/modules/ai/bl/selection_explainer.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/secret_scan_service.hpp"
#include "core/modules/plugins/ports/secret_scanner_provider.hpp"
#include "core/modules/settings/bl/settings_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/ai_secret_codec.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/services/qt_http_transport.hpp"
#include "desktop/services/qt_local_engine_runner.hpp"
#include "desktop/viewmodels/ai_evidence_preview_viewmodel.hpp"
#include "desktop/viewmodels/ai_provider_viewmodel.hpp"
#include "desktop/viewmodels/local_engine_viewmodel.hpp"
#include "desktop/services/local_engine_installer.hpp"
#include "core/modules/ai/bl/local_engine_catalog.hpp"
#include "core/modules/ai/ports/local_engine_runner.hpp"
#include "infrastructure/process/native_external_process_runner.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/security/crypto_vault.hpp"
#include "support/fake_chat_server.hpp"
#include "support/fake_settings_store.hpp"
#include "support/qt_test_app.hpp"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QSignalSpy>
#include <QTest>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

using gf::desktop::AiEvidencePreviewViewModel;
using gf::desktop::AiProviderViewModel;
using gf::desktop::QtHttpTransport;
using gf::desktop::SettingsViewModel;
using HttpError = gf::ai::bo::HttpError;
namespace fs = std::filesystem;

namespace
{
    /// Runs the blocking transport on a worker while the test thread serves the fake endpoint.
    std::expected<gf::ai::bo::HttpResponse, HttpError> postFromWorker(const gf::ai::bo::HttpRequest& request,
                                                                       std::stop_source* stop = nullptr, int cancelAfterMs = -1)
    {
        QtHttpTransport transport;
        std::optional<std::expected<gf::ai::bo::HttpResponse, HttpError>> result;
        std::stop_source local;
        std::stop_source& source = stop ? *stop : local;
        std::jthread worker([&]() { result = transport.post(request, source.get_token()); });
        if (cancelAfterMs >= 0)
        {
            QTest::qWait(cancelAfterMs);
            source.request_stop();
        }
        REQUIRE(QTest::qWaitFor([&]() { return result.has_value(); }, 10000));
        return *result;
    }

    gf::ai::bo::HttpRequest chatRequest(const FakeChatServer& server, const std::string& body = R"({"model":"m"})")
    {
        gf::ai::bo::HttpRequest request;
        request.url = server.baseUrl().toStdString() + "/chat/completions";
        request.body = body;
        request.headers = {{"Content-Type", "application/json"}, {"Authorization", "Bearer sk-1"}};
        request.timeout = std::chrono::milliseconds(3000);
        return request;
    }

    struct TempDir
    {
        std::filesystem::path path;
        explicit TempDir(const char* name) : path(std::filesystem::temp_directory_path() / name)
        {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);
        }
        ~TempDir()
        {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    };

    /// First member of a rig: the Qt application must exist before the transport and the fake server are built,
    /// even when the rig belongs to the first test of the process.
    struct QtApp
    {
        QtApp() { gf::tests::ensureQtApp(); }
    };

    struct SendRig
    {
        QtApp app;
        TempDir dir{"gf_ai_send_vm_test"};
        std::unique_ptr<gf::infra::git::NativeGitCommandExecutor> git;
        gf::tests::FakeSettingsStore store;
        gf::settings::bl::SettingsService service{store};
        SettingsViewModel settings{service};
        gf::infra::security::CryptoVault vault{dir.path / "vault"};
        QtHttpTransport transport;
        FakeChatServer server;
        std::filesystem::path repo = dir.path / "repo";

        SendRig()
        {
            gf::tests::ensureQtApp();
            const auto discovered = gf::infra::git::GitDiscovery::discover();
            REQUIRE(discovered.has_value());
            git = std::make_unique<gf::infra::git::NativeGitCommandExecutor>(
                discovered->directBinaryPath.empty() ? discovered->discoveredInPath : discovered->directBinaryPath);
            std::filesystem::create_directories(repo / "src");
            run({"init", "-q", "-b", "main"});
            run({"config", "user.name", "T"});
            run({"config", "user.email", "t@x"});
            run({"config", "commit.gpgsign", "false"});
            std::ofstream(repo / "src" / "app.cpp") << "int main() { return 0; }\n";
            run({"add", "-A"});
            run({"commit", "-q", "-m", "feat(app): first"});
            std::ofstream(repo / "src" / "app.cpp") << "int main()\n{\n    return 42;\n}\n";
            run({"add", "-A"});
            settings.setAiEnabled(true);
            REQUIRE(settings.setAiProviderEndpoint(server.baseUrl(), QStringLiteral("qwen3:4b")).isEmpty());
        }

        void run(std::vector<std::string> args) const
        {
            const auto result = git->execute(gf::git::bo::GitCommand{.args = std::move(args), .workingDirectory = repo});
            REQUIRE(result.has_value());
            REQUIRE(result->exitCode == 0);
        }

        [[nodiscard]] QString path() const { return gf::desktop::pathToQString(repo); }

        [[nodiscard]] std::string output(std::vector<std::string> args) const
        {
            const auto result = git->execute(gf::git::bo::GitCommand{.args = std::move(args), .workingDirectory = repo});
            REQUIRE(result.has_value());
            REQUIRE(result->exitCode == 0);
            return result->stdoutBytes;
        }

        [[nodiscard]] std::string head() const { return output({"rev-parse", "HEAD"}).substr(0, 40); }
    };

    bool idle(const AiEvidencePreviewViewModel& vm)
    {
        return QTest::qWaitFor([&vm]() { return !vm.isBuilding(); }, 10000);
    }
} // namespace

TEST_CASE("The Qt transport posts once and never follows redirects", "[viewmodel][ai][provider]")
{
    gf::tests::ensureQtApp();
    FakeChatServer server;

    auto ok = postFromWorker(chatRequest(server, R"({"model":"qwen"})"));
    REQUIRE(ok.has_value());
    CHECK(ok->status == 200);
    CHECK(ok->body.find("feat(app)") != std::string::npos);
    REQUIRE(server.requests.size() == 1);
    CHECK(server.requests[0].method == "POST");
    CHECK(server.requests[0].path == "/v1/chat/completions");
    CHECK(server.requests[0].body == R"({"model":"qwen"})");
    CHECK(server.requests[0].headers.value("authorization") == "Bearer sk-1");
    CHECK_FALSE(server.requests[0].headers.contains("cookie"));

    server.status = 401;
    server.reason = "Unauthorized";
    server.body = R"({"error":{"message":"bad key"}})";
    auto unauthorized = postFromWorker(chatRequest(server));
    REQUIRE(unauthorized.has_value()); // the body of an error status is still read
    CHECK(unauthorized->status == 401);
    CHECK(unauthorized->body.find("bad key") != std::string::npos);

    server.status = 307;
    server.reason = "Temporary Redirect";
    server.extraHeaders = {"Location: https://elsewhere.example.com/v1/chat/completions"};
    const auto redirected = postFromWorker(chatRequest(server));
    REQUIRE_FALSE(redirected.has_value());
    CHECK(redirected.error().kind == HttpError::Kind::Redirect);
    CHECK(server.requests.size() == 3); // the redirect target was not called

    server.status = 200;
    server.extraHeaders.clear();
    server.body = QByteArray(4096, 'x');
    auto request = chatRequest(server);
    request.maxResponseBytes = 1024;
    const auto large = postFromWorker(request);
    REQUIRE_FALSE(large.has_value());
    CHECK(large.error().kind == HttpError::Kind::TooLarge);

    server.silent = true;
    request = chatRequest(server);
    request.timeout = std::chrono::milliseconds(300);
    const auto late = postFromWorker(request);
    REQUIRE_FALSE(late.has_value());
    CHECK(late.error().kind == HttpError::Kind::Timeout);

    std::stop_source stop;
    const auto cancelled = postFromWorker(chatRequest(server), &stop, 100);
    REQUIRE_FALSE(cancelled.has_value());
    CHECK(cancelled.error().kind == HttpError::Kind::Cancelled);
}

TEST_CASE("Only the approved content reaches the endpoint, and only after the confirmation", "[viewmodel][ai][provider]")
{
    SendRig rig;
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    REQUIRE(vm.hasPack());
    CHECK(vm.providerReady());
    CHECK(vm.canSend());
    CHECK(vm.destinationText().endsWith(QStringLiteral(" · qwen3:4b")));
    CHECK(vm.destinationText().startsWith(QStringLiteral("127.0.0.1:")));

    vm.setNote(QStringLiteral("Users asked for the answer"));
    REQUIRE(vm.prepareSend());
    CHECK(vm.sendPhase() == QStringLiteral("confirm"));
    CHECK(vm.sendText().contains(QStringLiteral("return 42")));
    CHECK(vm.sendText().contains(QStringLiteral("Users asked for the answer")));
    CHECK_FALSE(vm.sendsApiKey());
    QTest::qWait(100);
    CHECK(rig.server.requests.isEmpty()); // nothing before the confirmation

    // Changing the note voids the confirmation
    vm.setNote(QStringLiteral("Another reason"));
    CHECK(vm.sendPhase().isEmpty());
    CHECK_FALSE(vm.confirmSend());

    REQUIRE(vm.prepareSend());
    const int bytes = vm.sendBytes();
    REQUIRE(vm.confirmSend());
    CHECK(vm.sendPhase() == QStringLiteral("generating"));
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("proposal"));
    CHECK(vm.proposalSubject() == QStringLiteral("feat(app): add answer"));
    CHECK(vm.proposalBody() == QStringLiteral("Return 42."));
    REQUIRE(rig.server.requests.size() == 1);
    const auto& sent = rig.server.requests[0];
    CHECK(sent.body.size() == bytes);
    CHECK(sent.body.contains("Another reason"));
    CHECK_FALSE(sent.body.contains("Users asked"));
    CHECK(sent.body.contains("return 42;"));
    CHECK_FALSE(sent.headers.contains("authorization"));

    // The draft changes only through applyProposal, for the dialog's repository
    QSignalSpy accepted(&vm, &AiEvidencePreviewViewModel::proposalAccepted);
    REQUIRE(vm.applyProposal(false));
    REQUIRE(accepted.size() == 1);
    CHECK(accepted[0][0].toString() == rig.path());
    CHECK(accepted[0][1].toString() == QStringLiteral("feat(app): add answer"));
    CHECK(accepted[0][2].toString().isEmpty());
    CHECK_FALSE(accepted[0][3].toBool());

    // Regenerate with the same content needs no new confirmation; then Discard sends nothing
    REQUIRE(vm.regenerate());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() == QStringLiteral("proposal"); }, 10000));
    CHECK(rig.server.requests.size() == 2);
    CHECK(rig.server.requests[1].body == rig.server.requests[0].body);
    vm.discardProposal();
    CHECK(vm.sendPhase().isEmpty());
    CHECK_FALSE(vm.applyProposal(true));
    CHECK(accepted.size() == 1);

    // Provider error: the draft and the proposal are untouched, nothing retried
    rig.server.status = 429;
    rig.server.reason = "Too Many Requests";
    rig.server.body = R"({"error":{"message":"quota exceeded"}})";
    REQUIRE(vm.prepareSend());
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    CHECK(vm.sendPhase().isEmpty());
    CHECK(vm.sendError().contains(QStringLiteral("HTTP 429")));
    CHECK(vm.sendError().contains(QStringLiteral("quota exceeded")));
    QTest::qWait(100);
    CHECK(rig.server.requests.size() == 3);
    CHECK(accepted.size() == 1);
}

TEST_CASE("Check the draft: the draft is approved with the changes and never changed", "[viewmodel][ai][provider][review]")
{
    SendRig rig;
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    QSignalSpy accepted(&vm, &AiEvidencePreviewViewModel::proposalAccepted);

    // No draft in the commit box: nothing to check
    vm.setTask(QStringLiteral("review"));
    CHECK(vm.task() == QStringLiteral("review"));
    CHECK_FALSE(vm.hasDraft());
    CHECK_FALSE(vm.canSend());
    CHECK_FALSE(vm.prepareSend());
    CHECK(vm.sendError().contains(QStringLiteral("no draft")));

    // GitFlux's own check runs on the draft at once, without any model
    vm.setCurrentDraft(QStringLiteral("feat(app): return 42 and update README.md"), QStringLiteral("Also caches the answer."));
    CHECK(vm.hasDraft());
    REQUIRE(vm.draftChecks().size() == 1);
    CHECK(vm.draftChecks()[0].toMap()[QStringLiteral("quote")].toString() == QStringLiteral("README.md"));
    CHECK(rig.server.requests.isEmpty());

    REQUIRE(vm.prepareSend());
    CHECK(vm.sendText().contains(QStringLiteral("<draft>\nS1: feat(app): return 42 and update README.md\nS2: Also caches the answer.\n</draft>")));
    // Editing the draft voids the confirmation: it is part of what is sent
    vm.setCurrentDraft(QStringLiteral("feat(app): return 42"), QStringLiteral("Also caches the answer."));
    CHECK(vm.sendPhase().isEmpty());

    rig.server.body = R"({"choices":[{"message":{"role":"assistant","content":)"
                      R"("S1: shown | src/app.cpp returns 42\nS2: unsupported | No cache in the changes.\nS7: unsupported | Invented.\n"}}]})";
    REQUIRE(vm.prepareSend());
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("review"));
    REQUIRE(rig.server.requests.size() == 1);
    CHECK(rig.server.requests[0].body.contains("S1: feat(app): return 42\\nS2: Also caches the answer."));
    const auto findings = vm.reviewFindings();
    REQUIRE(findings.size() == 1);
    CHECK(findings[0].toMap()[QStringLiteral("kind")].toString() == QStringLiteral("unsupported"));
    CHECK(findings[0].toMap()[QStringLiteral("quote")].toString() == QStringLiteral("Also caches the answer."));
    CHECK(vm.reviewDiscarded() == 1); // a statement the draft does not have
    CHECK(vm.reviewUnchecked() == 0);
    // The correction: the draft without the unsupported statement
    CHECK(vm.proposalSubject() == QStringLiteral("feat(app): return 42"));
    CHECK(vm.proposalBody().isEmpty());
    CHECK(accepted.isEmpty()); // the draft is never changed by the review itself

    // The suggestion is taken only on request, like a proposal
    REQUIRE(vm.applyProposal(true));
    REQUIRE(accepted.size() == 1);
    CHECK(accepted[0][1].toString() == QStringLiteral("feat(app): return 42"));
    CHECK(accepted[0][2].toString().isEmpty());

    // Check again with the same draft needs no new confirmation; switching the action drops the result
    REQUIRE(vm.regenerate());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() == QStringLiteral("review"); }, 10000));
    CHECK(rig.server.requests.size() == 2);
    vm.setTask(QStringLiteral("message"));
    CHECK(vm.sendPhase().isEmpty());
    CHECK(vm.reviewFindings().isEmpty());
    CHECK(vm.proposalSubject().isEmpty());
    CHECK_FALSE(vm.regenerate()); // the review's approval does not cover a message
    CHECK(rig.server.requests.size() == 2);
}

TEST_CASE("Local only sends nothing, not even to a loopback endpoint", "[viewmodel][ai][provider]")
{
    SendRig rig;
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("local_only")));
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    REQUIRE(vm.hasPack());
    CHECK_FALSE(vm.canSend());
    CHECK_FALSE(vm.prepareSend());
    CHECK_FALSE(vm.sendError().isEmpty());
    CHECK_FALSE(vm.confirmSend());

    // Switching to Local only while the confirmation is open voids it
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QString()));
    vm.refresh();
    REQUIRE(idle(vm));
    REQUIRE(vm.prepareSend());
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("local_only")));
    CHECK(vm.sendPhase().isEmpty());
    CHECK_FALSE(vm.confirmSend());
    QTest::qWait(100);
    CHECK(rig.server.requests.isEmpty());
}

namespace
{
    /// Gitleaks installed (a fake binary recorded as managed) and a scripted report, as in the privacy unit tests.
    struct ScriptedSecrets
    {
        class NoProcess final : public gf::plugins::ports::IExternalProcessRunner
        {
        public:
            std::expected<gf::plugins::ports::ExternalProcessResult, gf::plugins::ports::ExternalProcessError>
            run(const gf::plugins::ports::ExternalProcessRequest&, std::stop_token) override
            {
                return gf::plugins::ports::ExternalProcessResult{0, "", "", 1};
            }
            std::optional<std::filesystem::path> findExecutableInPath(std::string_view) const override { return std::nullopt; }
        };

        class Scanner final : public gf::plugins::ports::ISecretScannerProvider
        {
        public:
            std::vector<gf::plugins::bo::SecretFinding> findings;
            std::string_view pluginId() const noexcept override { return gf::plugins::bo::kGitleaksPluginId; }
            std::expected<std::string, gf::plugins::bo::PluginError> detectVersion(const std::filesystem::path&,
                                                                                    std::stop_token) const override
            {
                return "8.30.1";
            }
            std::expected<gf::plugins::bo::SecretScanReport, gf::plugins::bo::PluginError>
            scanRepository(const std::filesystem::path&, const std::filesystem::path&, const gf::plugins::bo::SecretScanOptions&,
                           std::stop_token, gf::plugins::bo::SecretScanProgressCallback) const override
            {
                gf::plugins::bo::SecretScanReport report;
                report.findings = findings;
                return report;
            }
        };

        std::filesystem::path binary;
        gf::plugins::bl::OfficialPluginCatalog catalog;
        gf::tests::FakeSettingsStore store;
        NoProcess runner;
        gf::plugins::bl::PluginManagerService manager{catalog, store, runner, gf::plugins::bo::PlatformTarget::LinuxX64};
        Scanner scanner;
        gf::plugins::bl::SecretScanService service{manager, {&scanner}};

        explicit ScriptedSecrets(const std::filesystem::path& folder) : binary(folder / "gitleaks")
        {
            std::filesystem::create_directories(folder);
            std::ofstream(binary) << "fake";
            REQUIRE(manager.recordManagedInstall(gf::plugins::bo::kGitleaksPluginId, "8.30.1", binary).has_value());
        }
    };
} // namespace

TEST_CASE("Quick generation uses a provider only when its approved destination needs no confirmation", "[viewmodel][ai][provider][quick]")
{
    SendRig rig;
    ScriptedSecrets secrets(rig.dir.path / "plugins");
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, &secrets.service, &rig.transport, &rig.vault);
    QSignalSpy preview(&vm, &AiEvidencePreviewViewModel::previewNeeded);
    QSignalSpy proposal(&vm, &AiEvidencePreviewViewModel::proposalAccepted);
    QSignalSpy failed(&vm, &AiEvidencePreviewViewModel::backgroundFailed);
    const auto generate = [&] { return vm.generateQuickly(rig.path(), QStringLiteral("repo"), {}, {}); };

    SECTION("the approved provider answers in the background")
    {
        REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("send_without_confirmation")));
        REQUIRE(generate());
        CHECK(vm.busyRepositoryPath() == rig.path());
        CHECK_FALSE(generate());
        REQUIRE(QTest::qWaitFor([&] { return proposal.size() == 1; }, 10000));
        CHECK(proposal[0][0].toString() == rig.path());
        CHECK(rig.server.requests.size() == 1);
        CHECK(preview.isEmpty());
    }

    SECTION("confirmation and secret findings both open the existing preview")
    {
        const bool blocked = GENERATE(false, true);
        if (blocked)
        {
            REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("send_without_confirmation")));
            gf::plugins::bo::SecretFinding finding;
            finding.file = "src/app.cpp";
            finding.startLine = 3;
            finding.endLine = 3;
            secrets.scanner.findings = {finding};
        }
        REQUIRE(generate());
        REQUIRE(QTest::qWaitFor([&] { return preview.size() == 1; }, 10000));
        CHECK(vm.busyRepositoryPath().isEmpty());
        CHECK(preview[0][0].toString() == rig.path());
        CHECK(preview[0][1].toString() == QStringLiteral("repo"));
        REQUIRE(vm.hasPack());
        REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
        CHECK_FALSE(vm.isBuilding());
        CHECK_FALSE(vm.detached());
        CHECK(vm.secretState() == (blocked ? QStringLiteral("blocked") : QStringLiteral("clear")));
        CHECK(rig.server.requests.isEmpty());
        CHECK(proposal.isEmpty());
    }

    SECTION("a build error is reported to the requesting repository")
    {
        rig.run({"reset", "-q", "HEAD"});
        REQUIRE(generate());
        REQUIRE(QTest::qWaitFor([&] { return failed.size() == 1; }, 10000));
        CHECK(failed[0][0].toString() == rig.path());
        CHECK(failed[0][1].toString().startsWith(QStringLiteral("Nothing is staged")));
        CHECK(vm.busyRepositoryPath().isEmpty());
        CHECK(preview.isEmpty());
        CHECK(rig.server.requests.isEmpty());
    }
}

TEST_CASE("Send without confirmation: only to the approved destination, never with a secret finding", "[viewmodel][ai][provider]")
{
    SendRig rig;
    ScriptedSecrets secrets(rig.dir.path / "plugins");
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, &secrets.service, &rig.transport, &rig.vault);

    // Turning the mode on approves the provider configured now; it is stored with the mode
    CHECK_FALSE(rig.settings.aiUsesSendWithoutConfirmation());
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("send_without_confirmation")));
    CHECK(rig.settings.aiUsesSendWithoutConfirmation());
    CHECK(rig.settings.aiUnconfirmedDestinationActive());
    CHECK(rig.settings.aiProviderDestination().endsWith(QStringLiteral(" · qwen3:4b")));
    CHECK_FALSE(rig.service.loadAll()->ai.unconfirmedDestination.empty());

    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    REQUIRE(vm.hasPack());
    CHECK(vm.mode() == QStringLiteral("send_without_confirmation"));
    CHECK(vm.sendsWithoutConfirmation());
    CHECK_FALSE(vm.confirmationSuspended());

    // The send starts at once; what was sent stays readable
    REQUIRE(vm.prepareSend());
    CHECK(vm.sendPhase() == QStringLiteral("generating"));
    CHECK(vm.sentWithoutConfirmation());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    REQUIRE(vm.sendPhase() == QStringLiteral("proposal"));
    REQUIRE(rig.server.requests.size() == 1);
    CHECK(vm.sendText().contains(QStringLiteral("return 42")));
    CHECK(rig.server.requests[0].body.size() == vm.sendBytes());

    // Another content (a note) is sent again without asking
    vm.setNote(QStringLiteral("Users asked for the answer"));
    REQUIRE(vm.regenerate());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() == QStringLiteral("proposal"); }, 10000));
    REQUIRE(rig.server.requests.size() == 2);
    CHECK(rig.server.requests[1].body.contains("Users asked for the answer"));
    vm.discardProposal();
    CHECK_FALSE(vm.sentWithoutConfirmation());

    // Another model: approval suspended, the preview asks again until the new destination is approved
    REQUIRE(rig.settings.setAiProviderEndpoint(rig.server.baseUrl(), QStringLiteral("qwen3:8b")).isEmpty());
    CHECK_FALSE(rig.settings.aiUnconfirmedDestinationActive());
    CHECK_FALSE(vm.sendsWithoutConfirmation());
    CHECK(vm.confirmationSuspended());
    REQUIRE(vm.prepareSend());
    CHECK(vm.sendPhase() == QStringLiteral("confirm"));
    CHECK_FALSE(vm.sentWithoutConfirmation());
    vm.cancelSend();
    REQUIRE(rig.settings.approveAiUnconfirmedDestination());
    CHECK(vm.sendsWithoutConfirmation());

    // A secret finding in the content: shown first, also after "Send anyway"
    gf::plugins::bo::SecretFinding finding;
    finding.file = "src/app.cpp";
    finding.startLine = 3;
    finding.endLine = 3;
    finding.ruleId = "generic-api-key";
    finding.description = "Generic API Key";
    finding.secretPreview = "abc***";
    secrets.scanner.findings = {finding};
    vm.refresh();
    REQUIRE(idle(vm));
    REQUIRE(vm.secretState() == QStringLiteral("blocked"));
    CHECK_FALSE(vm.prepareSend()); // blocked until "Send anyway"
    REQUIRE(vm.acknowledgeSecrets());
    REQUIRE(vm.prepareSend());
    CHECK(vm.sendPhase() == QStringLiteral("confirm"));
    CHECK_FALSE(vm.sentWithoutConfirmation());
    vm.cancelSend();
    QTest::qWait(100);
    CHECK(rig.server.requests.size() == 2);

    // Leaving the mode forgets the approved destination
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QString()));
    CHECK_FALSE(rig.settings.aiUsesSendWithoutConfirmation());
    CHECK(rig.service.loadAll()->ai.unconfirmedDestination.empty());
}

TEST_CASE("Send without confirmation needs a configured provider", "[viewmodel][ai][provider]")
{
    QtApp app;
    gf::tests::FakeSettingsStore store;
    gf::settings::bl::SettingsService service{store};
    SettingsViewModel settings{service};
    settings.setAiEnabled(true);
    CHECK(settings.aiProviderDestination().isEmpty());
    CHECK_FALSE(settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("send_without_confirmation")));
    settings.setAiDefaultRepositoryMode(QStringLiteral("send_without_confirmation"));
    CHECK(settings.aiDefaultRepositoryMode() == QStringLiteral("send_with_confirmation"));
    CHECK_FALSE(settings.approveAiUnconfirmedDestination());
    CHECK(service.loadAll()->ai.unconfirmedDestination.empty());
}

TEST_CASE("The API key is stored encrypted, bound to its URL, and sent only there", "[viewmodel][ai][provider]")
{
    SendRig rig;
    AiProviderViewModel provider(rig.settings, rig.vault, rig.transport);
    REQUIRE(provider.saveKey(QStringLiteral("  sk-secret-1  ")));
    REQUIRE(QTest::qWaitFor([&provider]() { return !provider.isBusy(); }, 10000));
    INFO(provider.statusText().toStdString());
    CHECK(provider.statusOk());
    CHECK(rig.settings.aiProviderHasKey());
    for (const auto& [key, value] : rig.store.data)
    {
        INFO(key);
        CHECK(value.find("sk-secret-1") == std::string::npos); // never stored in clear
    }
    const auto secret = gf::desktop::decodeAiSecret(rig.settings.aiProvider().encryptedKey);
    REQUIRE(secret.has_value());
    CHECK(rig.vault.decrypt(*secret).value() == "sk-secret-1");

    // Test connection: the key is sent, no repository data
    REQUIRE(provider.testConnection());
    REQUIRE(QTest::qWaitFor([&provider]() { return !provider.isBusy(); }, 10000));
    CHECK(provider.statusOk());
    REQUIRE(rig.server.requests.size() == 1);
    CHECK(rig.server.requests[0].headers.value("authorization") == "Bearer sk-secret-1");
    CHECK_FALSE(rig.server.requests[0].body.contains("app.cpp"));

    // The generation sends it too
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    REQUIRE(vm.prepareSend());
    CHECK(vm.sendsApiKey());
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    REQUIRE(rig.server.requests.size() == 2);
    CHECK(rig.server.requests[1].headers.value("authorization") == "Bearer sk-secret-1");
    CHECK_FALSE(rig.server.requests[1].body.contains("sk-secret-1"));

    // Another URL: the key is gone
    FakeChatServer other;
    REQUIRE(rig.settings.setAiProviderEndpoint(other.baseUrl(), QStringLiteral("qwen3:4b")).isEmpty());
    CHECK_FALSE(rig.settings.aiProviderHasKey());
    CHECK(rig.settings.aiProvider().encryptedKey.empty());

    // Wrong URLs are refused with a reason, and nothing is stored
    CHECK_FALSE(rig.settings.setAiProviderEndpoint(QStringLiteral("http://192.168.1.10:11434/v1"), QStringLiteral("m")).isEmpty());
    CHECK_FALSE(rig.settings.setAiProviderEndpoint(QStringLiteral("https://user:pw@x.example/v1"), QStringLiteral("m")).isEmpty());
    CHECK(rig.settings.aiProviderBaseUrl() == other.baseUrl());
}

TEST_CASE("An accepted proposal fills only the chosen fields of its own repository draft", "[qml][ai]")
{
    gf::tests::ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 400; height: 300; visible: true
    QtObject { id: fakeSession; objectName: "session"; property string activeRepoPath: "A"; property string activeRepoId: "a" }
    QtObject {
        id: fakeAi; objectName: "ai"
        property bool aiEnabled: true
        property string sendPhase: ""
        property string busyRepositoryPath: ""
        property bool detached: false
        property bool isBuilding: false
        property string localStage: "writing"
        property int localParts: 3
        property int localPart: 1
        signal sendStateChanged()
        signal availabilityChanged()
        signal proposalAccepted(string repositoryPath, string subject, string body, bool includeBody)
        function isAvailableFor(id) { return true; }
    }
    V.WipCommitBox { objectName: "box"; anchors.fill: parent; sessionVm: fakeSession; aiEvidenceVm: fakeAi } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* ai = window->findChild<QObject*>(QStringLiteral("ai"));
    auto* session = window->findChild<QObject*>(QStringLiteral("session"));
    auto* box = window->findChild<QQuickItem*>(QStringLiteral("box"));
    REQUIRE(box != nullptr);
    const auto field = [&](const char* placeholderStart) -> QObject*
    {
        for (auto* obj : box->findChildren<QObject*>())
        {
            if (obj->property("placeholderText").toString().startsWith(QLatin1String(placeholderStart))) return obj;
        }
        return nullptr;
    };
    auto* summary = field("Commit summary");
    auto* description = field("Detailed description");
    REQUIRE(summary != nullptr);
    REQUIRE(description != nullptr);

    summary->setProperty("text", QStringLiteral("my subject"));
    description->setProperty("text", QStringLiteral("my body"));
    // "Use subject": the body the user wrote stays
    QMetaObject::invokeMethod(ai, "proposalAccepted", Q_ARG(QString, QStringLiteral("A")), Q_ARG(QString, QStringLiteral("feat: ai subject")),
                              Q_ARG(QString, QString()), Q_ARG(bool, false));
    CHECK(summary->property("text").toString() == QStringLiteral("feat: ai subject"));
    CHECK(description->property("text").toString() == QStringLiteral("my body"));
    QMetaObject::invokeMethod(ai, "proposalAccepted", Q_ARG(QString, QStringLiteral("A")), Q_ARG(QString, QStringLiteral("feat: s2")),
                              Q_ARG(QString, QStringLiteral("ai body")), Q_ARG(bool, true));
    CHECK(description->property("text").toString() == QStringLiteral("ai body"));

    // A proposal for B while A is shown goes to B's draft only
    QMetaObject::invokeMethod(ai, "proposalAccepted", Q_ARG(QString, QStringLiteral("B")), Q_ARG(QString, QStringLiteral("fix: for b")),
                              Q_ARG(QString, QStringLiteral("b body")), Q_ARG(bool, true));
    CHECK(summary->property("text").toString() == QStringLiteral("feat: s2"));
    session->setProperty("activeRepoPath", QStringLiteral("B"));
    CHECK(summary->property("text").toString() == QStringLiteral("fix: for b"));
    CHECK(description->property("text").toString() == QStringLiteral("b body"));
    session->setProperty("activeRepoPath", QStringLiteral("A"));
    CHECK(summary->property("text").toString() == QStringLiteral("feat: s2"));

    // A background answer waits if the draft changed, even after switching repositories.
    ai->setProperty("busyRepositoryPath", QStringLiteral("A"));
    QMetaObject::invokeMethod(ai, "sendStateChanged");
    CHECK(box->property("generationProgress").toString() == QStringLiteral("Analyzing part 1 of 3…"));
    ai->setProperty("localPart", 4);
    CHECK(box->property("generationProgress").toString() == QStringLiteral("Writing the message from the summaries…"));
    ai->setProperty("detached", true);
    description->setProperty("text", QStringLiteral("new body"));
    session->setProperty("activeRepoPath", QStringLiteral("B"));
    QMetaObject::invokeMethod(ai, "proposalAccepted", Q_ARG(QString, QStringLiteral("A")), Q_ARG(QString, QStringLiteral("fix: background")),
                              Q_ARG(QString, QStringLiteral("background body")), Q_ARG(bool, true));
    auto* pending = box->findChild<QQuickItem*>(QStringLiteral("aiPendingProposal"));
    REQUIRE(pending != nullptr);
    CHECK_FALSE(pending->isVisible());
    session->setProperty("activeRepoPath", QStringLiteral("A"));
    CHECK(pending->isVisible());
    CHECK(summary->property("text").toString() == QStringLiteral("feat: s2"));
    CHECK(description->property("text").toString() == QStringLiteral("new body"));
    auto* apply = pending->findChild<QObject*>(QStringLiteral("aiApplyPendingProposal"));
    REQUIRE(apply != nullptr);
    REQUIRE(QMetaObject::invokeMethod(apply, "clicked"));
    CHECK_FALSE(pending->isVisible());
    CHECK(summary->property("text").toString() == QStringLiteral("fix: background"));
    CHECK(description->property("text").toString() == QStringLiteral("background body"));
}

TEST_CASE("Native providers: key required, provider headers on the wire, staging changes void the approval", "[viewmodel][ai][provider][native]")
{
    using gf::ai::bo::ProviderKind;
    const auto kind = GENERATE(ProviderKind::OpenAi, ProviderKind::Gemini, ProviderKind::Anthropic);
    const QString kindId = QString::fromUtf8(gf::ai::bo::providerKindId(kind));
    CAPTURE(kindId.toStdString());
    SendRig rig;
    // The fake server stands in for the provider on loopback; only the envelope matters here
    switch (kind)
    {
    case ProviderKind::OpenAi:
        rig.server.body = R"({"status":"completed","output":[{"type":"message","content":[{"type":"output_text","text":"feat(app): add answer"}]}]})";
        break;
    case ProviderKind::Gemini:
        rig.server.body = R"({"candidates":[{"content":{"parts":[{"text":"feat(app): add answer"}]},"finishReason":"STOP"}]})";
        break;
    default:
        rig.server.body = R"({"type":"message","content":[{"type":"text","text":"feat(app): add answer"}],"stop_reason":"end_turn"})";
        break;
    }
    REQUIRE(rig.settings.setAiProviderEndpoint(rig.server.baseUrl(), QStringLiteral("model-test"), kindId).isEmpty());
    CHECK(rig.settings.aiProviderKind() == kindId);
    // A model id that cannot travel in Gemini's URL is refused before it is stored
    if (kind == ProviderKind::Gemini)
    {
        CHECK_FALSE(rig.settings.setAiProviderEndpoint(rig.server.baseUrl(), QStringLiteral("../x"), kindId).isEmpty());
        CHECK(rig.settings.aiProviderModel() == QStringLiteral("model-test"));
    }

    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    REQUIRE(vm.hasPack());
    CHECK_FALSE(vm.providerReady()); // no key yet
    CHECK_FALSE(vm.prepareSend());

    AiProviderViewModel provider(rig.settings, rig.vault, rig.transport);
    REQUIRE(provider.saveKey(QStringLiteral("native-key-1")));
    REQUIRE(QTest::qWaitFor([&provider]() { return !provider.isBusy(); }, 10000));
    CHECK(vm.providerReady());

    // Staging moves while the confirmation is open: the approval is void and nothing is sent
    REQUIRE(vm.prepareSend());
    std::ofstream(rig.repo / "src" / "app.cpp") << "int main()\n{\n    return 43;\n}\n";
    rig.run({"add", "-A"});
    vm.markStale();
    CHECK(vm.sendPhase().isEmpty());
    CHECK_FALSE(vm.confirmSend());
    QTest::qWait(100);
    CHECK(rig.server.requests.isEmpty());

    vm.refresh();
    REQUIRE(idle(vm));
    REQUIRE(vm.prepareSend());
    const int bytes = vm.sendBytes();
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("proposal"));
    CHECK(vm.proposalSubject() == QStringLiteral("feat(app): add answer"));
    REQUIRE(rig.server.requests.size() == 1);
    const auto& sent = rig.server.requests[0];
    CHECK(sent.body.size() == bytes);
    CHECK(sent.body.contains("return 43;"));
    CHECK_FALSE(sent.body.contains("native-key-1"));
    CHECK_FALSE(sent.path.contains("native-key-1"));
    switch (kind)
    {
    case ProviderKind::OpenAi:
        CHECK(sent.path == "/v1/responses");
        CHECK(sent.headers.value("authorization") == "Bearer native-key-1");
        CHECK(sent.body.contains(R"("store":false)"));
        break;
    case ProviderKind::Gemini:
        CHECK(sent.path == "/v1/models/model-test:generateContent");
        CHECK(sent.headers.value("x-goog-api-key") == "native-key-1");
        CHECK_FALSE(sent.headers.contains("authorization"));
        break;
    default:
        CHECK(sent.path == "/v1/messages");
        CHECK(sent.headers.value("x-api-key") == "native-key-1");
        CHECK(sent.headers.value("anthropic-version") == "2026-10-21");
        CHECK_FALSE(sent.headers.contains("authorization"));
        break;
    }

    // Wrong key: typed message, the proposal of the previous run is not reused
    vm.discardProposal();
    rig.server.status = kind == ProviderKind::Gemini ? 403 : 401;
    rig.server.reason = "Unauthorized";
    rig.server.body = R"({"error":{"message":"invalid key"}})";
    REQUIRE(vm.prepareSend());
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    CHECK(vm.sendPhase().isEmpty());
    CHECK(vm.sendError().contains(QStringLiteral("invalid key")));
    CHECK(rig.server.requests.size() == 2);
}

// --- Task 7.5c: the managed local engine ------------------------------------------------------------------

namespace
{
    /// Answers like gf_llm_worker would, after a loaded and two progress events; with `block`, waits for stop.
    class FakeLocalRunner final : public gf::ai::ports::ILocalEngineRunner
    {
    public:
        std::atomic<int> calls{0};
        std::atomic<bool> block{false};
        gf::ai::bo::LocalEngineRequest last;
        std::mutex mutex;
        std::string answer = "feat(app): return the answer\n\nReturn 42 from main.";
        /// Probes (task 7.9) are counted apart; without an answer the worker is one before llm-worker-v3.
        std::atomic<int> probes{0};
        std::optional<gf::ai::bo::LocalEngineEvent> probeAnswer;

        std::expected<gf::ai::bo::LocalEngineEvent, gf::ai::bo::ProviderError>
        run(const gf::ai::ports::LocalEngineRun& run, const gf::ai::ports::LocalEngineProgress& onProgress, std::stop_token stop) override
        {
            using Event = gf::ai::bo::LocalEngineEvent;
            if (run.request.probe)
            {
                ++probes;
                const std::scoped_lock lock(mutex);
                if (probeAnswer) return *probeAnswer;
                return std::unexpected(gf::ai::bo::ProviderError{.kind = gf::ai::bo::ProviderError::Kind::BadRequest, .httpStatus = 0,
                                                                 .detail = "local request"});
            }
            ++calls;
            {
                const std::scoped_lock lock(mutex);
                last = run.request;
            }
            onProgress(Event{.kind = Event::Kind::Loaded, .promptTokens = 100});
            onProgress(Event{.kind = Event::Kind::Progress, .promptTokens = 100, .processed = 50});
            while (block && !stop.stop_requested()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (stop.stop_requested())
            {
                return std::unexpected(gf::ai::bo::ProviderError{.kind = gf::ai::bo::ProviderError::Kind::Cancelled, .httpStatus = 0, .detail = {}});
            }
            const std::scoped_lock lock(mutex);
            return Event{.kind = Event::Kind::Done, .text = answer, .code = "stop"};
        }
    };

    /// A local engine whose files exist: a custom worker and a sparse file the size of the recommended model.
    struct LocalRig
    {
        SendRig send;
        fs::path aiRoot = send.dir.path / "ai";
        gf::infra::process::NativeExternalProcessRunner processRunner;
        gf::desktop::services::LocalEngineInstaller installer{aiRoot, processRunner};
        FakeLocalRunner runner; // before the engine, whose probe thread may use it until it is destroyed
        gf::desktop::LocalEngineViewModel engine{send.settings, installer};
        fs::path worker = send.dir.path / "bin" / "gf_llm_worker";

        LocalRig()
        {
            fs::create_directories(worker.parent_path());
            std::ofstream(worker) << "#!/bin/sh\n";
            fs::permissions(worker, fs::perms::owner_all);
        }

        void installModel() const
        {
            const auto model = gf::ai::bl::LocalEngineCatalog::recommendedModel();
            const fs::path file = aiRoot / "models" / model.id / model.fileName;
            fs::create_directories(file.parent_path());
            std::ofstream(file).close();
            fs::resize_file(file, model.artifact.bytes); // sparse
        }
    };
} // namespace

TEST_CASE("Quick generation prefers the local model over an approved provider", "[viewmodel][ai][local][quick]")
{
    LocalRig rig;
    ScriptedSecrets secrets(rig.send.dir.path / "plugins");
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    REQUIRE(rig.send.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("send_without_confirmation")));
    rig.installModel();
    rig.engine.refresh();
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, &secrets.service, &rig.send.transport, &rig.send.vault);
    vm.setLocalEngine(&rig.engine, &rig.runner);
    QSignalSpy proposal(&vm, &AiEvidencePreviewViewModel::proposalAccepted);
    QSignalSpy preview(&vm, &AiEvidencePreviewViewModel::previewNeeded);
    REQUIRE(vm.generateQuickly(rig.send.path(), QStringLiteral("repo"), {}, {}));
    CHECK(vm.detached());
    CHECK(vm.busyRepositoryPath() == rig.send.path());
    CHECK_FALSE(vm.generateQuickly(rig.send.path(), QStringLiteral("other"), {}, {}));
    REQUIRE(QTest::qWaitFor([&] { return proposal.size() == 1; }, 10000));
    CHECK(proposal[0][0].toString() == rig.send.path());
    CHECK(vm.busyRepositoryPath().isEmpty());
    CHECK(rig.runner.calls == 1);
    CHECK(rig.send.server.requests.isEmpty());
    CHECK(preview.isEmpty());
}

TEST_CASE("The commit AI button generates, protects edits and opens the confirmation preview", "[qml][ai][quick]")
{
    LocalRig rig;
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
    const bool local = GENERATE(true, false);
    if (local)
    {
        REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
        rig.installModel();
        rig.engine.refresh();
        vm.setLocalEngine(&rig.engine, &rig.runner);
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window {
    id: win
    required property QtObject backend
    required property string repoPath
    width: 750; height: 600; visible: true
    QtObject { id: tree; property int stagedCount: 1 }
    QtObject {
        id: session
        property string activeRepoPath: win.repoPath
        property string activeRepoId: "repo"
        property var workingTree: tree
    }
    V.WipCommitBox {
        width: 280; height: implicitHeight
        sessionVm: session
        aiEvidenceVm: win.backend
        totalFilesCount: 1
    }
})").arg(url).toUtf8(), QUrl());
    std::unique_ptr<QObject> window(component.createWithInitialProperties({
        {QStringLiteral("backend"), QVariant::fromValue(static_cast<QObject*>(&vm))},
        {QStringLiteral("repoPath"), rig.send.path()}
    }));
    INFO(component.errorString().toStdString());
    REQUIRE(window != nullptr);
    auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
    REQUIRE(quickWindow != nullptr);
    auto* button = window->findChild<QQuickItem*>(QStringLiteral("aiGenerateButton"));
    auto* summary = window->findChild<QQuickItem*>(QStringLiteral("wipSummaryField"));
    auto* body = window->findChild<QQuickItem*>(QStringLiteral("wipDescriptionField"));
    auto* pending = window->findChild<QQuickItem*>(QStringLiteral("aiPendingProposal"));
    auto* commit = window->findChild<QQuickItem*>(QStringLiteral("wipCommitButton"));
    REQUIRE(button != nullptr);
    REQUIRE(summary != nullptr);
    REQUIRE(body != nullptr);
    REQUIRE(commit != nullptr);
    REQUIRE(pending != nullptr);
    REQUIRE(QTest::qWaitFor([&] { return button->width() > 0 && button->mapToScene(QPointF()).x() > 200; }));
    const auto click = [&] {
        QTest::mouseClick(quickWindow, Qt::LeftButton, Qt::NoModifier,
                         button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
    };

    click();
    if (!local)
    {
        REQUIRE(QTest::qWaitFor([&] {
            auto* popup = window->findChild<QObject*>(QStringLiteral("aiEvidencePreviewModal"));
            return popup && popup->property("opened").toBool();
        }, 5000));
        CHECK(vm.hasPack());
        CHECK_FALSE(vm.detached());
        CHECK(vm.sendPhase().isEmpty());
        CHECK(rig.send.server.requests.isEmpty());
        return;
    }
    REQUIRE(QTest::qWaitFor([&] { return rig.runner.calls == 1 && vm.busyRepositoryPath().isEmpty(); }, 5000));
    CHECK(summary->property("text").toString() == QStringLiteral("feat(app): return the answer"));
    CHECK(body->property("text").toString() == QStringLiteral("Return 42 from main."));
    CHECK_FALSE(pending->isVisible());

    rig.runner.block = true;
    click();
    REQUIRE(QTest::qWaitFor([&] { return vm.localStage() == QStringLiteral("reading"); }, 5000));
    CHECK_FALSE(button->isEnabled());
    CHECK(commit->isEnabled());
    CHECK(summary->property("placeholderText").toString() == QStringLiteral("Generating the commit message…"));
    auto* icon = button->property("contentItem").value<QQuickItem*>();
    REQUIRE(icon != nullptr);
    REQUIRE(QTest::qWaitFor([icon] { return icon->rotation() > 0; }));
    body->setProperty("text", QStringLiteral("I wrote this while waiting."));
    rig.runner.block = false;
    REQUIRE(QTest::qWaitFor([&] { return pending->isVisible(); }, 5000));
    CHECK(body->property("text").toString() == QStringLiteral("I wrote this while waiting."));
    CHECK(button->isEnabled());
    CHECK(icon->rotation() == 0);
}

TEST_CASE("Local engine settings: a custom worker must be an absolute executable file", "[viewmodel][ai][local]")
{
    LocalRig rig;
    auto& settings = rig.send.settings;
    QSignalSpy changed(&settings, &gf::desktop::SettingsViewModel::aiLocalChanged);

    CHECK_FALSE(settings.setAiLocalWorkerPath(QStringLiteral("gf_llm_worker")).isEmpty());
    CHECK_FALSE(settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.send.dir.path / "missing")).isEmpty());
    CHECK_FALSE(settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.send.dir.path)).isEmpty()); // a folder
#ifndef _WIN32
    const fs::path plain = rig.send.dir.path / "plain";
    std::ofstream(plain) << "x";
    fs::permissions(plain, fs::perms::owner_read | fs::perms::owner_write);
    CHECK(settings.setAiLocalWorkerPath(gf::desktop::pathToQString(plain)) == QStringLiteral("This file is not executable."));
#endif
    CHECK(changed.isEmpty());
    CHECK(settings.aiLocalWorkerPath().isEmpty());

    // A file:// URL from the dialog is accepted and stored as a path
    const QString url = QUrl::fromLocalFile(gf::desktop::pathToQString(rig.worker)).toString();
    CHECK(settings.setAiLocalWorkerPath(url).isEmpty());
    CHECK(settings.aiLocalWorkerPath() == gf::desktop::pathToQString(rig.worker));
    CHECK(rig.send.service.loadAll()->aiLocal.workerPath == gf::core::pathToUtf8(rig.worker));
    CHECK(changed.size() == 1);

    CHECK(settings.setAiLocalWorkerPath({}).isEmpty());
    CHECK(rig.send.service.loadAll()->aiLocal.workerPath.empty());

    CHECK_FALSE(settings.setAiLocalModel(QStringLiteral("../../etc")));
    CHECK(settings.setAiLocalModel(QStringLiteral("qwen3-1.7b-q8_0")));
    CHECK(rig.send.service.loadAll()->aiLocal.modelId == "qwen3-1.7b-q8_0");
    CHECK(settings.setAiLocalModel({}));
    CHECK(rig.send.service.loadAll()->aiLocal.modelId.empty());

    // GPU use (task 7.9): Auto is the absent key, an unknown stored value reads as Auto
    CHECK(rig.send.service.loadAll()->aiLocal.gpu == gf::ai::bo::LocalGpuMode::Auto);
    CHECK(settings.setAiLocalGpu(QStringLiteral("on")));
    CHECK(rig.send.service.loadAll()->aiLocal.gpu == gf::ai::bo::LocalGpuMode::On);
    CHECK(rig.send.store.data.at("ai.local.gpu") == "on");
    CHECK(settings.setAiLocalGpu(QStringLiteral("auto")));
    CHECK_FALSE(rig.send.store.data.contains("ai.local.gpu"));
    rig.send.store.data["ai.local.gpu"] = "vulkan2";
    CHECK(rig.send.service.loadAll()->aiLocal.gpu == gf::ai::bo::LocalGpuMode::Auto);
}

TEST_CASE("Local engine view model reports worker and model from disk", "[viewmodel][ai][local]")
{
    LocalRig rig;
    auto& engine = rig.engine;
    const auto model = gf::ai::bl::LocalEngineCatalog::recommendedModel();
    CHECK(engine.workerState() == QStringLiteral("missing"));
    CHECK(engine.modelState() == QStringLiteral("missing"));
    CHECK(engine.modelName().startsWith(QString::fromStdString(model.displayName)));
    CHECK(engine.modelBytes() == static_cast<qint64>(model.artifact.bytes));
    CHECK_FALSE(engine.ready());
    CHECK_FALSE(engine.setup().has_value());

    // A platform without a published worker (task 7.5d): installing says so and downloads nothing
    if (!engine.managedWorkerAvailable())
    {
        CHECK_FALSE(engine.installWorker());
        CHECK_FALSE(engine.error().isEmpty());
        CHECK(engine.installing().isEmpty());
    }

    // An interrupted download is reported, and removed with the model
    const fs::path partial = rig.aiRoot / "models" / ".partial" / (model.artifact.sha256 + ".part");
    fs::create_directories(partial.parent_path());
    std::ofstream(partial) << "0123456789";
    CHECK(engine.modelState() == QStringLiteral("partial"));
    CHECK(engine.partialBytes() == 10);
    CHECK(engine.removeModel());
    CHECK(engine.modelState() == QStringLiteral("missing"));

    QSignalSpy changed(&engine, &gf::desktop::LocalEngineViewModel::changed);
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    CHECK(changed.size() == 1); // follows the settings
    CHECK(engine.workerState() == QStringLiteral("custom"));
    CHECK(engine.workerPath() == gf::desktop::pathToQString(rig.worker));
    rig.installModel();
    engine.refresh();
    CHECK(engine.modelState() == QStringLiteral("installed"));
    REQUIRE(engine.ready());
    CHECK(engine.setup()->worker == rig.worker);
    CHECK(engine.setup()->model.id == model.id);

    // A custom worker that disappears is not ready, and the managed one is not used in its place
    fs::remove(rig.worker);
    CHECK_FALSE(engine.ready());

    // With AI off nothing is downloaded
    CHECK(engine.removeModel());
    rig.send.settings.setAiEnabled(false);
    CHECK_FALSE(engine.installModel());
    CHECK_FALSE(engine.installWorker());
    CHECK(engine.installing().isEmpty());
}

TEST_CASE("Local engine view model suggests the model for this computer from a probe", "[viewmodel][ai][local][gpu]")
{
    using Event = gf::ai::bo::LocalEngineEvent;
    LocalRig rig;
    auto& engine = rig.engine;
    const QString fallback = QString::fromStdString(gf::ai::bl::LocalEngineCatalog::recommendedModel().id);
    const auto suggestedInList = [&engine]()
    {
        QStringList ids;
        for (const auto& entry : engine.models())
            if (entry.toMap()[QStringLiteral("suggested")].toBool()) ids << entry.toMap()[QStringLiteral("id")].toString();
        return ids;
    };
    // Nothing probed: no runner, then no worker
    engine.probeDevice();
    CHECK(rig.runner.probes == 0);
    engine.setRunner(&rig.runner);
    engine.probeDevice();
    CHECK(rig.runner.probes == 0);
    CHECK(engine.probedDevice().isEmpty());
    CHECK(engine.suggestedModelId() == fallback);
    CHECK(suggestedInList() == QStringList{fallback});

    // A worker before v3 answers no probe: still nothing known
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    engine.probeDevice();
    REQUIRE(QTest::qWaitFor([&rig]() { return rig.runner.probes == 1; }, 5000));
    QTest::qWait(50);
    CHECK(engine.probedDevice().isEmpty());

    // An 8 GB GPU: the 8B in Q4_K_M; the user's choice is not changed
    {
        const std::scoped_lock lock(rig.runner.mutex);
        rig.runner.probeAnswer = Event{.kind = Event::Kind::Probe, .device = "NVIDIA GeForce RTX 4070 Laptop GPU",
                                       .gpuFreeBytes = 8'216'182'784ULL, .gpuTotalBytes = 8'585'740'288ULL};
    }
    QSignalSpy changed(&engine, &gf::desktop::LocalEngineViewModel::changed);
    engine.probeDevice();
    REQUIRE(QTest::qWaitFor([&engine]() { return !engine.probedDevice().isEmpty(); }, 5000));
    CHECK(engine.probedDevice() == QStringLiteral("NVIDIA GeForce RTX 4070 Laptop GPU"));
    CHECK(engine.probedFreeBytes() == 8'216'182'784LL);
    CHECK(engine.suggestedModelId() == QStringLiteral("qwen3-8b-q4_k_m"));
    CHECK(suggestedInList() == QStringList{QStringLiteral("qwen3-8b-q4_k_m")});
    CHECK(engine.modelId() == fallback);
    CHECK_FALSE(changed.isEmpty());

    // Processor only: the default model, without probing again
    REQUIRE(rig.send.settings.setAiLocalGpu(QStringLiteral("off")));
    CHECK(engine.suggestedModelId() == fallback);
    REQUIRE(rig.send.settings.setAiLocalGpu(QStringLiteral("auto")));
    CHECK(engine.suggestedModelId() == QStringLiteral("qwen3-8b-q4_k_m"));

    // AI off: no probe
    const int before = rig.runner.probes;
    rig.send.settings.setAiEnabled(false);
    engine.probeDevice();
    QTest::qWait(50);
    CHECK(rig.runner.probes == before);
}

TEST_CASE("Check the draft locally: one verdict per statement, a warning for a weak model", "[viewmodel][ai][local][review]")
{
    LocalRig rig;
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
    REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    vm.setLocalEngine(&rig.engine, &rig.runner);
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    rig.installModel();
    rig.engine.refresh();
    REQUIRE(vm.localReady());
    // The catalog's model was not measured good enough for this: the dialog warns
    CHECK_FALSE(vm.localReviewReliable());

    vm.setTask(QStringLiteral("review"));
    CHECK_FALSE(vm.canGenerateLocally()); // no draft yet
    vm.setCurrentDraft(QStringLiteral("feat(app): return 42"), QStringLiteral("Also adds a cache."));
    REQUIRE(vm.canGenerateLocally());
    rig.runner.answer = "S1: shown | src/app.cpp: return 42\nS2: unsupported | no cache in the changes\n";
    REQUIRE(vm.generateLocally());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("review"));
    REQUIRE(vm.reviewFindings().size() == 1);
    CHECK(vm.reviewFindings()[0].toMap()[QStringLiteral("quote")].toString() == QStringLiteral("Also adds a cache."));
    CHECK(vm.proposalSubject() == QStringLiteral("feat(app): return 42"));
    CHECK(vm.proposalBody().isEmpty());
    {
        const std::scoped_lock lock(rig.runner.mutex);
        CHECK(rig.runner.last.user.find("<draft>\nS1: feat(app): return 42\nS2: Also adds a cache.\n</draft>") != std::string::npos);
        CHECK(rig.runner.last.grammar.starts_with("root ::= \"S1: \" verdict"));
    }
    CHECK(rig.send.server.requests.isEmpty());
}

TEST_CASE("Generate locally on a GPU: the probe sizes the evidence, a GPU short of memory reads it again", "[viewmodel][ai][local][gpu]")
{
    using Event = gf::ai::bo::LocalEngineEvent;
    LocalRig rig;
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
    REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    CHECK(vm.budgetTokens() == 3072); // no local engine: nothing is probed
    CHECK(rig.runner.probes == 0);

    vm.setLocalEngine(&rig.engine, &rig.runner);
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    rig.installModel();
    rig.engine.refresh();

    // A worker before v3 does not know the probe: the processor's pack
    vm.refresh();
    REQUIRE(idle(vm));
    CHECK(rig.runner.probes == 1);
    CHECK(vm.budgetTokens() == 3072);

    // An 8 GB GPU: the pack grows, the run asks for the larger context and for the GPU only
    {
        const std::scoped_lock lock(rig.runner.mutex);
        rig.runner.probeAnswer = Event{.kind = Event::Kind::Probe, .device = "NVIDIA GeForce RTX 4070 Laptop GPU",
                                       .gpuFreeBytes = 8'216'182'784ULL, .gpuTotalBytes = 8'585'740'288ULL};
    }
    vm.refresh();
    REQUIRE(idle(vm));
    CHECK(vm.budgetTokens() > 3072 * 3);
    CHECK(vm.localOnGpu());
    CHECK(vm.localDevice() == QStringLiteral("NVIDIA GeForce RTX 4070 Laptop GPU"));
    CHECK(vm.localModelName() == QStringLiteral("Qwen3 1.7B"));
    CHECK(vm.localContextTokens() > 4608 * 3);
    REQUIRE(vm.generateLocally());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    REQUIRE(vm.sendPhase() == QStringLiteral("proposal"));
    {
        const std::scoped_lock lock(rig.runner.mutex);
        CHECK(rig.runner.last.contextLimit > 4608 * 3);
        CHECK(rig.runner.last.gpu == gf::ai::bo::LocalGpuMode::On);
    }

    // Processor only in Settings: no probe answer is used, the processor's pack
    REQUIRE(rig.send.settings.setAiLocalGpu(QStringLiteral("off")));
    vm.refresh();
    REQUIRE(idle(vm));
    CHECK(vm.budgetTokens() == 3072);
    CHECK(vm.localContextTokens() == 4608);
    REQUIRE(rig.send.settings.setAiLocalGpu(QStringLiteral("auto")));

    // The memory was taken after the probe: the evidence is read again for the processor, shown before sending
    vm.refresh();
    REQUIRE(idle(vm));
    REQUIRE(vm.budgetTokens() > 3072);
    class NoMemoryRunner final : public gf::ai::ports::ILocalEngineRunner
    {
    public:
        std::atomic<int> generationCalls{0};

        std::expected<Event, gf::ai::bo::ProviderError> run(const gf::ai::ports::LocalEngineRun& run,
                                                             const gf::ai::ports::LocalEngineProgress&, std::stop_token) override
        {
            if (run.request.probe) return Event{.kind = Event::Kind::Probe, .device = "GPU", .gpuFreeBytes = 8'216'182'784ULL};
            ++generationCalls;
            return std::unexpected(gf::ai::bo::ProviderError{.kind = gf::ai::bo::ProviderError::Kind::NotConfigured, .httpStatus = 0,
                                                             .detail = "gpu"});
        }
    } noMemory;
    vm.setLocalEngine(&rig.engine, &noMemory);
    REQUIRE(vm.generateLocally());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    CHECK(vm.sendError().contains(QStringLiteral("read again for the processor")));
    REQUIRE(idle(vm));
    CHECK(vm.budgetTokens() == 3072);

    QSignalSpy failure(&vm, &AiEvidencePreviewViewModel::backgroundFailed);
    REQUIRE(vm.generateQuickly(rig.send.path(), QStringLiteral("repo"), {}, {}));
    REQUIRE(QTest::qWaitFor([&failure] { return failure.size() == 1; }, 5000));
    CHECK(failure[0][0].toString() == rig.send.path());
    CHECK(failure[0][1].toString().contains(QStringLiteral("GPU ran out of free memory")));
    CHECK(noMemory.generationCalls == 2); // one generation per request; the background request did not retry
    CHECK(vm.busyRepositoryPath().isEmpty());
    vm.setLocalEngine(&rig.engine, &rig.runner);
}

TEST_CASE("Generate locally: no confirmation, allowed in Local only, cancellable", "[viewmodel][ai][local]")
{
    LocalRig rig;
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
    REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    REQUIRE(vm.hasPack());
    CHECK_FALSE(vm.localReady()); // not connected
    CHECK_FALSE(vm.canGenerateLocally());
    CHECK_FALSE(vm.generateLocally());

    vm.setLocalEngine(&rig.engine, &rig.runner);
    CHECK_FALSE(vm.localReady()); // nothing installed
    CHECK_FALSE(vm.generateLocally());
    CHECK(vm.sendError().contains(QStringLiteral("Settings > AI")));

    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    rig.installModel();
    rig.engine.refresh();
    CHECK(vm.localReady());

    // Local only: the provider is not offered, the local engine is
    REQUIRE(rig.send.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("local_only")));
    CHECK_FALSE(vm.canSend());
    CHECK_FALSE(vm.canGenerateLocally()); // the secret check no longer applies: the preview is built again
    vm.refresh();
    REQUIRE(idle(vm));
    REQUIRE(vm.canGenerateLocally());
    vm.setNote(QStringLiteral("Users asked for the answer"));
    REQUIRE(vm.generateLocally());
    CHECK(vm.sendPhase() == QStringLiteral("generating"));
    CHECK(vm.generatingLocally());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("proposal"));
    CHECK(vm.proposalSubject() == QStringLiteral("feat(app): return the answer"));
    CHECK(vm.proposalBody() == QStringLiteral("Return 42 from main."));
    CHECK(rig.runner.calls == 1);
    {
        const std::scoped_lock lock(rig.runner.mutex);
        CHECK(rig.runner.last.user.find("return 42;") != std::string::npos);
        CHECK(rig.runner.last.user.find("Users asked for the answer") != std::string::npos);
        CHECK_FALSE(rig.runner.last.grammar.empty());
    }
    CHECK(rig.send.server.requests.isEmpty()); // nothing reached the provider

    // Regenerate stays local; a blocked run reports its stage and stops on cancel
    rig.runner.block = true;
    REQUIRE(vm.regenerate());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.localStage() == QStringLiteral("reading"); }, 5000));
    CHECK(vm.localProgress() == 0.5);
    // A settings change that keeps local inference allowed does not stop it
    rig.send.settings.setAiDefaultRepositoryMode(QStringLiteral("local_only"));
    QTest::qWait(50);
    CHECK(vm.sendPhase() == QStringLiteral("generating"));
    vm.cancelSend();
    CHECK(vm.sendPhase() == QStringLiteral("proposal")); // the previous proposal stays
    CHECK(vm.localStage().isEmpty());
    CHECK(rig.runner.calls == 2);
    rig.runner.block = false;

    // A generation continues when the dialog closes, and can be reopened on the same repository.
    rig.runner.block = true;
    REQUIRE(vm.generateLocally());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.localStage() == QStringLiteral("reading"); }, 5000));
    CHECK(vm.busyRepositoryPath() == rig.send.path());
    vm.close();
    CHECK(vm.detached());
    CHECK_FALSE(vm.open(rig.send.path(), QStringLiteral("other")));
    REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
    CHECK_FALSE(vm.detached());
    CHECK(vm.sendPhase() == QStringLiteral("generating"));
    CHECK(vm.localProgress() == 0.5);

    QSignalSpy accepted(&vm, &AiEvidencePreviewViewModel::proposalAccepted);
    vm.close();
    rig.runner.block = false;
    REQUIRE(QTest::qWaitFor([&accepted]() { return accepted.size() == 1; }, 5000));
    CHECK(accepted[0][0].toString() == rig.send.path());
    CHECK(accepted[0][1].toString() == QStringLiteral("feat(app): return the answer"));
    CHECK(accepted[0][2].toString() == QStringLiteral("Return 42 from main."));
    CHECK(accepted[0][3].toBool());
    CHECK(vm.busyRepositoryPath().isEmpty());

    // Disabled: a running generation stops, including after the dialog closes.
    REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    rig.runner.block = true;
    REQUIRE(vm.generateLocally());
    vm.close();
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.localStage() == QStringLiteral("reading"); }, 5000));
    REQUIRE(rig.send.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("disabled")));
    CHECK(vm.sendPhase().isEmpty());
    CHECK_FALSE(vm.canGenerateLocally());
    CHECK(accepted.size() == 1);
    rig.runner.block = false;
}

#ifdef __linux__
TEST_CASE("Closing or turning AI off during local inference ends the worker process", "[viewmodel][ai][local]")
{
    LocalRig rig;
    gf::desktop::services::QtLocalEngineRunner runner;
    // A worker that never answers: it records its pid, then waits for its input to end
    const fs::path pidFile = rig.send.dir.path / "bin" / "pid";
    std::ofstream(rig.worker) << "#!/bin/sh\necho $$ > \"$(dirname \"$0\")/pid\"\nexec sleep 60\n";
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    rig.installModel();
    rig.engine.refresh();

    const auto startWorker = [&](AiEvidencePreviewViewModel& vm) -> int
    {
        fs::remove(pidFile);
        REQUIRE(vm.generateLocally());
        REQUIRE(QTest::qWaitFor([&]() { return fs::exists(pidFile) && fs::file_size(pidFile) > 0; }, 10000));
        int pid = 0;
        std::ifstream(pidFile) >> pid;
        REQUIRE(pid > 0);
        REQUIRE(fs::exists("/proc/" + std::to_string(pid)));
        return pid;
    };
    const auto gone = [](const int pid)
    {
        return QTest::qWaitFor([pid]() { return !fs::exists("/proc/" + std::to_string(pid)); }, 5000);
    };

    SECTION("the preview is destroyed, as when the window closes")
    {
        int pid = 0;
        const auto start = std::chrono::steady_clock::now();
        {
            AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
            vm.setLocalEngine(&rig.engine, &runner);
            REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
            REQUIRE(idle(vm));
            REQUIRE(vm.canGenerateLocally());
            pid = startWorker(vm);
        } // the destructor stops and joins the generation
        CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(10)); // not the worker's 60 s
        CHECK(gone(pid));
    }

    SECTION("cancelling a detached generation ends the worker")
    {
        AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
        vm.setLocalEngine(&rig.engine, &runner);
        REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
        REQUIRE(idle(vm));
        const int pid = startWorker(vm);
        vm.close();
        REQUIRE(fs::exists("/proc/" + std::to_string(pid)));
        vm.cancelSend();
        CHECK(vm.busyRepositoryPath().isEmpty());
        CHECK(gone(pid));
    }

    SECTION("AI is turned off while the model reads")
    {
        AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
        vm.setLocalEngine(&rig.engine, &runner);
        REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
        REQUIRE(idle(vm));
        const int pid = startWorker(vm);
        vm.close();
        rig.send.settings.setAiEnabled(false);
        CHECK_FALSE(vm.generatingLocally());
        CHECK(vm.sendPhase().isEmpty());
        CHECK(gone(pid));
        CHECK(vm.proposalSubject().isEmpty()); // nothing arrives later
    }
}
#endif

TEST_CASE("Explain selection: a commit is read alone, explained with links, tests never claimed", "[viewmodel][ai][provider][explain]")
{
    SendRig rig;
    // The staged change of the rig, with a test file, becomes a commit
    std::filesystem::create_directories(rig.repo / "tests");
    std::ofstream(rig.repo / "tests" / "app_tests.cpp") << "TEST_CASE(\"answer\") { CHECK(run() == 42); }\n";
    rig.run({"add", "-A"});
    const std::string first = rig.output({"rev-parse", "HEAD"}).substr(0, 40);
    rig.run({"commit", "-q", "-m", "feat(app): answer 42"});
    const std::string commit = rig.head();
    // Something staged afterwards must never travel with the commit's explanation
    std::ofstream(rig.repo / "src" / "app.cpp") << "int main()\n{\n    return 7; // STAGED LATER\n}\n";
    rig.run({"add", "-A"});

    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    QSignalSpy lines(&vm, &AiEvidencePreviewViewModel::lineRequested);
    REQUIRE(vm.openCommit(rig.path(), QStringLiteral("repo"), QString::fromStdString(commit)));
    REQUIRE(idle(vm));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.hasPack());
    CHECK(vm.source() == QStringLiteral("selection"));
    CHECK(vm.selectionKind() == QStringLiteral("commit"));
    CHECK(vm.selectionSource() == QStringLiteral("commit"));
    CHECK(vm.task() == QStringLiteral("explain"));
    CHECK(vm.parent() == QString::fromStdString(first));
    CHECK(vm.parents().size() == 1);
    CHECK(vm.selectionText() == QStringLiteral("Commit %1 against its parent %2")
                                    .arg(QString::fromStdString(commit.substr(0, 7)), QString::fromStdString(first.substr(0, 7))));
    CHECK(vm.coverageText().startsWith(QStringLiteral("2 files in the selection")));
    REQUIRE(vm.testFiles().size() == 1);
    CHECK(vm.testFiles()[0].toMap()[QStringLiteral("path")].toString() == QStringLiteral("tests/app_tests.cpp"));

    // A selection has one action, and no note travels with it
    vm.setTask(QStringLiteral("message"));
    CHECK(vm.task() == QStringLiteral("explain"));
    vm.setNote(QStringLiteral("NOTE NEVER SENT"));
    REQUIRE(vm.canSend());
    REQUIRE(vm.prepareSend());
    REQUIRE(vm.excerpts().size() == 2); // E1 the program, E2 the test
    CHECK(vm.sendText().contains(QStringLiteral("You explain a change to a code reviewer")));
    CHECK(vm.sendText().contains(QStringLiteral("[E1] src/app.cpp")));
    CHECK_FALSE(vm.sendText().contains(QStringLiteral("STAGED LATER")));
    CHECK_FALSE(vm.sendText().contains(QStringLiteral("NOTE NEVER SENT")));
    CHECK(rig.server.requests.isEmpty()); // nothing before the confirmation

    rig.server.body = R"({"choices":[{"message":{"role":"assistant","content":)"
                      R"("SUMMARY: main now returns 42 and a test checks it.\nCHANGE: E1 | The program returns 42 instead of 0.\n)"
                      R"(CHANGE: E7 | A line the selection does not have.\nCHANGE: E2 | Adds a test, and the tests pass.\n)"
                      R"(CHECK: E2 | Run the new test.\n"}}]})";
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("explanation"));
    REQUIRE(rig.server.requests.size() == 1);
    CHECK_FALSE(rig.server.requests[0].body.contains("STAGED LATER"));
    CHECK(vm.explanationSummary() == QStringLiteral("main now returns 42 and a test checks it."));
    const auto items = vm.explanationItems();
    REQUIRE(items.size() == 2);
    CHECK(items[0].toMap()[QStringLiteral("kind")].toString() == QStringLiteral("change"));
    CHECK(items[0].toMap()[QStringLiteral("path")].toString() == QStringLiteral("src/app.cpp"));
    CHECK(items[1].toMap()[QStringLiteral("kind")].toString() == QStringLiteral("check"));
    CHECK(items[1].toMap()[QStringLiteral("path")].toString() == QStringLiteral("tests/app_tests.cpp"));
    CHECK(vm.explanationDiscarded() == 2);
    CHECK(vm.explanationTestClaims() == 1);

    // A link shows the line in the commit's diff
    REQUIRE(vm.openLine(0));
    REQUIRE(lines.size() == 1);
    CHECK(lines[0][1].toString() == QStringLiteral("commit"));
    CHECK(lines[0][2].toString() == QString::fromStdString(commit));
    CHECK(lines[0][3].toString() == QStringLiteral("src/app.cpp"));
    CHECK(lines[0][4].toInt() == items[0].toMap()[QStringLiteral("newLine")].toInt());
    CHECK_FALSE(vm.openLine(5));

    const QString text = vm.explanationText();
    CHECK(text.contains(QStringLiteral("The program returns 42 instead of 0.")));
    CHECK(text.contains(QStringLiteral("Tests added or changed (not run): tests/app_tests.cpp")));

    // Explain again with the same approval, then the staging view of the same object drops the selection
    REQUIRE(vm.regenerate());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() == QStringLiteral("explanation"); }, 10000));
    CHECK(rig.server.requests.size() == 2);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    CHECK(vm.source() == QStringLiteral("staging"));
    CHECK(vm.task() == QStringLiteral("message"));
    CHECK(vm.explanationItems().isEmpty());
    CHECK(vm.testFiles().isEmpty());
    CHECK_FALSE(vm.regenerate()); // the explanation's approval does not cover the staging
}

TEST_CASE("Explain selection: a merge against the chosen parent, a block of the staging", "[viewmodel][ai][explain]")
{
    SendRig rig;
    rig.run({"commit", "-q", "-m", "main change"});
    const std::string mainTip = rig.head();
    rig.run({"checkout", "-q", "-b", "side", "HEAD~1"});
    std::ofstream(rig.repo / "side.txt") << "from side\n";
    rig.run({"add", "-A"});
    rig.run({"commit", "-q", "-m", "side change"});
    const std::string side = rig.head();
    rig.run({"checkout", "-q", "main"});
    rig.run({"merge", "-q", "--no-ff", "-m", "merge side", "side"});
    const std::string merge = rig.head();

    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    REQUIRE(vm.openCommit(rig.path(), QStringLiteral("repo"), QString::fromStdString(merge)));
    REQUIRE(idle(vm));
    REQUIRE(vm.parents().size() == 2);
    CHECK(vm.parent() == QString::fromStdString(mainTip));
    REQUIRE(vm.files().size() == 1);
    CHECK(vm.files()[0].toMap()[QStringLiteral("path")].toString() == QStringLiteral("side.txt"));

    vm.setParent(QString::fromStdString(side));
    REQUIRE(idle(vm));
    CHECK(vm.parent() == QString::fromStdString(side));
    REQUIRE(vm.files().size() == 1);
    CHECK(vm.files()[0].toMap()[QStringLiteral("path")].toString() == QStringLiteral("src/app.cpp"));
    vm.setParent(QStringLiteral("0123456789abcdef0123456789abcdef01234567")); // not a parent: ignored
    CHECK(vm.parent() == QString::fromStdString(side));

    // One block of the staging, next to a change that is not staged
    std::string body;
    for (int i = 1; i <= 20; ++i) body += "line " + std::to_string(i) + "\n";
    std::ofstream(rig.repo / "notes.txt") << body;
    rig.run({"add", "-A"});
    rig.run({"commit", "-q", "-m", "notes"});
    std::string staged = body;
    staged.replace(staged.find("line 2\n"), 7, "LINE 2\n");
    std::ofstream(rig.repo / "notes.txt") << staged;
    rig.run({"add", "-A"});
    std::string worktree = staged;
    worktree.replace(worktree.find("line 18\n"), 8, "WORKTREE 18\n");
    std::ofstream(rig.repo / "notes.txt") << worktree;

    QVariantMap hunk{{QStringLiteral("source"), QStringLiteral("staged")}, {QStringLiteral("path"), QStringLiteral("notes.txt")},
                     {QStringLiteral("oldStart"), 1}, {QStringLiteral("oldCount"), 5},
                     {QStringLiteral("newStart"), 1}, {QStringLiteral("newCount"), 5}};
    REQUIRE(vm.openHunk(rig.path(), QStringLiteral("repo"), hunk));
    REQUIRE(idle(vm));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.hasPack());
    CHECK(vm.selectionKind() == QStringLiteral("hunk"));
    CHECK(vm.selectionSource() == QStringLiteral("staged"));
    CHECK(vm.parents().isEmpty());
    CHECK(vm.selectionText() == QStringLiteral("One block of notes.txt (@@ -1,5 +1,5 @@), in the staged changes"));
    REQUIRE(vm.excerpts().size() == 1);
    CHECK(vm.excerpts()[0].toMap()[QStringLiteral("text")].toString() == QStringLiteral("-line 2\n+LINE 2"));

    // The staging moved: the explanation is marked, nothing reruns by itself
    vm.markStale();
    CHECK(vm.stale());
    CHECK_FALSE(vm.canSend());

    // Unknown sources and missing paths are refused before any git
    CHECK_FALSE(vm.openHunk(rig.path(), QStringLiteral("repo"), QVariantMap{{QStringLiteral("source"), QStringLiteral("elsewhere")},
                                                                            {QStringLiteral("path"), QStringLiteral("notes.txt")}}));
    CHECK_FALSE(vm.openHunk(rig.path(), QStringLiteral("repo"), QVariantMap{{QStringLiteral("source"), QStringLiteral("commit")},
                                                                            {QStringLiteral("path"), QStringLiteral("notes.txt")}}));
    // AI off for the repository: nothing opens
    rig.settings.setAiEnabled(false);
    CHECK_FALSE(vm.openCommit(rig.path(), QStringLiteral("repo"), QString::fromStdString(merge)));
    CHECK(vm.source() == QStringLiteral("staging"));
}

TEST_CASE("Explain selection locally: the grammar bounds the answer, nothing is sent", "[viewmodel][ai][local][explain]")
{
    LocalRig rig;
    rig.send.run({"commit", "-q", "-m", "feat(app): answer 42"});
    const std::string commit = rig.send.head();
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
    vm.setLocalEngine(&rig.engine, &rig.runner);
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    rig.installModel();
    rig.engine.refresh();
    REQUIRE(vm.openCommit(rig.send.path(), QStringLiteral("repo"), QString::fromStdString(commit)));
    REQUIRE(idle(vm));
    REQUIRE(vm.canGenerateLocally());

    rig.runner.answer = "SUMMARY: Returns 42.\nCHANGE: E1 | main returns 42 instead of 0.\n";
    REQUIRE(vm.generateLocally());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("explanation"));
    CHECK(vm.explanationSummary() == QStringLiteral("Returns 42."));
    REQUIRE(vm.explanationItems().size() == 1);
    {
        const std::scoped_lock lock(rig.runner.mutex);
        CHECK(rig.runner.last.grammar == gf::ai::bl::SelectionExplainer::grammar());
        CHECK(rig.runner.last.temperature == 0.0);
        CHECK(rig.runner.last.user.find("[E1] src/app.cpp") != std::string::npos);
    }
    CHECK(rig.send.server.requests.isEmpty());
}

TEST_CASE("Summarize before push: the range is shown first, from local refs, and summarized for reviewers", "[viewmodel][ai][provider][explain][range]")
{
    SendRig rig;
    const std::string first = rig.head();
    // A local copy of the remote's main branch, as a fetch would have left it; the branch tracks nothing
    rig.run({"update-ref", "refs/remotes/origin/main", first});
    rig.run({"checkout", "-q", "-b", "feature"});
    rig.run({"commit", "-q", "-m", "feat(app): answer 42"});
    std::filesystem::create_directories(rig.repo / "tests");
    std::ofstream(rig.repo / "tests" / "app_tests.cpp") << "TEST_CASE(\"answer\") { CHECK(run() == 42); }\n";
    rig.run({"add", "-A"});
    rig.run({"commit", "-q", "-m", "test(app): cover the answer"});
    const std::string head = rig.head();
    // Staged and not staged changes never travel with the summary
    std::ofstream(rig.repo / "src" / "app.cpp") << "int main() { return 7; } // NOT COMMITTED\n";
    rig.run({"add", "-A"});

    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);
    QSignalSpy lines(&vm, &AiEvidencePreviewViewModel::lineRequested);
    CHECK_FALSE(vm.openRange(rig.path(), QStringLiteral("repo"), QStringLiteral("  ")));
    REQUIRE(vm.openRange(rig.path(), QStringLiteral("repo"), QStringLiteral("feature")));
    REQUIRE(idle(vm));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.hasPack());
    CHECK(vm.source() == QStringLiteral("selection"));
    CHECK(vm.selectionKind() == QStringLiteral("range"));
    CHECK(vm.selectionSource() == QStringLiteral("range"));
    CHECK(vm.task() == QStringLiteral("explain"));
    CHECK(vm.upstreamState() == QStringLiteral("not_set"));
    CHECK(vm.upstreamNotice().startsWith(QStringLiteral("The branch has no upstream")));
    CHECK(vm.upstreamNotice().contains(QStringLiteral("Compared with origin/main instead. GitFlux did not fetch, and pushes nothing.")));
    REQUIRE(vm.rangeBases().size() == 2);
    CHECK(vm.rangeBase() == QStringLiteral("refs/remotes/origin/main"));
    CHECK(vm.rangeBases()[1].toMap()[QStringLiteral("kind")].toString() == QStringLiteral("local_default"));
    CHECK(vm.rangeTotal() == 2);
    REQUIRE(vm.rangeCommits().size() == 2);
    CHECK(vm.rangeCommits()[0].toMap()[QStringLiteral("subject")].toString() == QStringLiteral("feat(app): answer 42"));
    CHECK(vm.selectionText() == QStringLiteral("2 commits of feature after origin/main (%1..%2)")
                                    .arg(QString::fromStdString(first.substr(0, 7)), QString::fromStdString(head.substr(0, 7))));
    CHECK(vm.parent() == QString::fromStdString(first));
    REQUIRE(vm.testFiles().size() == 1);

    REQUIRE(vm.prepareSend());
    CHECK(vm.sendText().contains(QStringLiteral("You summarize, for the reviewers, the commits a developer is about to push.")));
    CHECK(vm.sendText().contains(QStringLiteral("test(app): cover the answer")));
    CHECK_FALSE(vm.sendText().contains(QStringLiteral("NOT COMMITTED")));
    CHECK(rig.server.requests.isEmpty()); // nothing before the confirmation

    rig.server.body = R"({"choices":[{"message":{"role":"assistant","content":)"
                      R"("SUMMARY: main returns 42, with a test.\nCHANGE: E1 | main returns 42 instead of 0.\n)"
                      R"(CHECK: E2 | Run the new test before pushing.\n"}}]})";
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("explanation"));
    REQUIRE(rig.server.requests.size() == 1);
    CHECK_FALSE(rig.server.requests[0].body.contains("NOT COMMITTED"));
    REQUIRE(vm.explanationItems().size() == 2);

    // A link opens the file in the range's combined diff: from where the branch left the base to its tip
    REQUIRE(vm.openLine(0));
    REQUIRE(lines.size() == 1);
    CHECK(lines[0][1].toString() == QStringLiteral("range"));
    CHECK(lines[0][2].toString() == QString::fromStdString(head));

    // The copy for the review: the range, why it is not the upstream, the summary, the commits, tests not run
    const QString text = vm.explanationText();
    CHECK(text.startsWith(QStringLiteral("2 commits of feature after origin/main")));
    CHECK(text.contains(QStringLiteral("The branch has no upstream")));
    CHECK(text.contains(QStringLiteral("main returns 42 instead of 0.")));
    CHECK(text.contains(QStringLiteral("Commits:\n- %1 feat(app): answer 42\n").arg(QString::fromStdString(rig.output({"rev-parse", "--short=7", "HEAD~1"})).trimmed())));
    CHECK(text.contains(QStringLiteral("Tests added or changed (not run): tests/app_tests.cpp")));

    // Another base: a new range, a new approval
    vm.setBase(QStringLiteral("refs/heads/nope")); // not offered: ignored
    CHECK(vm.rangeBase() == QStringLiteral("refs/remotes/origin/main"));
    vm.setBase(QStringLiteral("refs/heads/main"));
    REQUIRE(idle(vm));
    CHECK(vm.rangeBase() == QStringLiteral("refs/heads/main"));
    CHECK(vm.sendPhase().isEmpty());
    CHECK(vm.explanationItems().isEmpty());
    CHECK_FALSE(vm.regenerate());

    // An upstream configured and never fetched is reported, and nothing is fetched to find it
    rig.run({"config", "branch.feature.remote", "origin"});
    rig.run({"config", "branch.feature.merge", "refs/heads/feature"});
    rig.run({"config", "remote.origin.url", gf::desktop::pathToQString(rig.dir.path / "nowhere").toStdString()});
    rig.run({"config", "remote.origin.fetch", "+refs/heads/*:refs/remotes/origin/*"});
    REQUIRE(vm.openRange(rig.path(), QStringLiteral("repo"), QStringLiteral("feature")));
    REQUIRE(idle(vm));
    CHECK(vm.upstreamState() == QStringLiteral("not_fetched"));
    CHECK(vm.upstreamName() == QStringLiteral("origin/feature"));
    CHECK(vm.upstreamNotice().startsWith(QStringLiteral("No local copy of the upstream origin/feature")));
    CHECK_FALSE(std::filesystem::exists(rig.repo / ".git" / "FETCH_HEAD"));

    // Nothing after the base: said in words
    rig.run({"update-ref", "refs/remotes/origin/feature", head});
    vm.refresh();
    REQUIRE(idle(vm));
    CHECK(vm.upstreamState().isEmpty());
    CHECK_FALSE(vm.hasPack());
    CHECK(vm.errorMessage().startsWith(QStringLiteral("Nothing to summarize")));

    // Back to the staging: the range is gone
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    CHECK(vm.rangeBases().isEmpty());
    CHECK(vm.rangeCommits().isEmpty());
    CHECK(vm.selectionKind().isEmpty());
}

TEST_CASE("Assess two commits: groups checked against the staging, highlighted on request, the index untouched", "[viewmodel][ai][provider][split]")
{
    SendRig rig;
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr, &rig.transport, &rig.vault);

    // One staged file: GitFlux says there is nothing to split before any model runs
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    vm.setTask(QStringLiteral("split"));
    CHECK(vm.task() == QStringLiteral("split"));
    CHECK_FALSE(vm.canSplitFiles());
    CHECK_FALSE(vm.canSend());
    CHECK_FALSE(vm.prepareSend());

    // A second, unrelated change staged with the first
    std::filesystem::create_directories(rig.repo / "docs");
    std::ofstream(rig.repo / "docs" / "guide.md") << "# Guide\n\nRun the app.\n";
    rig.run({"add", "-A"});
    const std::string indexBefore = rig.output({"diff", "--cached", "--name-status"});
    vm.refresh();
    REQUIRE(idle(vm));
    REQUIRE(vm.canSplitFiles());
    REQUIRE(vm.prepareSend());
    // The files go labelled, with the note, as part of the approved content
    CHECK(vm.sendText().contains(QStringLiteral("<files>\nF1 docs/guide.md (+3 -0)\nF2 src/app.cpp (+4 -1)\n</files>")));

    rig.server.body = R"({"choices":[{"message":{"role":"assistant","content":)"
                      R"("VERDICT: split\nGROUP 1: F2, F7 | return 42\nGROUP 2: F1 | a guide\nWHY: the guide documents nothing of the change\n"}}]})";
    REQUIRE(vm.confirmSend());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("split"));
    CHECK(vm.splitVerdict() == QStringLiteral("split"));
    const auto groups = vm.splitGroups();
    REQUIRE(groups.size() == 2);
    CHECK(groups[0].toMap()[QStringLiteral("paths")].toStringList() == QStringList{QStringLiteral("src/app.cpp")});
    CHECK(groups[0].toMap()[QStringLiteral("reason")].toString() == QStringLiteral("return 42"));
    CHECK(groups[1].toMap()[QStringLiteral("paths")].toStringList() == QStringList{QStringLiteral("docs/guide.md")});
    CHECK(vm.splitReason() == QStringLiteral("the guide documents nothing of the change"));
    CHECK(vm.splitDiscarded() == 1); // F7: the staging has two files
    CHECK(vm.splitUnassigned().isEmpty());

    // A click highlights a group's files; the same click clears them
    CHECK(vm.highlightedFiles().isEmpty());
    vm.highlightGroup(1);
    CHECK(vm.highlightedGroup() == 1);
    CHECK(vm.highlightedFiles() == QStringList{QStringLiteral("docs/guide.md")});
    vm.highlightGroup(1);
    CHECK(vm.highlightedFiles().isEmpty());
    vm.highlightGroup(5);
    CHECK(vm.highlightedGroup() == -1);
    vm.highlightGroup(0);

    const QString copied = vm.splitText();
    CHECK(copied.contains(QStringLiteral("Commit 1: return 42\n- src/app.cpp\n")));
    CHECK(copied.contains(QStringLiteral("Commit 2: a guide\n- docs/guide.md\n")));

    // Nothing was staged, unstaged or committed for it
    CHECK(rig.output({"diff", "--cached", "--name-status"}) == indexBefore);

    // Another action drops the result and the highlight
    vm.setTask(QStringLiteral("message"));
    CHECK(vm.splitVerdict().isEmpty());
    CHECK(vm.highlightedFiles().isEmpty());
    CHECK_FALSE(vm.regenerate()); // the assessment's approval does not cover a message
    CHECK(rig.server.requests.size() == 1);
}

TEST_CASE("Assess two commits locally: the grammar holds the staging's labels, nothing is sent", "[viewmodel][ai][local][split]")
{
    LocalRig rig;
    std::ofstream(rig.send.repo / "src" / "theme.qml") << "Item { color: \"black\" }\n";
    rig.send.run({"add", "-A"});
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
    REQUIRE(vm.open(rig.send.path(), QStringLiteral("repo")));
    REQUIRE(idle(vm));
    vm.setLocalEngine(&rig.engine, &rig.runner);
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    rig.installModel();
    rig.engine.refresh();

    vm.setTask(QStringLiteral("split"));
    CHECK_FALSE(vm.localSplitReliable()); // measured: the catalog's model rarely finds the groups
    REQUIRE(vm.canGenerateLocally());
    rig.runner.answer = "VERDICT: together | the theme shows the answer\n";
    REQUIRE(vm.generateLocally());
    REQUIRE(QTest::qWaitFor([&vm]() { return vm.sendPhase() != QStringLiteral("generating"); }, 10000));
    INFO(vm.sendError().toStdString());
    REQUIRE(vm.sendPhase() == QStringLiteral("split"));
    CHECK(vm.splitVerdict() == QStringLiteral("together"));
    CHECK(vm.splitReason() == QStringLiteral("the theme shows the answer"));
    CHECK(vm.splitGroups().isEmpty());
    {
        const std::scoped_lock lock(rig.runner.mutex);
        CHECK(rig.runner.last.grammar.find("file ::= \"F2\" | \"F1\"\n") != std::string::npos);
        CHECK(rig.runner.last.user.find("<files>\nF1 src/app.cpp") != std::string::npos);
        CHECK(rig.runner.last.temperature == 0.0);
    }
    CHECK(rig.send.server.requests.isEmpty());
}

TEST_CASE("A large staging: the dialog says it is read in parts, folds the excerpts and drops a useless Include", "[qml][ai][digest]")
{
    LocalRig rig;
    for (int f = 0; f < 8; ++f)
    {
        std::string text;
        for (int block = 0; block < 12; ++block)
        {
            for (int line = 0; line < 12; ++line)
            {
                text += "int value_" + std::to_string(f) + "_" + std::to_string(block) + "_" + std::to_string(line) + " = compute(1, 2);\n";
            }
            text += "\n\n\n\n\n\n\n\n"; // apart: one hunk per block
        }
        std::ofstream(rig.send.repo / "src" / ("part_" + std::to_string(f) + ".cpp")) << text;
    }
    rig.send.run({"add", "-A"});
    AiEvidencePreviewViewModel vm(*rig.send.git, rig.send.settings, nullptr, &rig.send.transport, &rig.send.vault);
    vm.setLocalEngine(&rig.engine, &rig.runner);
    REQUIRE(rig.send.settings.setAiLocalWorkerPath(gf::desktop::pathToQString(rig.worker)).isEmpty());
    rig.installModel();
    rig.engine.refresh();
    REQUIRE(vm.localReady());

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 1200; height: 800; visible: true
    property alias dialog: dialog
    V.AiEvidencePreviewModal { id: dialog } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* dialog = window->property("dialog").value<QObject*>();
    REQUIRE(dialog != nullptr);
    dialog->setProperty("previewVm", QVariant::fromValue(static_cast<QObject*>(&vm)));
    QVariant opened;
    QMetaObject::invokeMethod(dialog, "openForRepository", Q_RETURN_ARG(QVariant, opened), Q_ARG(QVariant, rig.send.path()),
                              Q_ARG(QVariant, QStringLiteral("repo")));
    REQUIRE(opened.toBool());
    REQUIRE(QTest::qWaitFor([&vm]() { return !vm.isBuilding() && vm.hasPack(); }, 10000));
    REQUIRE(vm.localDigestParts() >= 2);
    REQUIRE(QTest::qWaitFor([dialog]() { return dialog->property("opened").toBool(); }, 3000));

    auto* content = qobject_cast<QQuickWindow*>(window.get())->contentItem();
    const auto item = [content](const QString& name) { return content->findChild<QQuickItem*>(name); };
    // Repeater delegates are found through the item tree, not the object tree
    const auto includes = [content]()
    {
        int n = 0;
        std::vector<QQuickItem*> stack{content};
        while (!stack.empty())
        {
            QQuickItem* current = stack.back();
            stack.pop_back();
            if (current->objectName().startsWith(QStringLiteral("aiPreviewInclude_")) && current->isVisible()) ++n;
            for (auto* child : current->childItems()) stack.push_back(child);
        }
        return n;
    };
    REQUIRE(item(QStringLiteral("aiLocalDigestNote")) != nullptr);
    CHECK(item(QStringLiteral("aiLocalDigestNote"))->isVisible());
    CHECK(item(QStringLiteral("aiLocalDigestNote"))->property("text").toString().contains(QStringLiteral("parts")));
    // The model, where it runs and its context (task 7.9): an older worker answers no probe
    REQUIRE(item(QStringLiteral("aiLocalModelLine")) != nullptr);
    CHECK(item(QStringLiteral("aiLocalModelLine"))->property("text").toString().startsWith(QStringLiteral("Local engine: Qwen3 1.7B on this computer, with a context of")));
    CHECK(vm.localContextTokens() == 4608);

    // Folded: no excerpt card at all
    CHECK(includes() == 0);
    REQUIRE(item(QStringLiteral("aiPreviewDigestExcerpts")) != nullptr);
    CHECK(item(QStringLiteral("aiPreviewDigestExcerpts"))->isVisible());
    // A provider is configured: Include still changes what it receives
    CHECK(item(QStringLiteral("aiPreviewDigestExcerpts"))->property("text").toString().contains(QStringLiteral("provider")));
    auto* toggle = item(QStringLiteral("aiPreviewExcerptsToggle"));
    REQUIRE(toggle != nullptr);
    QMetaObject::invokeMethod(toggle, "clicked");
    REQUIRE(QTest::qWaitFor([&includes]() { return includes() > 0; }, 3000));

    // A provider is ready: its row is shown
    REQUIRE(item(QStringLiteral("aiProviderRow")) != nullptr);
    CHECK(item(QStringLiteral("aiProviderRow"))->isVisible());

    // No provider ready (OpenAI without a key): nothing about providers is left, Include is gone
    REQUIRE(rig.send.settings.setAiProviderEndpoint(QStringLiteral("https://api.openai.com/v1"), QStringLiteral("gpt-4o-mini"),
                                                    QStringLiteral("openai"))
                .isEmpty());
    REQUIRE_FALSE(vm.providerReady());
    REQUIRE(QTest::qWaitFor([&item]() { return !item(QStringLiteral("aiProviderRow"))->isVisible(); }, 3000));
    CHECK(dialog->property("providerShown").toBool() == false);
    CHECK(includes() == 0);
    CHECK_FALSE(item(QStringLiteral("aiPreviewDigestExcerpts"))->property("text").toString().contains(QStringLiteral("provider")));
    REQUIRE(rig.send.settings.setAiProviderEndpoint(rig.send.server.baseUrl(), QStringLiteral("qwen3:4b"), QStringLiteral("openai_compatible"))
                .isEmpty());
    REQUIRE(vm.providerReady());
    REQUIRE(QTest::qWaitFor([&includes]() { return includes() > 0; }, 3000));

    // Local only: nothing would reach a provider, so Include has no effect and is gone
    REQUIRE(rig.send.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("local_only")));
    vm.refresh();
    REQUIRE(QTest::qWaitFor([&vm]() { return !vm.isBuilding() && vm.hasPack(); }, 10000));
    REQUIRE(QTest::qWaitFor([&includes]() { return includes() == 0; }, 3000));
    CHECK_FALSE(item(QStringLiteral("aiPreviewDigestExcerpts"))->property("text").toString().contains(QStringLiteral("provider")));

    // The same large staging is a single inference from the commit panel's quick action.
    REQUIRE(QMetaObject::invokeMethod(dialog, "close"));
    REQUIRE(QTest::qWaitFor([dialog]() { return !dialog->property("visible").toBool(); }));
    QSignalSpy proposal(&vm, &AiEvidencePreviewViewModel::proposalAccepted);
    REQUIRE(vm.generateQuickly(rig.send.path(), QStringLiteral("repo"), {}, {}));
    REQUIRE(QTest::qWaitFor([&] { return proposal.size() == 1; }, 10000));
    CHECK(rig.runner.calls == 1);
}
