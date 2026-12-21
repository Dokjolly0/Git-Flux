#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/commit_digest.hpp"
#include "core/modules/ai/bl/local_commit_generator.hpp"
#include "core/modules/ai/bl/local_engine_catalog.hpp"
#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/modules/ai/bl/token_estimator.hpp"
#include "core/modules/ai/bl/translation_catalog.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

using namespace gf::ai::bl;
using namespace gf::ai::bo;

// --- Task 7.8: translation catalogs ------------------------------------------------------------------------

TEST_CASE("Translation catalogs are recognized by their content, not by their name alone", "[unit][ai][digest]")
{
    const std::vector<std::string_view> qt{
        "+    <message>\n+        <location line=\"+12\"/>\n+        <source>Approve this provider</source>\n"
        "+        <translation>Approva questo provider</translation>\n+    </message>"};
    const auto info = TranslationCatalog::detect("src/desktop/translations/git_flux_it.ts", qt);
    REQUIRE(info.has_value());
    CHECK(info->format == "Qt Linguist");
    CHECK(info->language == "it");

    // TypeScript shares the extension
    const std::vector<std::string_view> typescript{"+export function approve(provider: Provider): void {\n+    store.approve(provider);\n+}"};
    CHECK_FALSE(TranslationCatalog::detect("web/src/approve.ts", typescript).has_value());
    // A TS file whose changes only move locations is still a catalog, but it needs an entry to be recognized
    CHECK_FALSE(TranslationCatalog::detect("i18n/app_it.ts", {"-        <location line=\"+3\"/>\n+        <location line=\"+4\"/>"}).has_value());

    const std::vector<std::string_view> po{"+#: src/main.c:12\n+msgid \"Open file\"\n+msgstr \"Apri file\""};
    const auto gettext = TranslationCatalog::detect("po/it.po", po);
    REQUIRE(gettext.has_value());
    CHECK(gettext->format == "gettext");
    CHECK(gettext->language == "it");
    CHECK(TranslationCatalog::detect("locale/template.pot", po).has_value());

    CHECK(TranslationCatalog::detect("Resources/app.it.xlf", {"+<trans-unit id=\"open\">\n+  <source>Open</source>\n+  <target>Apri</target>\n+</trans-unit>"})
              ->format == "XLIFF");
    const auto android = TranslationCatalog::detect("app/src/main/res/values-pt-rBR/strings.xml",
                                                    {"+    <string name=\"open\">Abrir</string>"});
    REQUIRE(android.has_value());
    CHECK(android->format == "Android strings");
    // Any other XML is not
    CHECK_FALSE(TranslationCatalog::detect("app/src/main/res/layout/main.xml", {"+    <string name=\"open\">Abrir</string>"}).has_value());

    CHECK(TranslationCatalog::detect("App/it.lproj/Localizable.strings", {"+\"open\" = \"Apri\";"})->language == "it");

    // Formats with a shared name need a language in the path
    const std::vector<std::string_view> json{"+  \"open\": \"Apri\",\n+  \"close\": \"Chiudi\""};
    CHECK(TranslationCatalog::detect("public/locales/it/common.json", json)->format == "JSON");
    CHECK_FALSE(TranslationCatalog::detect("config/app.json", json).has_value());
    CHECK_FALSE(TranslationCatalog::detect("public/locales/common.json", json).has_value());
    CHECK(TranslationCatalog::detect("config/locales/it.yml", {"+  open: Apri"})->format == "YAML");
    CHECK(TranslationCatalog::detect("src/main/resources/messages_pt_BR.properties", {"+open=Abrir"})->language == "pt-BR");
    CHECK_FALSE(TranslationCatalog::detect("src/main/resources/application.properties", {"+server.port=8080"}).has_value());
    CHECK(TranslationCatalog::detect("Properties/Strings.it-IT.resx", {"+  <data name=\"Open\" xml:space=\"preserve\">\n+    <value>Apri</value>\n+  </data>"})
              .has_value());
    CHECK_FALSE(TranslationCatalog::detect("Forms/Form1.resx", {"+  <data name=\"Open\">\n+    <value>Apri</value>\n+  </data>"}).has_value());

    // Code inside a locale folder stays code
    CHECK_FALSE(TranslationCatalog::detect("src/locales/it/index.json", {"+import x from 'y';\n+export default x;"}).has_value());
}

