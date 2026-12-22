#include "support/viewmodel_test_prelude.hpp"

#include "desktop/services/author_avatar_helper.hpp"
#include "desktop/services/remote_avatar_source.hpp"

#include <QUrlQuery>

using gf::desktop::AuthorAvatarHelper;
using gf::desktop::services::AvatarProvider;
using gf::desktop::services::avatarLookupRequest;
using gf::desktop::services::avatarSourceForRemote;
using gf::desktop::services::avatarUrlFromLookupReply;
using gf::desktop::services::RemoteAvatarSource;

namespace
{
    gf::core::git::bo::GitProviderProfile profileFor(const gf::core::git::bo::GitProviderType type,
                                                     std::string host, std::string apiUrl = {})
    {
        gf::core::git::bo::GitProviderProfile p;
        p.providerType = type;
        p.host = std::move(host);
        p.customApiUrl = std::move(apiUrl);
        return p;
    }
} // namespace

TEST_CASE("Remote avatar source recognizes the server of a remote", "[viewmodel][avatar]")
{
    using T = gf::core::git::bo::GitProviderType;

    SECTION("well-known hosts need no profile")
    {
        const auto gh = avatarSourceForRemote(QStringLiteral("git@github.com:Octo/Hello-World.git"), nullptr);
        CHECK(gh.provider == AvatarProvider::GitHub);
        CHECK(gh.host == "github.com");
        CHECK(gh.apiBase == "https://api.github.com");
        CHECK(gh.owner == "Octo");
        CHECK(gh.repo == "Hello-World");

        const auto gl = avatarSourceForRemote(QStringLiteral("https://gitlab.com/group/sub/project.git"), nullptr);
        CHECK(gl.provider == AvatarProvider::GitLab);
        CHECK(gl.apiBase == "https://gitlab.com/api/v4");
        CHECK(gl.owner == "group/sub");
        CHECK(gl.repo == "project");

        const auto bb = avatarSourceForRemote(QStringLiteral("git@bitbucket.org:team/repo.git"), nullptr);
        CHECK(bb.provider == AvatarProvider::Bitbucket);
        CHECK(bb.apiBase == "https://api.bitbucket.org/2.0");
    }

    SECTION("an unknown host without a profile is not looked up")
    {
        const auto s = avatarSourceForRemote(QStringLiteral("ssh://git@git.example.dev/me/repo.git"), nullptr);
        CHECK_FALSE(s.isValid());
        CHECK(s.host == "git.example.dev");
    }

    SECTION("a Custom profile is a Gitea/Forgejo server")
    {
        const auto profile = profileFor(T::Custom, "git.example.dev");
        const auto ssh = avatarSourceForRemote(QStringLiteral("ssh://git@git.example.dev:2222/me/repo.git"), &profile);
        CHECK(ssh.provider == AvatarProvider::Gitea);
        CHECK(ssh.apiBase == "https://git.example.dev/api/v1");
        CHECK(ssh.owner == "me");
        CHECK(ssh.repo == "repo");

        const auto https = avatarSourceForRemote(QStringLiteral("http://git.example.dev:3000/me/repo"), &profile);
        CHECK(https.apiBase == "http://git.example.dev:3000/api/v1");

        const auto custom = profileFor(T::Custom, "git.example.dev", "https://code.example.dev/");
        CHECK(avatarSourceForRemote(QStringLiteral("git@git.example.dev:me/repo.git"), &custom).apiBase ==
            "https://code.example.dev/api/v1");
    }

    SECTION("an SSH alias resolves to the profile's host")
    {
        auto profile = profileFor(T::Custom, "git.example.dev");
        profile.sshHostAlias = "mygitea";
        const auto s = avatarSourceForRemote(QStringLiteral("mygitea:me/repo.git"), &profile);
        CHECK(s.host == "git.example.dev");
        CHECK(s.provider == AvatarProvider::Gitea);
    }

    SECTION("self-hosted GitHub Enterprise and GitLab")
    {
        const auto ghe = profileFor(T::GitHub, "ghe.example.com");
        CHECK(avatarSourceForRemote(QStringLiteral("git@ghe.example.com:o/r.git"), &ghe).apiBase ==
            "https://ghe.example.com/api/v3");
        const auto gl = profileFor(T::GitLab, "gitlab.example.com");
        CHECK(avatarSourceForRemote(QStringLiteral("git@gitlab.example.com:o/r.git"), &gl).apiBase ==
            "https://gitlab.example.com/api/v4");
    }
}

