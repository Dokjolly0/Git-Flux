#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/commit_style_service.hpp"
#include "core/modules/ai/bl/evidence_path_policy.hpp"
#include "core/modules/ai/bl/evidence_secret_gate.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/secret_scan_service.hpp"
#include "core/modules/plugins/ports/external_process_runner.hpp"
#include "core/modules/plugins/ports/secret_scanner_provider.hpp"
#include "support/fake_settings_store.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace gf::ai::bl;
using namespace gf::ai::bo;
using namespace std::string_literals;
namespace plugins = gf::plugins;

namespace
{
    StyleSample sample(std::string subject, const bool body = false, std::vector<std::string> paths = {})
    {
        return StyleSample{.subject = std::move(subject), .hasBody = body, .paths = std::move(paths)};
    }

    EvidencePack packWith(const std::string& path, const std::uint32_t newLine, const std::uint32_t added)
    {
        EvidencePack pack;
        pack.fingerprint = "f1";
        ChangedFile file;
        file.path = file.displayPath = path;
        file.added = added;
        file.removed = 0;
        pack.files.push_back(file);
        EvidenceExcerpt e;
        e.newLine = newLine;
        e.addedLines = added;
        e.text = "+line";
        pack.excerpts.push_back(e);
        pack.header = "1\t0\t" + path + "\n";
        return pack;
    }

    plugins::bo::SecretFinding finding(std::string file, const std::uint64_t line)
    {
        plugins::bo::SecretFinding f;
        f.file = std::move(file);
        f.startLine = line;
        f.endLine = line;
        f.ruleId = "generic-api-key";
        f.description = "Generic API Key";
        f.secretPreview = "abc***";
        return f;
    }

    class NoProcessRunner final : public plugins::ports::IExternalProcessRunner
    {
    public:
        std::expected<plugins::ports::ExternalProcessResult, plugins::ports::ExternalProcessError>
        run(const plugins::ports::ExternalProcessRequest&, std::stop_token) override
        {
            return plugins::ports::ExternalProcessResult{0, "", "", 1};
        }

        std::optional<std::filesystem::path> findExecutableInPath(std::string_view) const override { return std::nullopt; }
    };

    class ScriptedScanner final : public plugins::ports::ISecretScannerProvider
    {
    public:
        std::expected<plugins::bo::SecretScanReport, plugins::bo::PluginError> next = plugins::bo::SecretScanReport{};
        mutable std::vector<plugins::bo::SecretScanOptions> requests;

        std::string_view pluginId() const noexcept override { return plugins::bo::kGitleaksPluginId; }

        std::expected<std::string, plugins::bo::PluginError>
        detectVersion(const std::filesystem::path&, std::stop_token) const override
        {
            return "8.30.1";
        }

        std::expected<plugins::bo::SecretScanReport, plugins::bo::PluginError>
        scanRepository(const std::filesystem::path&, const std::filesystem::path&, const plugins::bo::SecretScanOptions& options,
                       std::stop_token, plugins::bo::SecretScanProgressCallback) const override
        {
            requests.push_back(options);
            return next;
        }
    };

    struct ScannerFixture
    {
        std::filesystem::path binary = std::filesystem::temp_directory_path() / "gf_ai_gitleaks_fake" / "gitleaks";
        plugins::bl::OfficialPluginCatalog catalog;
        gf::tests::FakeSettingsStore store;
        NoProcessRunner runner;
        plugins::bl::PluginManagerService manager{catalog, store, runner, plugins::bo::PlatformTarget::LinuxX64};
        ScriptedScanner scanner;
        plugins::bl::SecretScanService service{manager, {&scanner}};

        ScannerFixture()
        {
            std::filesystem::create_directories(binary.parent_path());
            std::ofstream(binary) << "fake";
        }

        ~ScannerFixture()
        {
            std::error_code ec;
            std::filesystem::remove_all(binary.parent_path(), ec);
        }

        void install() { REQUIRE(manager.recordManagedInstall(plugins::bo::kGitleaksPluginId, "8.30.1", binary).has_value()); }
    };
} // namespace

TEST_CASE("Commit style follows the weighted majority of the recent window", "[unit][ai][style]")
{
    std::vector<StyleSample> window;
    for (int i = 0; i < 30; ++i) window.push_back(sample("feat(git): change " + std::to_string(i), true, {"src/git/a.cpp"}));
    for (int i = 0; i < 20; ++i) window.push_back(sample("fix: older change", false, {"docs/x.md"}));

    const auto profile = CommitStyleService::compute(window, {"src/git/b.cpp"});
    CHECK(profile.sampledCommits == 50);
    CHECK(profile.conventionalCommits == 50);
    CHECK(profile.expectBody);
    CHECK(profile.expectScope);
    CHECK(profile.suggestedScope == "git");
    CHECK(profile.scopeMatchesPaths); // same folder
    CHECK(profile.frequentScope == "git");
    REQUIRE(profile.types.size() == 2);
    CHECK(profile.types[0].first == "feat");
    CHECK(profile.language == "");

    // Old habits weigh less: 20 recent commits without body or scope beat 30 older ones with them
    std::vector<StyleSample> changed;
    for (int i = 0; i < 20; ++i) changed.push_back(sample("refactor: newer style without scope"));
    for (int i = 0; i < 30; ++i) changed.push_back(sample("feat(ui): the old style", true));
    const auto recent = CommitStyleService::compute(changed, {}); // the 20 newest weigh 810 of 1275
    CHECK_FALSE(recent.expectBody);
    CHECK_FALSE(recent.expectScope);
    CHECK(recent.suggestedScope.empty());
    CHECK(recent.frequentScope == "ui");
}

