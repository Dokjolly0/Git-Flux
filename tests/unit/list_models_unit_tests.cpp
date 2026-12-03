#include "support/viewmodel_test_prelude.hpp"

TEST_CASE (
"RepositoryListModel exposes and updates repository data"
,
"[desktop][mvvm]"
)
 {
    ensureQtApp();
    RepositoryListModel model;
    REQUIRE(model.rowCount() == 0);

    Repository r1{
        .id = RepositoryId{"repo_1"},
        .displayName = "Project Alpha",
        .localPath = std::filesystem::path("/work/alpha"),
        .pathStatus = RepositoryPathStatus::Valid,
        .registeredAtUnixEpochMs = 1000,
        .lastAccessedAtUnixEpochMs = 2000
    };

    Repository r2{
        .id = RepositoryId{"repo_2"},
        .displayName = "Project Beta",
        .localPath = std::filesystem::path("/work/beta"),
        .pathStatus = RepositoryPathStatus::Missing,
        .registeredAtUnixEpochMs = 1000,
        .lastAccessedAtUnixEpochMs = 2000
    };

    model.setRepositories({r1, r2});
    REQUIRE(model.rowCount() == 2);

    const auto idx0 = model.index(0);
    CHECK(model.data(idx0, RepositoryListModel::IdRole).toString() == "repo_1");
    CHECK(model.data(idx0, RepositoryListModel::DisplayNameRole).toString() == "Project Alpha");
    CHECK(model.data(idx0, RepositoryListModel::LocalPathRole).toString() == "/work/alpha");
    CHECK(model.data(idx0, RepositoryListModel::StatusRole).toString() == "valid");
    CHECK(model.data(idx0, RepositoryListModel::IsMissingRole).toBool() == false);

    const auto idx1 = model.index(1);
    CHECK(model.data(idx1, RepositoryListModel::IdRole).toString() == "repo_2");
    CHECK(model.data(idx1, RepositoryListModel::IsMissingRole).toBool() == true);
    CHECK(model.data(idx1, RepositoryListModel::StatusRole).toString() == "missing");

    // Dynamic update
    QSignalSpy spy(&model, &QAbstractListModel::dataChanged);
    model.updateStatus("repo_2", "valid", false);
    CHECK(spy.count() == 1);
    CHECK(model.data(idx1, RepositoryListModel::IsMissingRole).toBool() == false);
    CHECK(model.data(idx1, RepositoryListModel::StatusRole).toString() == "valid");
}

TEST_CASE (
"GroupListModel exposes group items and repository associations"
,
"[desktop][mvvm]"
)
 {
    ensureQtApp();
    GroupListModel model;
    REQUIRE(model.rowCount() == 0);

    Group g1{
        .id = GroupId{"grp_backend"},
        .name = "Backend Services",
        .repositoryIds = {RepositoryId{"repo_api"}, RepositoryId{"repo_auth"}}
    };

    model.setGroups({g1});
    REQUIRE(model.rowCount() == 1);

    const auto idx = model.index(0);
    CHECK(model.data(idx, GroupListModel::IdRole).toString() == "grp_backend");
    CHECK(model.data(idx, GroupListModel::NameRole).toString() == "Backend Services");
    CHECK(model.data(idx, GroupListModel::RepositoryCountRole).toInt() == 2);
    CHECK(model.data(idx, GroupListModel::RepositoryIdsRole).toStringList().size() == 2);

    const auto item = model.findById("grp_backend");
    REQUIRE(item.has_value());
    CHECK(item->name == "Backend Services");
}

