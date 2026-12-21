#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/qt_local_engine_runner.hpp"
#include "support/qt_test_app.hpp"

#include <filesystem>
#include <fstream>
#include <thread>

// Task 7.5c: QtLocalEngineRunner against fake workers (shell scripts speaking the protocol) and, with
// GF_LLM_TEST_WORKER and GF_LLM_TEST_MODEL, against the real gf_llm_worker.

using gf::ai::bo::LocalEngineEvent;
using gf::ai::bo::LocalEngineRequest;
using gf::ai::bo::ProviderError;
using gf::desktop::services::QtLocalEngineRunner;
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

    LocalEngineRequest request(const std::string& model = "/m.gguf")
    {
        LocalEngineRequest r;
        r.modelPath = model;
        r.system = "Write a commit message.";
        r.user = "<changes>+ return 42;</changes>";
        return r;
    }
} // namespace

#ifndef _WIN32
namespace
{
    fs::path fakeWorker(const fs::path& dir, const std::string& body)
    {
        const fs::path script = dir / "gf_llm_worker";
        std::ofstream(script) << "#!/bin/sh\n" << body;
        fs::permissions(script, fs::perms::owner_all);
        return script;
    }
} // namespace

TEST_CASE("The runner feeds stdin and reads the events of a worker", "[desktop][ai][local]")
{
    gf::tests::ensureQtApp();
    TempDir dir{"gf_local_runner_test"};
    QtLocalEngineRunner runner;
    std::vector<LocalEngineEvent> progress;
    const auto onProgress = [&](const LocalEngineEvent& event) { progress.push_back(event); };

    SECTION("done: the request arrived whole on stdin, the environment is almost empty, the folder is the worker's")
    {
        const auto worker = fakeWorker(dir.path, R"(cat > "$(dirname "$0")/stdin.json"
env > "$(dirname "$0")/env.txt"
pwd > "$(dirname "$0")/pwd.txt"
echo "noise on stderr" >&2
echo '{"event":"loaded","prompt_tokens":10,"context_tokens":266,"load_ms":5}'
echo '{"event":"progress","processed":10,"prompt_tokens":10}'
echo '{"event":"done","text":"fix(app): answer 42","finish":"stop","prompt_tokens":10,"completion_tokens":6}'
)");
        const auto done = runner.run({.worker = worker, .request = request()}, onProgress, {});
        REQUIRE(done.has_value());
        CHECK(done->text == "fix(app): answer 42");
        CHECK(done->code == "stop");
        REQUIRE(progress.size() == 2);
        CHECK(progress[0].kind == LocalEngineEvent::Kind::Loaded);
        CHECK(progress[1].processed == 10);

        std::ifstream in(dir.path / "stdin.json");
        const std::string sent((std::istreambuf_iterator<char>(in)), {});
        const auto decoded = gf::ai::bl::LocalEngineProtocol::decodeRequest(sent);
        REQUIRE(decoded.has_value());
        CHECK(decoded->user == request().user);
        std::ifstream env(dir.path / "env.txt");
        const std::string environment((std::istreambuf_iterator<char>(env)), {});
        CHECK(environment.find("HOME=") == std::string::npos);
        CHECK(environment.find("GF_") == std::string::npos);
        std::ifstream pwd(dir.path / "pwd.txt");
        std::string folder;
        std::getline(pwd, folder);
        CHECK(fs::equivalent(folder, dir.path));
    }
    SECTION("a worker error becomes a provider error")
    {
        const auto worker = fakeWorker(dir.path, R"(cat >/dev/null
echo '{"event":"error","code":"too_long","message":"The prompt and the answer do not fit in the context."}'
exit 1
)");
        const auto failed = runner.run({.worker = worker, .request = request()}, onProgress, {});
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == ProviderError::Kind::BadRequest);
        CHECK(failed.error().detail == "context");
    }
    SECTION("a crash before the last event")
    {
        const auto worker = fakeWorker(dir.path, "cat >/dev/null\necho '{\"event\":\"loaded\",\"prompt_tokens\":1}'\nkill -SEGV $$\n");
        const auto failed = runner.run({.worker = worker, .request = request()}, onProgress, {});
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == ProviderError::Kind::ServerError);
    }
    SECTION("a line that is not an event")
    {
        const auto worker = fakeWorker(dir.path, "cat >/dev/null\necho 'llama_model_load: loading'\nsleep 30\n");
        const auto failed = runner.run({.worker = worker, .request = request()}, onProgress, {});
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == ProviderError::Kind::MalformedResponse);
    }
    SECTION("timeout and cancellation end the process")
    {
        const auto worker = fakeWorker(dir.path, "cat >/dev/null\necho $$ > \"$(dirname \"$0\")/pid\"\nexec sleep 30\n");
        const auto timedOut = runner.run({.worker = worker, .request = request(), .timeout = std::chrono::milliseconds(300)},
                                         onProgress, {});
        REQUIRE_FALSE(timedOut.has_value());
        CHECK(timedOut.error().kind == ProviderError::Kind::Timeout);

        std::stop_source stop;
        std::jthread canceller([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            stop.request_stop();
        });
        const auto start = std::chrono::steady_clock::now();
        const auto cancelled = runner.run({.worker = worker, .request = request()}, onProgress, stop.get_token());
        REQUIRE_FALSE(cancelled.has_value());
        CHECK(cancelled.error().kind == ProviderError::Kind::Cancelled);
        CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(10));
        std::ifstream pid(dir.path / "pid");
        int value = 0;
        pid >> value;
        REQUIRE(value > 0);
        CHECK_FALSE(fs::exists("/proc/" + std::to_string(value)));
    }
    SECTION("a missing worker")
    {
        const auto failed = runner.run({.worker = dir.path / "missing", .request = request()}, onProgress, {});
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().kind == ProviderError::Kind::NotConfigured);
    }
}
#endif

TEST_CASE("The runner drives the real worker", "[desktop][ai][local][model]")
{
    const auto worker = gf::core::getEnvVar("GF_LLM_TEST_WORKER");
    const auto model = gf::core::getEnvVar("GF_LLM_TEST_MODEL");
    if (!worker || worker->empty() || !model || model->empty())
    {
        SKIP("set GF_LLM_TEST_WORKER and GF_LLM_TEST_MODEL to run gf_llm_worker");
    }
    gf::tests::ensureQtApp();
    QtLocalEngineRunner runner;
    auto r = request(*model);
    r.grammar = "root ::= \"fix(app): \" [a-z ]{3,40}\n";
    r.maxTokens = 32;
    r.temperature = 0;
    std::size_t events = 0;
    const auto done = runner.run({.worker = gf::core::utf8ToPath(*worker), .request = r},
                                 [&](const LocalEngineEvent&) { ++events; }, {});
    REQUIRE(done.has_value());
    CHECK(done->text.starts_with("fix(app): "));
    CHECK(events >= 2);
}