TEST_CASE("Commit style votes the scope with the paths of the change", "[unit][ai][style]")
{
    // "ui" is more frequent and shares the top-level folder (x2); "git" touched the same file (x8)
    std::vector<StyleSample> window{
        sample("feat(ui): newest", false, {"src/ui/view.qml"}),
        sample("feat(ui): second", false, {"src/ui/panel.qml"}),
        sample("fix(git): third", false, {"src/core/git/status.cpp"}),
        sample("feat(ui): fourth", false, {"src/ui/other.qml"}),
    };
    const auto profile = CommitStyleService::compute(window, {"src/core/git/status.cpp"});
    CHECK(profile.frequentScope == "ui");    // 50 + 49 + 47 = 146 against 48
    CHECK(profile.suggestedScope == "git");  // 48 * 8 = 384 against 146 * 2 = 292
    CHECK(profile.scopeMatchesPaths);

    // Only a shared folder (x4): 192 is not enough
    window[2].paths = {"src/core/git/diff.cpp"};
    const auto onlyTop = CommitStyleService::compute(window, {"src/core/git/status.cpp"});
    CHECK(onlyTop.suggestedScope == "ui");
    CHECK_FALSE(onlyTop.scopeMatchesPaths); // ui shares only "src": the habit, not this change's area
}

TEST_CASE("Commit style ignores references, odd subjects and gives no scope without a majority", "[unit][ai][style]")
{
    std::vector<StyleSample> window{
        sample("feat(#12): references are not scopes"),
        sample("fix(ABC-123): neither are ticket ids"),
        sample("Update README"),
        sample("feat(): empty scope is not conventional"),
        sample("chore: aggiorna la documentazione per il rilascio della versione"),
    };
    const auto profile = CommitStyleService::compute(window, {});
    CHECK(profile.conventionalCommits == 3);
    CHECK_FALSE(profile.expectScope);
    CHECK(profile.suggestedScope.empty());
    CHECK(profile.frequentScope.empty());
    CHECK(profile.language == "it");
    CHECK(CommitStyleService::compute({}, {}) == CommitStyleProfile{});
}

TEST_CASE("Commit style parses the log records with their paths", "[unit][ai][style]")
{
    const std::string log = "\x1e" "aaa\x1f" "feat(ai): one\x1f" "Body\n\x1f" "\0\nsrc/a.cpp\0src/b.cpp\0"s
                            "\x1e" "bbb\x1f" "docs: two\x1f" "\x1f" "\0\ndocs/x.md\0"s;
    const auto samples = CommitStyleService::parseLog(log);
    REQUIRE(samples.size() == 2);
    CHECK(samples[0].subject == "feat(ai): one");
    CHECK(samples[0].hasBody);
    CHECK(samples[0].paths == std::vector<std::string>{"src/a.cpp", "src/b.cpp"});
    CHECK_FALSE(samples[1].hasBody);
    CHECK(samples[1].paths == std::vector<std::string>{"docs/x.md"});
}

TEST_CASE("Evidence path policy excludes private keys and credential files by name", "[unit][ai][privacy]")
{
    for (const char* path : {"home/.ssh/id_ed25519", "id_ecdsa", "id_dsa", ".netrc", "ops/.pgpass", ".npmrc", ".pypirc",
                             ".git-credentials", "gcp/credentials.json", "android/release.keystore", "app.jks", "cert.p12"})
    {
        INFO(path);
        CHECK(EvidencePathPolicy::classify(path) == EvidencePathKind::Excluded);
    }
    CHECK(EvidencePathPolicy::classify("home/.ssh/id_ed25519.pub") == EvidencePathKind::Evidence);
    CHECK(EvidencePathPolicy::classify("docs/credentials.md") == EvidencePathKind::Evidence);
}

TEST_CASE("Secret gate maps findings to the excerpts that would be sent", "[unit][ai][privacy]")
{
    const auto pack = packWith("src/config.cpp", 10, 3); // lines 10-12
    const auto inPack = EvidenceSecretGate::findingsInPack(
        pack, {finding("src/config.cpp", 9), finding("src/config.cpp", 11), finding("src/config.cpp", 13),
               finding("src/other.cpp", 11), finding("src/config.cpp", 11)});
    REQUIRE(inPack.size() == 1);
    CHECK(inPack[0].path == "src/config.cpp");
    CHECK(inPack[0].startLine == 11);
    CHECK(inPack[0].ruleId == "generic-api-key");
}