TEST_CASE (
"WorkspaceListModel exposes composition summaries and metadata"
,
"[desktop][mvvm]"
)
 {
    TestContext ctx;
    auto repoA = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoAPath, .displayName = std::nullopt});
    auto repoB = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoBPath, .displayName = std::nullopt});
    auto grp = *ctx.groupService->createGroup("Core Group", {repoA.id});

    auto ws = *ctx.workspaceService->createWorkspace("Production Workspace", {grp.id}, {repoB.id});

    WorkspaceListModel model;
    model.setWorkspaces({ws}, *ctx.workspaceService);
    REQUIRE(model.rowCount() == 1);

    const auto idx = model.index(0);
    CHECK(model.data(idx, WorkspaceListModel::NameRole).toString().toStdString() == "Production Workspace");
    CHECK(model.data(idx, WorkspaceListModel::GroupCountRole).toInt() == 1);
    CHECK(model.data(idx, WorkspaceListModel::DirectRepoCountRole).toInt() == 1);
    CHECK(model.data(idx, WorkspaceListModel::TotalRepoCountRole).toInt() == 2);
    CHECK(model.data(idx, WorkspaceListModel::SummaryRole).toString().contains("1 gruppo"));
    CHECK(model.data(idx, WorkspaceListModel::SummaryRole).toString().contains("1 repo"));
}

TEST_CASE (
"DiffLineListModel MVVM model"
,
"[viewmodel][models]"
)
 {
    ensureQtApp();

    SECTION("DiffLineListModel exposes prepared rows with line numbers") {
        DiffLineListModel diffModel;
        CHECK(diffModel.rowCount() == 0);

        std::vector<gf::git::bo::DiffLine> lines = {
            gf::git::bo::DiffLine{
                .kind = gf::git::bo::DiffLineKind::Header,
                .oldLineNumber = std::nullopt,
                .newLineNumber = std::nullopt,
                .content = "@@ -1,2 +1,3 @@"
            },
            gf::git::bo::DiffLine{
                .kind = gf::git::bo::DiffLineKind::Context,
                .oldLineNumber = 1,
                .newLineNumber = 1,
                .content = "line 1"
            },
            gf::git::bo::DiffLine{
                .kind = gf::git::bo::DiffLineKind::Addition,
                .oldLineNumber = std::nullopt,
                .newLineNumber = 2,
                .content = "line 2 added"
            }
        };
        diffModel.setRows(std::move(lines));
        // 1 hunk header + 2 lines = 3
        REQUIRE(diffModel.rowCount() == 3);

        QModelIndex hIdx = diffModel.index(0, 0);
        CHECK(diffModel.data(hIdx, DiffLineListModel::LineKindRole).toString().toStdString() == "header");

        QModelIndex lIdx = diffModel.index(2, 0);
        CHECK(diffModel.data(lIdx, DiffLineListModel::LineKindRole).toString().toStdString() == "addition");
        CHECK(diffModel.data(lIdx, DiffLineListModel::NewLineNumberRole).toString().toStdString() == "2");
        CHECK(diffModel.data(lIdx, DiffLineListModel::OldLineNumberRole).toString().isEmpty());

        diffModel.clear();
        CHECK(diffModel.rowCount() == 0);
    }
}