TEST_CASE("Language codes come from the file name or a folder", "[unit][ai][digest]")
{
    CHECK(TranslationCatalog::languageOf("src/desktop/translations/git_flux_it.ts") == "it");
    CHECK(TranslationCatalog::languageOf("res/values-de/strings.xml") == "de");
    CHECK(TranslationCatalog::languageOf("Base.lproj/it.lproj/Main.strings") == "it");
    CHECK(TranslationCatalog::languageOf("messages_pt_BR.properties") == "pt-BR");
    CHECK(TranslationCatalog::languageOf("zh-Hans.lproj/Localizable.strings") == "zh-Hans");
    CHECK(TranslationCatalog::languageOf("locales/es-419/app.json") == "es-419");
    CHECK(TranslationCatalog::languageOf("src/app/main.cpp").empty());
    CHECK(TranslationCatalog::languageOf("tools/ui_kit.ts").empty()); // "ui" is not a language
}

TEST_CASE("A catalog change is counted without a model", "[unit][ai][digest]")
{
    // Two new entries, one translation finished, one entry only moved
    const std::vector<std::string_view> excerpts{
        "+        <source>Approve this provider</source>\n+        <translation>Approva questo provider</translation>",
        "+        <source>Send &apos;without&apos; confirmation</source>\n+        <translation>Invia senza conferma</translation>",
        "-        <translation type=\"unfinished\"></translation>\n+        <translation>Compatibile OpenAI</translation>",
        "-        <source>Moved</source>\n+        <source>Moved</source>\n+        <translation>Spostato</translation>"};
    const auto info = TranslationCatalog::detect("i18n/app_it.ts", excerpts);
    REQUIRE(info.has_value());
    CHECK(TranslationCatalog::describe("i18n/app_it.ts", *info, excerpts)
          == "i18n/app_it.ts: Qt Linguist translations (it), 2 entries added, 1 changed. New texts: \"Approve this provider\", "
             "\"Send 'without' confirmation\".");

    const std::vector<std::string_view> keys{"-  open: Open\n+  open: Apri\n+  close: Chiudi\n-  quit: Quit"};
    const auto yaml = TranslationCatalog::detect("config/locales/it.yml", keys);
    REQUIRE(yaml.has_value());
    CHECK(TranslationCatalog::describe("config/locales/it.yml", *yaml, keys)
          == "config/locales/it.yml: YAML translations (it), 1 entry added, 1 changed, 1 removed. New texts: \"Chiudi\".");
}

// --- Task 7.8: parts ----------------------------------------------------------------------------------------

namespace
{
    /// A pack of `files`, each with `excerptsPerFile` excerpts of about `linesPerExcerpt` lines; only the first
    /// excerpt of each file selected, the rest omitted.
    EvidencePack bigPack(const std::vector<std::string>& paths, const std::size_t excerptsPerFile, const std::size_t linesPerExcerpt)
    {
        EvidencePack pack;
        pack.budgetTokens = 3072;
        for (std::size_t f = 0; f < paths.size(); ++f)
        {
            ChangedFile file;
            file.path = file.displayPath = paths[f];
            file.added = excerptsPerFile * linesPerExcerpt;
            file.removed = 0;
            pack.files.push_back(file);
            pack.header += std::format("{}\t0\t{}\n", *file.added, paths[f]);
            for (std::size_t e = 0; e < excerptsPerFile; ++e)
            {
                EvidenceExcerpt excerpt;
                excerpt.id = static_cast<std::uint32_t>(e);
                excerpt.fileIndex = f;
                for (std::size_t l = 0; l < linesPerExcerpt; ++l)
                {
                    excerpt.text += std::format("{}+    value_{}_{}_{} = compute_something({}, {});", l ? "\n" : "", f, e, l, e, l);
                }
                (e == 0 ? pack.excerpts : pack.omittedExcerpts).push_back(excerpt);
            }
        }
        return pack;
    }
} // namespace

