#include <catch2/catch_test_macros.hpp>

#include "core/modules/terminal/bl/terminal_history_policy.hpp"
#include "core/modules/terminal/bo/terminal_history_models.hpp"

#include <string>

using gf::terminal::bl::HistoryDecision;
using gf::terminal::bl::TerminalHistoryPolicy;

TEST_CASE("TerminalHistoryPolicy skips blank lines and lines starting with a space", "[terminal][history]")
{
    CHECK(TerminalHistoryPolicy::decide("") == HistoryDecision::Skip);
    CHECK(TerminalHistoryPolicy::decide("   ") == HistoryDecision::Skip);
    CHECK(TerminalHistoryPolicy::decide(" git status") == HistoryDecision::Skip);
    CHECK(TerminalHistoryPolicy::decide("\tgit status") == HistoryDecision::Skip);
    CHECK(TerminalHistoryPolicy::decide("git status") == HistoryDecision::Persist);
    CHECK(TerminalHistoryPolicy::decide("git status  ") == HistoryDecision::Persist);
}

TEST_CASE("TerminalHistoryPolicy keeps overly long lines in memory only", "[terminal][history]")
{
    const std::string atLimit(gf::terminal::bo::kMaxPersistedCommandBytes, 'a');
    CHECK(TerminalHistoryPolicy::decide(atLimit) == HistoryDecision::Persist);
    CHECK(TerminalHistoryPolicy::decide(atLimit + "a") == HistoryDecision::MemoryOnly);
}

TEST_CASE("TerminalHistoryPolicy scans long lines in linear time on every standard library", "[terminal][history]")
{
    // MSVC's std::regex threw error_complexity on lines like these when the URL check was a regex
    const std::size_t size = gf::terminal::bo::kMaxPersistedCommandBytes;
    CHECK(TerminalHistoryPolicy::decide(std::string(size, 'a')) == HistoryDecision::Persist);
    std::string schemes;
    while (schemes.size() + 8 <= size) schemes += "ab+c.d://";
    CHECK(TerminalHistoryPolicy::decide(schemes) == HistoryDecision::Persist);
    CHECK(TerminalHistoryPolicy::decide(std::string(size - 40, 'x') + " https://me:pw@example.com/r.git") ==
          HistoryDecision::MemoryOnly);
}

TEST_CASE("TerminalHistoryPolicy finds a password only in the user:password@ part of a URL", "[terminal][history]")
{
    CHECK(TerminalHistoryPolicy::containsLikelySecret("git clone https://user:s3cret@github.com/o/r.git"));
    CHECK(TerminalHistoryPolicy::containsLikelySecret("git+ssh://deploy:pw@host/x"));
    CHECK(TerminalHistoryPolicy::containsLikelySecret("x1http://u:p@h"));
    CHECK_FALSE(TerminalHistoryPolicy::containsLikelySecret("git clone ssh://git@github.com/o/r.git"));
    CHECK_FALSE(TerminalHistoryPolicy::containsLikelySecret("git clone https://github.com/o/r.git"));
    CHECK_FALSE(TerminalHistoryPolicy::containsLikelySecret("curl https://host:8080/path"));
    CHECK_FALSE(TerminalHistoryPolicy::containsLikelySecret("echo ://user:pw@host"));
    CHECK_FALSE(TerminalHistoryPolicy::containsLikelySecret("open https://user:@host"));
}

TEST_CASE("TerminalHistoryPolicy keeps likely secrets in memory only", "[terminal][history]")
{
    const char* secrets[] = {
        "git clone https://user:s3cret@github.com/o/r.git",
        "git remote set-url origin https://x-access-token:abc123@github.com/o/r",
        "export GH_TOKEN=ghp_abcdefghijklmnopqrstuvwxyz012345",
        "gh auth login --with-token github_pat_11ABCDEFG0123456789_abcdefghijklmnop",
        "curl -H 'PRIVATE-TOKEN: glpat-abcdefghijklmnopqrst'",
        "aws configure set aws_access_key_id AKIAIOSFODNN7EXAMPLE",
        "curl -d token=xoxb-123456789012-abcdefghijkl",
        "export OPENAI_API_KEY=sk-abcdefghijklmnopqrstuvwxyz",
        "echo '-----BEGIN OPENSSH PRIVATE KEY-----' > key",
    };
    for (const char* line : secrets)
    {
        INFO(line);
        CHECK(TerminalHistoryPolicy::decide(line) == HistoryDecision::MemoryOnly);
    }
}

TEST_CASE("TerminalHistoryPolicy does not flag ordinary git commands", "[terminal][history]")
{
    const char* ordinary[] = {
        "git push origin main",
        "git remote add origin git@github.com:owner/repo.git",
        "git clone ssh://git@github.com:22/owner/repo.git",
        "git clone https://github.com/owner/repo.git",
        "git checkout -b task-sk-12",
        "git log --format='%H %s' -n 20",
        "npm run build -- --mode=production",
    };
    for (const char* line : ordinary)
    {
        INFO(line);
        CHECK(TerminalHistoryPolicy::decide(line) == HistoryDecision::Persist);
    }
}