TEST_CASE("Secret gate blocks only with the scanner, and Send anyway binds to the content", "[unit][ai][privacy]")
{
    const auto pack = packWith("src/config.cpp", 10, 3);
    const std::string key = EvidenceSecretGate::contentKey(pack, "");
    CHECK(key != EvidenceSecretGate::contentKey(pack, "note"));

    SECTION("No plugin support or plugin not installed: not scanned, not blocked")
    {
        const auto none = EvidenceSecretGate(nullptr).check("/repo", pack, "");
        CHECK(none.state == SecretCheck::State::NotScanned);
        CHECK(EvidenceSecretGate::allowsSend(none, key));

        ScannerFixture fx;
        const auto notInstalled = EvidenceSecretGate(&fx.service).check("/repo", pack, "");
        CHECK(notInstalled.state == SecretCheck::State::NotScanned);
        CHECK(fx.scanner.requests.empty());
    }

    SECTION("Findings in the content block until accepted for exactly that content")
    {
        ScannerFixture fx;
        fx.install();
        plugins::bo::SecretScanReport report;
        report.findings = {finding("src/config.cpp", 11)};
        fx.scanner.next = report;

        const auto blocked = EvidenceSecretGate(&fx.service).check("/repo", pack, "");
        REQUIRE(fx.scanner.requests.size() == 1);
        CHECK(fx.scanner.requests[0].scope == plugins::bo::SecretScanScope::Staged);
        CHECK(fx.scanner.requests[0].redactSecrets);
        CHECK(blocked.state == SecretCheck::State::Blocked);
        CHECK_FALSE(EvidenceSecretGate::allowsSend(blocked, key));

        const auto accepted = EvidenceSecretGate::acknowledge(blocked);
        CHECK(EvidenceSecretGate::allowsSend(blocked, key, accepted));
        // Another content (here a note) needs a new scan, and the old acceptance does not carry over
        const std::string otherKey = EvidenceSecretGate::contentKey(pack, "why");
        CHECK_FALSE(EvidenceSecretGate::allowsSend(blocked, otherKey, accepted));
        auto stale = accepted;
        stale.contentKey = otherKey;
        CHECK_FALSE(EvidenceSecretGate::allowsSend(blocked, key, stale));

        report.findings = {finding("src/elsewhere.cpp", 1)};
        fx.scanner.next = report;
        const auto clear = EvidenceSecretGate(&fx.service).check("/repo", pack, "");
        CHECK(clear.state == SecretCheck::State::Clear);
        CHECK(EvidenceSecretGate::allowsSend(clear, key));
    }

    SECTION("The scan reads what the pack was read from: the worktree, or the pack's commits (tasks 7b.2 and 7b.3)")
    {
        ScannerFixture fx;
        fx.install();
        plugins::bo::SecretScanReport report;
        // In history a finding carries the line of the commit that added it: any finding in a file with excerpts counts
        report.findings = {finding("src/config.cpp", 40), finding("src/other.cpp", 11)};
        fx.scanner.next = report;

        auto worktree = pack;
        worktree.source = EvidencePack::Source::Worktree;
        const auto clear = EvidenceSecretGate(&fx.service).check("/repo", worktree, "");
        REQUIRE(fx.scanner.requests.size() == 1);
        CHECK(fx.scanner.requests[0].scope == plugins::bo::SecretScanScope::WorkingTree);
        CHECK(clear.state == SecretCheck::State::Clear); // line 40 is outside the excerpt

        fx.scanner.next = report;
        auto range = pack;
        range.source = EvidencePack::Source::Commits;
        range.base = std::string(40, 'a');
        range.head = std::string(40, 'b');
        const auto blocked = EvidenceSecretGate(&fx.service).check("/repo", range, "");
        REQUIRE(fx.scanner.requests.size() == 2);
        CHECK(fx.scanner.requests[1].scope == plugins::bo::SecretScanScope::GitHistory);
        CHECK(fx.scanner.requests[1].revisions == range.base + ".." + range.head);
        CHECK(blocked.state == SecretCheck::State::Blocked);
        REQUIRE(blocked.findings.size() == 1);
        CHECK(blocked.findings[0].startLine == 40);

        // A root commit: that commit alone
        fx.scanner.next = report;
        range.base.clear();
        (void)EvidenceSecretGate(&fx.service).check("/repo", range, "");
        REQUIRE(fx.scanner.requests.size() == 3);
        CHECK(fx.scanner.requests[2].revisions == "-1 " + range.head);
    }

    SECTION("A failed scan blocks without Send anyway")
    {
        ScannerFixture fx;
        fx.install();
        fx.scanner.next = std::unexpected(plugins::bo::PluginError{plugins::bo::PluginErrorCode::ExecutionFailed, "timeout"});
        const auto failed = EvidenceSecretGate(&fx.service).check("/repo", pack, "");
        CHECK(failed.state == SecretCheck::State::Failed);
        CHECK(failed.message == "timeout");
        CHECK_FALSE(EvidenceSecretGate::allowsSend(failed, key, EvidenceSecretGate::acknowledge(failed)));
    }
}