TEST_CASE("A digest reads every excerpt once, keeps related files together and fits each part", "[unit][ai][digest]")
{
    const auto pack = bigPack({"src/app/policy.cpp", "src/app/store.cpp", "docs/notes.md", "src/app/policy.hpp",
                               "tests/unit/policy_unit_tests.cpp", "src/app/view.qml"},
                              6, 12);
    const auto plan = CommitDigest::plan(pack, 1200);
    REQUIRE(plan.parts.size() >= 3);
    CHECK(CommitDigest::applies(pack, plan));
    CHECK(plan.catalogLines.empty());

    std::size_t excerpts = 0;
    for (const auto& part : plan.parts)
    {
        CHECK(part.estimatedTokens <= 1200);
        CHECK(part.estimatedTokens == TokenEstimator::estimate(part.text));
        for (std::size_t f = 0; f < pack.files.size(); ++f)
        {
            for (std::size_t e = 0; e < 6; ++e)
            {
                if (part.text.find(std::format("value_{}_{}_0 ", f, e)) != std::string::npos) ++excerpts;
            }
        }
    }
    CHECK(excerpts == 6 * 6); // every excerpt, once

    // policy.cpp, policy.hpp and policy_unit_tests.cpp follow one another, before store.cpp
    const auto position = [&plan](const std::string& path)
    {
        std::size_t index = 0;
        for (const auto& part : plan.parts)
        {
            if (const auto at = part.text.find(path + "\n"); at != std::string::npos) return index * 100000 + at;
            ++index;
        }
        return std::string::npos;
    };
    CHECK(position("src/app/policy.cpp") < position("src/app/policy.hpp"));
    CHECK(position("src/app/policy.hpp") < position("tests/unit/policy_unit_tests.cpp"));
    CHECK(position("tests/unit/policy_unit_tests.cpp") < position("src/app/store.cpp"));
}

TEST_CASE("A digest applies only when the pack left out a real share and the parts are few enough", "[unit][ai][digest]")
{
    // Everything fits: nothing omitted
    auto small = bigPack({"src/a.cpp", "src/b.cpp"}, 1, 4);
    CHECK_FALSE(CommitDigest::applies(small, CommitDigest::plan(small)));

    // A little left out: not worth minutes
    auto little = bigPack({"src/a.cpp", "src/b.cpp"}, 2, 3);
    CHECK_FALSE(CommitDigest::applies(little, CommitDigest::plan(little)));

    // Too many parts: one pack as before
    std::vector<std::string> paths;
    for (int i = 0; i < 40; ++i) paths.push_back(std::format("src/file_{}.cpp", i));
    auto huge = bigPack(paths, 10, 20);
    const auto plan = CommitDigest::plan(huge);
    CHECK(plan.parts.size() > CommitDigest::kMaxParts);
    CHECK_FALSE(CommitDigest::applies(huge, plan));

    // A mass change has no excerpts to read
    auto mass = bigPack({"src/a.cpp", "src/b.cpp", "src/c.cpp"}, 8, 30);
    mass.coverage.massChange = true;
    CHECK_FALSE(CommitDigest::applies(mass, CommitDigest::plan(mass)));
}

TEST_CASE("Translations are described by GitFlux in a digest, unless the change is nothing else", "[unit][ai][digest]")
{
    auto pack = bigPack({"src/app/policy.cpp", "src/app/store.cpp", "src/app/view.cpp"}, 6, 12);
    ChangedFile ts;
    ts.path = ts.displayPath = "i18n/app_it.ts";
    ts.added = 2;
    pack.files.push_back(ts);
    EvidenceExcerpt entry;
    entry.fileIndex = 3;
    entry.text = "+        <source>Approve</source>\n+        <translation>Approva</translation>";
    pack.omittedExcerpts.push_back(entry);

    const auto plan = CommitDigest::plan(pack, 1200);
    REQUIRE(plan.catalogLines.size() == 1);
    CHECK(plan.catalogLines[0] == "i18n/app_it.ts: Qt Linguist translations (it), 1 entry added. New texts: \"Approve\".");
    for (const auto& part : plan.parts) CHECK(part.text.find("<source>") == std::string::npos);

    // Only translations: the model reads them, it is what the message is about
    EvidencePack only;
    only.budgetTokens = 3072;
    only.files.push_back(ts);
    entry.fileIndex = 0;
    only.excerpts.push_back(entry);
    const auto onlyPlan = CommitDigest::plan(only);
    CHECK(onlyPlan.catalogLines.empty());
    REQUIRE(onlyPlan.parts.size() == 1);
    CHECK(onlyPlan.parts[0].text.find("<source>Approve</source>") != std::string::npos);
}