TEST_CASE("Remote avatar lookup requests and replies", "[viewmodel][avatar]")
{
    const QString sha = QStringLiteral("0123456789abcdef0123456789abcdef01234567");

    SECTION("GitHub lists the commit and reads the linked account")
    {
        auto s = avatarSourceForRemote(QStringLiteral("git@github.com:o/r.git"), nullptr);
        s.token = QStringLiteral("tok");
        const auto req = avatarLookupRequest(s, sha, QStringLiteral("a@b.c"), false);
        REQUIRE(req);
        CHECK(req->url().path() == "/repos/o/r/commits");
        CHECK(QUrlQuery(req->url()).queryItemValue(QStringLiteral("sha")) == sha);
        CHECK(req->rawHeader("Authorization") == "Bearer tok");

        const QByteArray body =
            R"([{"author":{"avatar_url":"https://avatars.githubusercontent.com/u/1?v=4"},"committer":null}])";
        CHECK(avatarUrlFromLookupReply(AvatarProvider::GitHub, body, false) ==
            "https://avatars.githubusercontent.com/u/1?v=4&s=64");
        CHECK(avatarUrlFromLookupReply(AvatarProvider::GitHub, body, true).isEmpty());
    }

    SECTION("Gitea reads the commit's author")
    {
        const auto profile = profileFor(gf::core::git::bo::GitProviderType::Custom, "git.example.dev");
        auto s = avatarSourceForRemote(QStringLiteral("git@git.example.dev:me/repo.git"), &profile);
        s.token = QStringLiteral("tok");
        const auto req = avatarLookupRequest(s, sha, QStringLiteral("a@b.c"), false);
        REQUIRE(req);
        CHECK(req->url().path() == QStringLiteral("/api/v1/repos/me/repo/git/commits/%1").arg(sha));
        CHECK(req->rawHeader("Authorization") == "token tok");
        CHECK(avatarUrlFromLookupReply(AvatarProvider::Gitea,
                                       R"({"author":{"avatar_url":"https://git.example.dev/avatars/abc"}})", false) ==
            "https://git.example.dev/avatars/abc");
        CHECK(avatarUrlFromLookupReply(AvatarProvider::Gitea, R"({"author":null})", false).isEmpty());
    }

    SECTION("GitLab looks the e-mail up and ignores Gravatar answers")
    {
        const auto s = avatarSourceForRemote(QStringLiteral("git@gitlab.com:o/r.git"), nullptr);
        const auto req = avatarLookupRequest(s, sha, QStringLiteral("a+x@b.c"), false);
        REQUIRE(req);
        CHECK(req->url().path() == "/api/v4/avatar");
        CHECK(req->url().toString(QUrl::FullyEncoded).contains(QStringLiteral("email=a%2Bx%40b.c")));
        CHECK(avatarUrlFromLookupReply(AvatarProvider::GitLab,
                                       R"({"avatar_url":"https://gitlab.com/uploads/user/avatar/1/a.png"})", false) ==
            "https://gitlab.com/uploads/user/avatar/1/a.png");
        CHECK(avatarUrlFromLookupReply(AvatarProvider::GitLab,
                                       R"({"avatar_url":"https://secure.gravatar.com/avatar/x"})", false).isEmpty());
    }

    SECTION("Bitbucket reads the author's account, never the committer")
    {
        const auto s = avatarSourceForRemote(QStringLiteral("git@bitbucket.org:team/repo.git"), nullptr);
        REQUIRE(avatarLookupRequest(s, sha, QStringLiteral("a@b.c"), false));
        CHECK_FALSE(avatarLookupRequest(s, sha, QStringLiteral("a@b.c"), true));
        CHECK(avatarUrlFromLookupReply(
                  AvatarProvider::Bitbucket,
                  R"({"author":{"user":{"links":{"avatar":{"href":"https://bitbucket.org/a.png"}}}}})", false) ==
            "https://bitbucket.org/a.png");
    }

    SECTION("only http(s) avatar URLs are accepted")
    {
        CHECK(avatarUrlFromLookupReply(AvatarProvider::Gitea, R"({"author":{"avatar_url":"file:///etc/passwd"}})",
                                       false).isEmpty());
    }
}

TEST_CASE("Commit avatars follow the server of the remote", "[viewmodel][avatar]")
{
    ensureQtApp();
    CommitHistoryListModel model;
    model.setCommits({
        gf::git::bo::GitCommitLogItem{
            .sha = "24b15a77bd443e57d0442722d32b37afac24c01c",
            .shortSha = "24b15a7",
            .parents = {"parent1"},
            .authorName = "octocat",
            .authorEmail = "remote-avatar-test@example.invalid",
            .committerName = "octocat",
            .committerEmail = "remote-avatar-test@example.invalid",
            .subject = "subject",
        }
    });
    model.setOnlineAvatarLookup(true);
    const auto idx = model.index(0);

    // A self-hosted server: no GitHub guesses and no Gravatar, only what that server answers
    const auto profile = profileFor(gf::core::git::bo::GitProviderType::Custom, "git.example.invalid");
    model.setAvatarSource(avatarSourceForRemote(QStringLiteral("git@git.example.invalid:me/repo.git"), &profile));
    CHECK(AuthorAvatarHelper::avatarHost() == "git.example.invalid");
    CHECK(model.data(idx, CommitHistoryListModel::AuthorAvatarUrlRole).toString().isEmpty());
    CHECK(model.data(idx, CommitHistoryListModel::CommitterAvatarUrlRole).toString().isEmpty());

    // GitHub remote: the GitHub heuristics stay
    model.setAvatarSource(avatarSourceForRemote(QStringLiteral("git@github.com:o/r.git"), nullptr));
    CHECK(model.data(idx, CommitHistoryListModel::AuthorAvatarUrlRole).toString() ==
        "https://github.com/octocat.png?size=64");

    // No remote: back to the previous behaviour
    model.setAvatarSource({});
    CHECK(AuthorAvatarHelper::avatarHost().isEmpty());
    CHECK(model.data(idx, CommitHistoryListModel::AuthorAvatarUrlRole).toString() ==
        "https://github.com/octocat.png?size=64");
}
