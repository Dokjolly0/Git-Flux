#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "core/modules/ai/bl/evidence_secret_gate.hpp"
#include "core/modules/settings/bl/settings_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/ai_secret_codec.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/services/qt_http_transport.hpp"
#include "desktop/viewmodels/ai_evidence_preview_viewmodel.hpp"
#include "desktop/viewmodels/ai_provider_viewmodel.hpp"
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
#include <QQuickStyle>
#include <QSignalSpy>
#include <QTest>

#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>

using gf::desktop::AiEvidencePreviewViewModel;
using gf::desktop::AiProviderViewModel;
using gf::desktop::QtHttpTransport;
using gf::desktop::SettingsViewModel;
using HttpError = gf::ai::bo::HttpError;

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

    struct SendRig
    {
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