TEST_CASE("An excerpt larger than a part is cut to fit, saying so", "[unit][ai][digest]")
{
    auto pack = bigPack({"src/generated_table.cpp"}, 1, 400);
    const auto plan = CommitDigest::plan(pack, 600);
    REQUIRE(plan.parts.size() == 1);
    CHECK(plan.parts[0].estimatedTokens <= 600);
    CHECK(plan.parts[0].text.find("more changed lines not shown]") != std::string::npos);
}

TEST_CASE("Part answers: Latin script, a few lines, nothing about files the part did not read", "[unit][ai][digest]")
{
    const auto grammar = CommitDigest::partGrammar();
    CHECK(grammar.starts_with("root ::= line (\"\\n\" line){0,2}\n"));
    CHECK(grammar.find("char ::= [\\x20-\\x7E\\u00A0-\\u024F\\u2013\\u2014\\u2018\\u2019\\u201C\\u201D\\u2026]") != std::string::npos);

    const auto pack = bigPack({"src/app/policy.cpp", "src/app/store.cpp"}, 2, 3);
    DigestPart part;
    part.files = {0};
    const auto lines = CommitDigest::parsePart("- Adds the approval check to the policy.  \n"
                                               "- Stores the destination in store.cpp.\n"
                                               "not a summary line\n"
                                               "- Mentions policy.cpp, its own file.\n"
                                               "- A fourth line is beyond the limit.",
                                               pack, part);
    CHECK(lines == std::vector<std::string>{"Adds the approval check to the policy.", "Mentions policy.cpp, its own file.",
                                            "A fourth line is beyond the limit."});
}

TEST_CASE("The digest message request holds the inventory, the summaries and the catalogs, no excerpt", "[unit][ai][digest]")
{
    auto pack = bigPack({"src/app/policy.cpp", "src/app/store.cpp"}, 4, 10);
    DigestPlan plan = CommitDigest::plan(pack, 500);
    plan.catalogLines = {"i18n/app_it.ts: Qt Linguist translations (it), 1 entry added."};
    std::vector<std::vector<std::string>> summaries(plan.parts.size());
    summaries[0] = {"Adds the approval check."};
    CommitStyleProfile style;
    const auto prompt = CommitDigest::finalPrompt(pack, plan, summaries, style, "Users asked for it", "en");
    CHECK(prompt.user.find("Users asked for it") != std::string::npos);
    CHECK(prompt.user.find("src/app/store.cpp") != std::string::npos); // inventory
    CHECK(prompt.user.find("Part 1:\n- Adds the approval check.\n") != std::string::npos);
    CHECK(prompt.user.find("Part 2:\n- (no summary)\n") != std::string::npos);
    CHECK(prompt.user.find("Translations (counted by GitFlux, not read):\n- i18n/app_it.ts") != std::string::npos);
    CHECK(prompt.user.find("compute_something") == std::string::npos);
    CHECK(prompt.system.find("Write in English.") != std::string::npos);
    CHECK(prompt.system.find("never file by file") != std::string::npos);
    CHECK(prompt.system.find("inventory") == std::string::npos); // the model wrote "add inventory and summary of changes"
    // The scope hint is the one of every request: without one the model wrote feat(docs) for every commit
    style.sampledCommits = 10;
    style.conventionalCommits = 10;
    style.expectScope = true;
    style.suggestedScope = "settings";
    style.scopeMatchesPaths = true;
    CHECK(CommitDigest::finalPrompt(pack, plan, summaries, style, "", "en").system.find("\"settings\" fits") != std::string::npos);
}

// --- Task 7.8: local generation in parts ----------------------------------------------------------------------

