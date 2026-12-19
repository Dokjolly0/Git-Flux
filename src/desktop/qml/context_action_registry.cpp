#include "desktop/qml/context_action_registry.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace gf::desktop
{
    namespace
    {
        enum class Context { Commit, Branch, Wip, Stash, File, Repository, Toolbar };
        struct Action
        {
            Context context;
            const char* id;
            const char* title;
            const char* icon;
            const char* shortcut = "";
            bool confirm = false;
        };

        // These ids are used in settings. Keep them stable when presentation or wording changes.
        constexpr std::array catalog{
            Action{Context::Commit, "commit.pull", QT_TRANSLATE_NOOP("ContextActionRegistry", "Pull branch"), "pull"},
            Action{Context::Commit, "commit.push", QT_TRANSLATE_NOOP("ContextActionRegistry", "Push branch"), "push"},
            Action{Context::Commit, "commit.checkout", QT_TRANSLATE_NOOP("ContextActionRegistry", "Checkout commit"), "checkout"},
            Action{Context::Commit, "commit.editMessage", QT_TRANSLATE_NOOP("ContextActionRegistry", "Edit commit message..."), "edit"},
            Action{Context::Commit, "commit.createBranch", QT_TRANSLATE_NOOP("ContextActionRegistry", "Create branch at this commit..."), "branch-create"},
            Action{Context::Commit, "commit.createTag", QT_TRANSLATE_NOOP("ContextActionRegistry", "Create tag at this commit..."), "tag"},
            Action{Context::Commit, "commit.resetSoft", QT_TRANSLATE_NOOP("ContextActionRegistry", "Soft (--soft): keep changed files staged"), ""},
            Action{Context::Commit, "commit.resetMixed", QT_TRANSLATE_NOOP("ContextActionRegistry", "Mixed (--mixed): keep files in the working tree"), ""},
            Action{Context::Commit, "commit.resetHard", QT_TRANSLATE_NOOP("ContextActionRegistry", "Hard (--hard): discard all changes"), "", "", true},
            Action{Context::Commit, "commit.cherryPick", QT_TRANSLATE_NOOP("ContextActionRegistry", "Cherry-pick this commit"), "cherry-pick"},
            Action{Context::Commit, "commit.revert", QT_TRANSLATE_NOOP("ContextActionRegistry", "Revert this commit"), "revert"},
            Action{Context::Commit, "commit.worktree", QT_TRANSLATE_NOOP("ContextActionRegistry", "Create Git worktree at this commit..."), "worktree"},
            Action{Context::Commit, "commit.explain", QT_TRANSLATE_NOOP("ContextActionRegistry", "Explain this commit with AI..."), "lightbulb"},
            Action{Context::Commit, "commit.copySha", QT_TRANSLATE_NOOP("ContextActionRegistry", "Copy SHA"), "copy"},
            Action{Context::Commit, "commit.copyMessage", QT_TRANSLATE_NOOP("ContextActionRegistry", "Copy commit message"), "copy"},
            Action{Context::Branch, "branch.pull", QT_TRANSLATE_NOOP("ContextActionRegistry", "Pull branch"), "pull"},
            Action{Context::Branch, "branch.push", QT_TRANSLATE_NOOP("ContextActionRegistry", "Push branch"), "push"},
            Action{Context::Branch, "branch.summarize", QT_TRANSLATE_NOOP("ContextActionRegistry", "Summarize before push with AI..."), "lightbulb"},
            Action{Context::Branch, "branch.checkout", QT_TRANSLATE_NOOP("ContextActionRegistry", "Checkout branch"), "checkout"},
            Action{Context::Branch, "branch.checkoutTag", QT_TRANSLATE_NOOP("ContextActionRegistry", "Checkout tag"), "checkout"},
            Action{Context::Branch, "branch.merge", QT_TRANSLATE_NOOP("ContextActionRegistry", "Merge into the current branch"), "merge"},
            Action{Context::Branch, "branch.rebase", QT_TRANSLATE_NOOP("ContextActionRegistry", "Rebase the current branch"), "rebase"},
            Action{Context::Branch, "branch.resetSoft", QT_TRANSLATE_NOOP("ContextActionRegistry", "Soft (--soft): keep changed files staged"), ""},
            Action{Context::Branch, "branch.resetMixed", QT_TRANSLATE_NOOP("ContextActionRegistry", "Mixed (--mixed): keep files in the working tree"), ""},
            Action{Context::Branch, "branch.resetHard", QT_TRANSLATE_NOOP("ContextActionRegistry", "Hard (--hard): discard all changes"), "", "", true},
            Action{Context::Branch, "branch.pullRequest", QT_TRANSLATE_NOOP("ContextActionRegistry", "Create pull request..."), "pull-request"},
            Action{Context::Branch, "branch.create", QT_TRANSLATE_NOOP("ContextActionRegistry", "Create branch from here..."), "branch-create"},
            Action{Context::Branch, "branch.createTag", QT_TRANSLATE_NOOP("ContextActionRegistry", "Create tag from here..."), "tag"},
            Action{Context::Branch, "branch.worktree", QT_TRANSLATE_NOOP("ContextActionRegistry", "Create Git worktree..."), "worktree"},
            Action{Context::Branch, "branch.rename", QT_TRANSLATE_NOOP("ContextActionRegistry", "Rename branch..."), "edit"},
            Action{Context::Branch, "branch.delete", QT_TRANSLATE_NOOP("ContextActionRegistry", "Delete branch..."), "delete"},
            Action{Context::Branch, "branch.deleteTag", QT_TRANSLATE_NOOP("ContextActionRegistry", "Delete tag..."), "delete"},
            Action{Context::Branch, "branch.copyName", QT_TRANSLATE_NOOP("ContextActionRegistry", "Copy name"), "copy"},
            Action{Context::Wip, "wip.discard", QT_TRANSLATE_NOOP("ContextActionRegistry", "Discard all local changes"), "eraser"},
            Action{Context::Wip, "wip.stash", QT_TRANSLATE_NOOP("ContextActionRegistry", "Save changes to stash..."), "stash"},
            Action{Context::Stash, "stash.pop", QT_TRANSLATE_NOOP("ContextActionRegistry", "Pop stash"), "stash-pop"},
            Action{Context::Stash, "stash.apply", QT_TRANSLATE_NOOP("ContextActionRegistry", "Apply stash"), "stash-apply"},
            Action{Context::Stash, "stash.drop", QT_TRANSLATE_NOOP("ContextActionRegistry", "Drop stash"), "delete", "", true},
            Action{Context::Stash, "stash.copySha", QT_TRANSLATE_NOOP("ContextActionRegistry", "Copy SHA"), "copy"},
            Action{Context::Stash, "stash.copyMessage", QT_TRANSLATE_NOOP("ContextActionRegistry", "Copy stash message"), "copy"},
            Action{Context::File, "file.history", QT_TRANSLATE_NOOP("ContextActionRegistry", "File history"), "history", "history.fileHistory"},
            Action{Context::File, "file.copyPath", QT_TRANSLATE_NOOP("ContextActionRegistry", "Copy file path"), "copy"},
            Action{Context::Repository, "repository.open", QT_TRANSLATE_NOOP("ContextActionRegistry", "Open repository"), "forward"},
            Action{Context::Repository, "repository.reconnect", QT_TRANSLATE_NOOP("ContextActionRegistry", "Reconnect"), "repository"},
            Action{Context::Repository, "repository.fileManager", QT_TRANSLATE_NOOP("ContextActionRegistry", "Open in file manager"), "folder-open"},
            Action{Context::Repository, "repository.terminal", QT_TRANSLATE_NOOP("ContextActionRegistry", "Open in terminal"), "terminal"},
            Action{Context::Repository, "repository.copyPath", QT_TRANSLATE_NOOP("ContextActionRegistry", "Copy path to clipboard"), "copy"},
            Action{Context::Repository, "repository.rename", QT_TRANSLATE_NOOP("ContextActionRegistry", "Rename display name"), "edit"},
            Action{Context::Repository, "repository.addToGroup", QT_TRANSLATE_NOOP("ContextActionRegistry", "Add to a group"), "group"},
            Action{Context::Repository, "repository.remove", QT_TRANSLATE_NOOP("ContextActionRegistry", "Remove from catalog"), "close", "", true},
            // Buttons of the repository toolbar. Each keeps the behavior and availability of the original button.
            Action{Context::Toolbar, "toolbar.pull", QT_TRANSLATE_NOOP("ContextActionRegistry", "Pull"), "pull"},
            Action{Context::Toolbar, "toolbar.push", QT_TRANSLATE_NOOP("ContextActionRegistry", "Push"), "push"},
            Action{Context::Toolbar, "toolbar.branch", QT_TRANSLATE_NOOP("ContextActionRegistry", "Branch"), "branch-create"},
            Action{Context::Toolbar, "toolbar.stash", QT_TRANSLATE_NOOP("ContextActionRegistry", "Stash"), "stash"},
            Action{Context::Toolbar, "toolbar.pop", QT_TRANSLATE_NOOP("ContextActionRegistry", "Pop"), "stash-pop"},
            Action{Context::Toolbar, "toolbar.terminal", QT_TRANSLATE_NOOP("ContextActionRegistry", "Terminal"), "terminal", "terminal.toggle"},
            Action{Context::Toolbar, "toolbar.plugins", QT_TRANSLATE_NOOP("ContextActionRegistry", "Plugins"), "grid"},
            Action{Context::Toolbar, "toolbar.branchSync", QT_TRANSLATE_NOOP("ContextActionRegistry", "Branch & Sync..."), "settings"}
        };
        // Submenus of the default layouts. Until the user names one, it shows this translated title.
        struct BuiltInSubmenu
        {
            const char* id;
            const char* title;
        };
        constexpr std::array submenus{
            BuiltInSubmenu{"commit.reset", QT_TRANSLATE_NOOP("ContextActionRegistry", "Reset current branch to this commit")},
            BuiltInSubmenu{"branch.reset", QT_TRANSLATE_NOOP("ContextActionRegistry", "Reset current branch here")}
        };
        constexpr std::array names{"commit", "branch", "wip", "stash", "file", "repository", "toolbar"};

        const Action* find(const QString& id)
        {
            const auto found = std::ranges::find_if(catalog, [&](const Action& row) { return id == QLatin1String(row.id); });
            return found == catalog.end() ? nullptr : &*found;
        }

        QVariantMap metadata(const Action& row)
        {
            return {{QStringLiteral("id"), QString::fromLatin1(row.id)},
                    {QStringLiteral("title"), QCoreApplication::translate("ContextActionRegistry", row.title)},
                    {QStringLiteral("icon"), QString::fromLatin1(row.icon)},
                    {QStringLiteral("shortcut"), QString::fromLatin1(row.shortcut)},
                    {QStringLiteral("confirm"), row.confirm}};
        }

        QVariantList rows(std::initializer_list<const char*> ids)
        {
            QVariantList result;
            for (const char* id : ids)
            {
                if (*id)
                    result.push_back(QVariantMap{{QStringLiteral("kind"), QStringLiteral("action")},
                                                 {QStringLiteral("id"), QString::fromLatin1(id)}});
                else result.push_back(QVariantMap{{QStringLiteral("kind"), QStringLiteral("separator")}});
            }
            return result;
        }

        QVariantMap submenu(const char* id, std::initializer_list<const char*> children)
        {
            return {{QStringLiteral("kind"), QStringLiteral("submenu")},
                    {QStringLiteral("id"), QString::fromLatin1(id)},
                    {QStringLiteral("children"), rows(children)}};
        }
    }

    QStringList ContextActionRegistry::contexts() const
    {
        QStringList result;
        for (const char* name : names) result.push_back(QString::fromLatin1(name));
        return result;
    }

    QVariantList ContextActionRegistry::actions(const QString& context) const
    {
        QVariantList result;
        for (const auto& action : catalog)
            if (context == QLatin1String(names[static_cast<std::size_t>(action.context)]))
                result.push_back(metadata(action));
        return result;
    }

    QVariantMap ContextActionRegistry::action(const QString& id) const
    {
        const auto* row = find(id);
        return row ? metadata(*row) : QVariantMap{};
    }

    QString ContextActionRegistry::submenuTitle(const QString& id) const
    {
        const auto found = std::ranges::find_if(submenus, [&](const BuiltInSubmenu& row) { return id == QLatin1String(row.id); });
        return found == submenus.end() ? QString() : QCoreApplication::translate("ContextActionRegistry", found->title);
    }

    bool ContextActionRegistry::canDispatch(const QString& context, const QString& id, const QString& captured,
                                           const QString& current, const bool available) const
    {
        const auto* row = find(id);
        return available && !captured.isEmpty() && captured == current && row
            && context == QLatin1String(names[static_cast<std::size_t>(row->context)]);
    }

    QVariantList ContextActionRegistry::defaultLayout(const QString& context) const
    {
        if (context == QLatin1String("commit"))
        {
            auto result = rows({"commit.pull", "commit.push", "", "commit.checkout",
                                "commit.editMessage", "commit.createBranch", "commit.createTag", ""});
            result.push_back(submenu("commit.reset", {"commit.resetSoft", "commit.resetMixed", "commit.resetHard"}));
            result.append(rows({"", "commit.cherryPick", "commit.revert", "commit.worktree", "", "commit.explain", "",
                                "commit.copySha", "commit.copyMessage"}));
            return result;
        }
        if (context == QLatin1String("branch"))
        {
            auto result = rows({"branch.pull", "branch.push", "branch.summarize", "", "branch.checkout", "branch.checkoutTag",
                                "branch.merge", "branch.rebase"});
            result.push_back(submenu("branch.reset", {"branch.resetSoft", "branch.resetMixed", "branch.resetHard"}));
            result.append(rows({"branch.pullRequest", "", "branch.create", "branch.createTag", "branch.worktree", "",
                                "branch.rename", "branch.delete", "branch.deleteTag", "branch.copyName"}));
            return result;
        }
        if (context == QLatin1String("wip")) return rows({"wip.discard", "wip.stash"});
        if (context == QLatin1String("stash"))
            return rows({"stash.pop", "stash.apply", "stash.drop", "", "stash.copySha", "stash.copyMessage"});
        if (context == QLatin1String("file")) return rows({"file.history", "file.copyPath"});
        if (context == QLatin1String("toolbar"))
        {
            auto result = rows({"toolbar.pull", "toolbar.push", "toolbar.branch", "toolbar.stash", "toolbar.pop"});
            result.push_back(QVariantMap{{QStringLiteral("kind"), QStringLiteral("spacer")}});
            result.append(rows({"toolbar.terminal", "toolbar.plugins", "toolbar.branchSync"}));
            return result;
        }
        if (context == QLatin1String("repository"))
            return rows({"repository.open", "repository.reconnect", "", "repository.fileManager", "repository.terminal",
                         "repository.copyPath", "", "repository.rename", "repository.addToGroup", "repository.remove"});
        return {};
    }
    namespace
    {
        ContextActionRegistry* sharedRegistry = nullptr;
    }

    ContextActionRegistry* ContextActionRegistry::shared() noexcept { return sharedRegistry; }
    void ContextActionRegistry::setShared(ContextActionRegistry* registry) noexcept { sharedRegistry = registry; }

    void ContextActionRegistry::requestEditor(const QString& context)
    {
        if (contexts().contains(context)) emit editorRequested(context);
    }
} // namespace gf::desktop