TEST_CASE (
"RemoteRepoListModel: Real-Time Filtering and Protocol Switching"
,
"[desktop][viewmodels][remote_repo]"
)
 {
    using namespace gf::desktop::viewmodels;

    RemoteRepoListModel model;
    CHECK(model.rowCount() == 0);
    CHECK(model.totalCount() == 0);
    CHECK(model.filteredCount() == 0);

    std::vector<gf::core::git::bo::RemoteRepositoryItem> items = {
        {
            .name = "Git-Flux",
            .fullName = "Dokjolly0/Git-Flux",
            .description = "Modern local-first desktop Git client",
            .isPrivate = false,
            .defaultBranch = "main",
            .httpsUrl = "https://github.com/Dokjolly0/Git-Flux.git",
            .sshUrl = "git@github.com:Dokjolly0/Git-Flux.git",
            .updatedAt = "2026-11-08",
            .starsCount = 42,
            .forksCount = 5
        },
        {
            .name = "agentic-seek",
            .fullName = "Dokjolly0/agentic-seek",
            .description = "Autonomous AI agent search system",
            .isPrivate = true,
            .defaultBranch = "develop",
            .httpsUrl = "https://github.com/Dokjolly0/agentic-seek.git",
            .sshUrl = "git@github.com:Dokjolly0/agentic-seek.git",
            .updatedAt = "2026-11-07",
            .starsCount = 10,
            .forksCount = 1
        },
        {
            .name = "angular-library",
            .fullName = "Dokjolly0/angular-library",
            .description = "Reusable enterprise UI components",
            .isPrivate = false,
            .defaultBranch = "master",
            .httpsUrl = "https://github.com/Dokjolly0/angular-library.git",
            .sshUrl = "git@github.com:Dokjolly0/angular-library.git",
            .updatedAt = "2026-10-20",
            .starsCount = 3,
            .forksCount = 0
        }
    };

    model.setRepositories(items);
    CHECK(model.rowCount() == 3);
    CHECK(model.totalCount() == 3);
    CHECK(model.filteredCount() == 3);

    // Default protocol is SSH
    CHECK(model.selectedProtocol() == "ssh");
    auto repo0 = model.getRepoAt(0);
    CHECK(repo0["activeCloneUrl"].toString() == "git@github.com:Dokjolly0/Git-Flux.git");

    // Switch protocol to HTTPS
    model.setSelectedProtocol("https");
    CHECK(model.selectedProtocol() == "https");
    repo0 = model.getRepoAt(0);
    CHECK(repo0["activeCloneUrl"].toString() == "https://github.com/Dokjolly0/Git-Flux.git");

    // Real-time search filter by repository name
    model.setSearchFilter("agent");
    CHECK(model.rowCount() == 1);
    CHECK(model.filteredCount() == 1);
    CHECK(model.totalCount() == 3);
    auto filteredRepo = model.getRepoAt(0);
    CHECK(filteredRepo["name"].toString() == "agentic-seek");
    CHECK(filteredRepo["isPrivate"].toBool() == true);

    // Real-time search filter by description
    model.setSearchFilter("desktop Git client");
    CHECK(model.rowCount() == 1);
    CHECK(model.filteredCount() == 1);
    auto fluxRepo = model.getRepoAt(0);
    CHECK(fluxRepo["name"].toString() == "Git-Flux");

    // cloneUrlFor looks through every repository, also the ones hidden by the search filter, for the protocol
    CHECK(model.cloneUrlFor("Dokjolly0/agentic-seek") == "https://github.com/Dokjolly0/agentic-seek.git");
    model.setSelectedProtocol("ssh");
    CHECK(model.cloneUrlFor("Dokjolly0/agentic-seek") == "git@github.com:Dokjolly0/agentic-seek.git");
    model.setSelectedProtocol("https");
    CHECK(model.cloneUrlFor("Dokjolly0/unknown").isEmpty());
    CHECK(model.cloneUrlFor("").isEmpty());

    // Clear filter
    model.setSearchFilter("");
    CHECK(model.rowCount() == 3);
    CHECK(model.filteredCount() == 3);

    // Clear entire cache
    model.setSearchFilter("Git");
    CHECK(model.searchFilter() == "Git");
    model.clear();
    CHECK(model.rowCount() == 0);
    CHECK(model.totalCount() == 0);
    CHECK(model.filteredCount() == 0);
    CHECK(model.searchFilter().isEmpty());
}


TEST_CASE("RemoteRepoListModel replaces its data inside the model reset", "[unit][models][lifetime]")
{
    ensureQtApp();
    using namespace gf::desktop::viewmodels;
    RemoteRepoListModel model;
    std::vector<gf::core::git::bo::RemoteRepositoryItem> many;
    for (int i = 0; i < 5; ++i)
    {
        many.push_back({.name = "repo" + std::to_string(i), .fullName = "team/repo" + std::to_string(i)});
    }
    model.setRepositories(many);
    REQUIRE(model.rowCount() == 5);

    // A view reads the rows it still has when the reset starts: they must be the old, valid ones
    int readsBeforeReset = 0;
    QObject::connect(&model, &QAbstractItemModel::modelAboutToBeReset, &model, [&]()
    {
        for (int row = 0; row < 5; ++row)
        {
            const auto map = model.getRepoAt(row);
            if (map.value(QStringLiteral("name")).toString().startsWith(QStringLiteral("repo"))) ++readsBeforeReset;
        }
    });
    model.setRepositories({{.name = "only", .fullName = "team/only"}});
    CHECK(readsBeforeReset == 5);
    CHECK(model.rowCount() == 1);
}