namespace
{
    class ScriptedRunner final : public gf::ai::ports::ILocalEngineRunner
    {
    public:
        std::vector<gf::ai::ports::LocalEngineRun> runs;
        std::size_t stopAfter = 0; // 0: never

        std::expected<LocalEngineEvent, ProviderError> run(const gf::ai::ports::LocalEngineRun& run,
                                                           const gf::ai::ports::LocalEngineProgress&, std::stop_token) override
        {
            runs.push_back(run);
            if (stopAfter && runs.size() >= stopAfter) return std::unexpected(ProviderError{.kind = ProviderError::Kind::Cancelled});
            const bool part = run.request.grammar == CommitDigest::partGrammar();
            return LocalEngineEvent{.kind = LocalEngineEvent::Kind::Done,
                                    .text = part ? std::format("- Summary of part {}.", runs.size()) : "feat(app): add the policy\n\nAll of it.",
                                    .code = "stop"};
        }
    };

    struct Files
    {
        std::filesystem::path dir = std::filesystem::temp_directory_path() / "gf_digest_test";
        Files()
        {
            std::filesystem::remove_all(dir);
            std::filesystem::create_directories(dir);
            std::ofstream(dir / "gf_llm_worker") << "worker";
            std::ofstream(dir / "model.gguf") << "weights";
        }
        ~Files()
        {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    };
} // namespace

TEST_CASE("Local generation reads a large change in parts, one after the other, then writes the message", "[unit][ai][digest]")
{
    const Files files;
    LocalGenerationInput input;
    input.preferences.enabled = true;
    input.repositoryId = "repo";
    input.pack = bigPack({"src/app/policy.cpp", "src/app/store.cpp", "src/app/view.cpp", "src/app/model.cpp"}, 8, 20);
    input.worker = files.dir / "gf_llm_worker";
    input.modelPath = files.dir / "model.gguf";
    input.model = LocalEngineCatalog::recommendedModel();
    input.digestCache = std::make_shared<DigestCache>();
    const std::size_t parts = LocalCommitGenerator::digestParts(input);
    REQUIRE(parts >= 2);

    ScriptedRunner runner;
    const LocalCommitGenerator generator(runner);
    std::vector<std::pair<std::size_t, std::size_t>> seen;
    const auto proposal = generator.generate(input, {}, {}, [&seen](std::size_t part, std::size_t total) { seen.emplace_back(part, total); });
    REQUIRE(proposal.has_value());
    CHECK(proposal->subject == "feat(app): add the policy");
    REQUIRE(runner.runs.size() == parts + 1);
    for (std::size_t i = 0; i < parts; ++i)
    {
        const auto& request = runner.runs[i].request;
        CHECK(request.grammar == CommitDigest::partGrammar());
        CHECK(request.temperature == 0.0);
        CHECK(request.maxTokens == CommitDigest::kPartAnswerTokens);
        CHECK(request.user.find(std::format("Part {} of {}", i + 1, parts)) != std::string::npos);
        CHECK(LocalEngineProtocol::decodeRequest(LocalEngineProtocol::encodeRequest(request)).has_value());
    }
    const auto& last = runner.runs.back().request;
    CHECK(last.grammar == CommitDigest::messageGrammar(input.style));
    CHECK(last.grammar.find("[^\\n]") == std::string::npos);
    CHECK(last.grammar.find("char ::= [\\x20-\\x7E\\u00A0-\\u024F\\u2013\\u2014\\u2018\\u2019\\u201C\\u201D\\u2026]\n") != std::string::npos);
    CHECK(last.grammar.find("subject ::= char{3,72}") != std::string::npos);
    CHECK(last.contextLimit == input.model.contextTokens + 1024);
    CHECK(last.user.find("- Summary of part 1.") != std::string::npos);
    REQUIRE(seen.size() == parts + 1);
    CHECK(seen.front() == std::pair<std::size_t, std::size_t>{0, parts});
    CHECK(seen.back() == std::pair<std::size_t, std::size_t>{parts, parts});

    // Again: the parts come from the cache, only the message runs
    runner.runs.clear();
    REQUIRE(generator.generate(input).has_value());
    CHECK(runner.runs.size() == 1);
    // Another note reads the parts again
    input.note = "Why";
    runner.runs.clear();
    REQUIRE(generator.generate(input).has_value());
    CHECK(runner.runs.size() == parts + 1);

    // A cancelled part stops the digest: no message request
    ScriptedRunner cancelled;
    cancelled.stopAfter = 2;
    input.note = "Another";
    const LocalCommitGenerator stopped(cancelled);
    CHECK(stopped.generate(input).error().kind == ProviderError::Kind::Cancelled);
    CHECK(cancelled.runs.size() == 2);

    // The quick action reads the selected pack with a single message request.
    runner.runs.clear();
    seen.clear();
    input.summarizeInParts = false;
    CHECK(LocalCommitGenerator::digestParts(input) == 0);
    REQUIRE(generator.generate(input, {}, {}, [&seen](std::size_t part, std::size_t total) { seen.emplace_back(part, total); }).has_value());
    REQUIRE(runner.runs.size() == 1);
    CHECK(runner.runs[0].request.user.contains(input.pack.render()));
    CHECK(seen.empty());

    // Other tasks are never digested
    input.summarizeInParts = true;
    input.task = AiTask::DraftReview;
    CHECK(LocalCommitGenerator::digestParts(input) == 0);
}

TEST_CASE("The prompt names a scope only when it was used on the change's own files or folders", "[unit][ai][digest]")
{
    EvidencePack pack;
    CommitStyleProfile style;
    style.sampledCommits = 10;
    style.conventionalCommits = 10;
    style.expectScope = true;
    style.suggestedScope = "history-rewrite";
    // The recent habit, voted only through the top-level folder: every message got it in the digest measure
    CHECK(CommitPromptBuilder::build(pack, style, "", "en").system.find("history-rewrite") == std::string::npos);
    CHECK(CommitPromptBuilder::build(pack, style, "", "en").system.find("one short word for the area") != std::string::npos);
    style.scopeMatchesPaths = true;
    CHECK(CommitPromptBuilder::build(pack, style, "", "en").system.find("\"history-rewrite\" fits the changed paths best") != std::string::npos);
}

TEST_CASE("The message from the summaries: lines cut by the grammar are joined and wrapped at 72", "[unit][ai][digest]")
{
    using gf::ai::bl::CommitDigest;
    // The grammar ended the first line at 120 characters, inside a word
    const std::string line1 = "Adds a context menu editor in Settings, allowing users to hide and reorder actions, separators, submenus, and Im";
    const std::string padded = line1 + std::string(120 - line1.size(), 'a');
    const std::string text = "feat(ui): add a context menu editor\n\n" + padded + "\nplements storage.\n- Tests check the layout.";
    const std::string out = CommitDigest::reflowBody(text, 120);
    INFO(out);
    CHECK(out.starts_with("feat(ui): add a context menu editor\n\n"));
    CHECK(out.find("aaaaplements storage.") != std::string::npos); // joined without a space: one word
    CHECK(out.ends_with("\n- Tests check the layout."));
    for (std::size_t start = 0; start < out.size();)
    {
        const std::size_t end = std::min(out.find('\n', start), out.size());
        const std::string_view line(out.data() + start, end - start);
        CHECK((line.size() <= 72 || line.find(' ') == std::string_view::npos));
        start = end + 1;
    }

    // The lines of a paragraph are one text (task 7.9: the 8B wraps near 80 columns and left "This includes" alone);
    // items keep their own lines, wrapped under their text
    const std::string items = "fix: x\n\nShort line.\nNext sentence.\n- " + std::string(70, 'b') + " tail";
    const std::string flowed = CommitDigest::reflowBody(items, 120);
    CHECK(flowed == "fix: x\n\nShort line. Next sentence.\n- " + std::string(70, 'b') + "\n  tail");
    CHECK(CommitDigest::reflowBody("feat: x\n\nUpdate the version in the catalog. This includes\nnew URLs, sizes and hashes.\n\nAlso docs.", 600)
          == "feat: x\n\nUpdate the version in the catalog. This includes new URLs, sizes and\nhashes.\n\nAlso docs.");
    // No body: unchanged
    CHECK(CommitDigest::reflowBody("fix: only a subject", 120) == "fix: only a subject");
}
