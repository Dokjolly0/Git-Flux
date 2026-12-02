#include "desktop/qml/flux_icon_catalog.hpp"

#include "desktop/qml/flux_icon_glyphs_generated.hpp"

#include <QHash>
#include <QMutex>
#include <QMutexLocker>

#include <array>
#include <string_view>
#include <utility>

namespace gf::desktop
{
    namespace
    {
        // App icon name -> Lucide icon (src/desktop/ui/qml/icons, ISC license).
        // tools/icons/update_icon_font.py reads this table to build the icon font subset.
        constexpr std::array kIcons = std::to_array<std::pair<std::string_view, std::string_view>>({
            // ---- Generic actions
            {"add", "plus"},
            {"remove", "minus"},
            {"close", "x"},
            {"edit", "pencil"},
            {"delete", "trash-2"},
            {"copy", "copy"},
            {"paste", "clipboard-paste"},
            {"save", "save"},
            {"search", "search"},
            {"settings", "settings"},
            {"refresh", "refresh-cw"},
            {"download", "download"},
            {"upload", "upload"},
            {"open-external", "external-link"},
            {"browse", "folder-search"},
            {"select-all", "square-check-big"},
            {"clear", "delete"},
            {"eraser", "eraser"},
            {"stop", "square"},
            {"play", "play"},
            {"skip", "skip-forward"},
            {"zoom-in-text", "a-arrow-up"},
            {"zoom-out-text", "a-arrow-down"},
            {"zoom-in", "zoom-in"},
            {"zoom-out", "zoom-out"},
            {"wrap", "wrap-text"},
            {"sort", "arrow-up-down"},
            {"list", "list"},
            {"tree", "list-tree"},
            {"pointer", "mouse-pointer-click"},
            {"grip", "grip-vertical"},
            {"palette", "palette"},
            {"quick-open", "zap"},
            {"pin", "map-pin"},
            {"inbox", "inbox"},
            {"link", "link"},
            {"globe", "globe"},
            {"lock", "lock"},
            {"key", "key-round"},
            {"eye", "eye"},
            {"eye-off", "eye-off"},
            {"star", "star"},
            {"target", "target"},
            {"lightbulb", "lightbulb"},
            {"history", "history"},
            {"terminal", "square-terminal"},
            {"prompt", "chevron-right"},
            {"monitor", "monitor"},
            {"cloud", "cloud"},

            // ---- Navigation / disclosure
            {"chevron-down", "chevron-down"},
            {"chevron-up", "chevron-up"},
            {"chevron-right", "chevron-right"},
            {"chevron-left", "chevron-left"},
            {"back", "arrow-left"},
            {"forward", "arrow-right"},
            {"arrow-up", "arrow-up"},
            {"arrow-down", "arrow-down"},
            {"to-top", "arrow-up-to-line"},
            {"to-bottom", "arrow-down-to-line"},
            {"expand-vertical", "unfold-vertical"},
            {"expand-horizontal", "move-horizontal"},
            {"swap", "arrow-left-right"},
            {"maximize", "maximize-2"},
            {"restore", "minimize-2"},

            // ---- Status / feedback
            {"check", "check"},
            {"success", "circle-check"},
            {"error", "circle-x"},
            {"warning", "triangle-alert"},
            {"info", "info"},
            {"important", "circle-alert"},
            {"caution", "flame"},
            {"loading", "loader-circle"},
            {"dot", "circle-dot"},
            {"circle", "circle"},

            // ---- Files and folders
            {"file", "file"},
            {"file-text", "file-text"},
            {"file-code", "file-code"},
            {"file-added", "file-plus"},
            {"file-deleted", "file-minus"},
            {"file-modified", "file-pen"},
            {"file-image", "file-image"},
            {"file-archive", "file-archive"},
            {"file-audio", "file-audio"},
            {"file-video", "file-video"},
            {"file-font", "file-type"},
            {"file-database", "database"},
            {"file-binary", "binary"},
            {"file-json", "file-json"},
            {"file-terminal", "file-terminal"},
            {"folder", "folder"},
            {"folder-open", "folder-open"},
            {"repository", "folder-git-2"},
            {"repository-missing", "folder-x"},
            {"group", "folders"},
            {"workspace", "briefcase"},
            {"diagram", "workflow"},
            {"grid", "grid-2x2"},

            // ---- Git
            {"branch", "git-branch"},
            {"branch-create", "git-branch-plus"},
            {"commit", "git-commit-horizontal"},
            {"merge", "git-merge"},
            {"rebase", "git-compare-arrows"},
            {"pull-request", "git-pull-request"},
            {"fetch", "cloud-download"},
            {"pull", "arrow-down-to-line"},
            {"push", "arrow-up-from-line"},
            {"clone", "download"},
            {"stash", "package"},
            {"stash-apply", "package-open"},
            {"stash-pop", "archive-restore"},
            {"tag", "tag"},
            {"worktree", "folder-tree"},
            {"conflict", "swords"},
            {"checkout", "log-in"},
            {"cherry-pick", "cherry"},
            {"revert", "undo-2"},
            {"reset", "rotate-ccw"},
            {"fast-forward", "fast-forward"},
            {"renamed", "arrow-right-left"},
            {"blame", "user-round"},
            {"view-inline", "rows-3"},
            {"view-split", "columns-2"},
            {"view-hunk", "square-split-vertical"},

            // ---- Languages (no brand logos in Lucide: grouped by kind)
            {"lang-code", "file-code-2"},
            {"lang-markup", "code-xml"},
            {"lang-style", "palette"},
            {"lang-data", "braces"},
            {"lang-config", "file-cog"},
            {"lang-shell", "terminal"},
            {"lang-markdown", "file-text"},
            {"lang-database", "database"},
            {"lang-container", "container"},
            {"lang-git", "git-branch"},
        });

        struct CatalogIndex
        {
            QHash<QString, QString> fileByName;  // app icon name -> Lucide file name
            QHash<QString, QString> glyphByFile; // Lucide file name -> glyph text
            QStringList names;
        };

        const CatalogIndex& index()
        {
            static const CatalogIndex instance = []
            {
                CatalogIndex idx;
                idx.fileByName.reserve(static_cast<qsizetype>(kIcons.size()));
                for (const auto& [name, file] : kIcons)
                {
                    const QString key = QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
                    idx.fileByName.insert(key, QString::fromLatin1(file.data(), static_cast<qsizetype>(file.size())));
                    idx.names.append(key);
                }
                for (const auto& [file, code] : kIconGlyphs)
                {
                    idx.glyphByFile.insert(QString::fromLatin1(file.data(), static_cast<qsizetype>(file.size())),
                                           QString(QChar(code)));
                }
                return idx;
            }();
            return instance;
        }

        QMutex& baseUrlMutex()
        {
            static QMutex mutex;
            return mutex;
        }

        QUrl& baseUrl()
        {
            static QUrl url(QStringLiteral("qrc:/qt/qml/GitFlux/Desktop/src/desktop/ui/qml/icons/"));
            return url;
        }
    } // namespace

    FluxIconCatalog::FluxIconCatalog(QObject* parent)
        : QObject(parent)
    {
    }

    bool FluxIconCatalog::has(const QString& name) const
    {
        return index().fileByName.contains(name);
    }

    QString FluxIconCatalog::glyph(const QString& name) const
    {
        if (name.isEmpty())
        {
            return {};
        }
        const auto& idx = index();
        const auto file = idx.fileByName.constFind(name);
        if (file == idx.fileByName.constEnd())
        {
            qWarning("FluxIcons: unknown icon name '%s'", qUtf8Printable(name));
            return {};
        }
        return idx.glyphByFile.value(*file);
    }

    QUrl FluxIconCatalog::url(const QString& name) const
    {
        if (name.isEmpty())
        {
            return {};
        }
        const auto& idx = index();
        const auto file = idx.fileByName.constFind(name);
        if (file == idx.fileByName.constEnd())
        {
            qWarning("FluxIcons: unknown icon name '%s'", qUtf8Printable(name));
            return {};
        }
        return iconBaseUrl().resolved(QUrl(*file + QStringLiteral(".svg")));
    }

    QString FluxIconCatalog::fileFor(const QString& name) const
    {
        return index().fileByName.value(name);
    }

    QStringList FluxIconCatalog::names() const
    {
        return index().names;
    }

    void FluxIconCatalog::setIconBaseUrl(const QUrl& directoryUrl)
    {
        QMutexLocker lock(&baseUrlMutex());
        QUrl url = directoryUrl;
        if (!url.path().endsWith(QLatin1Char('/')))
        {
            url.setPath(url.path() + QLatin1Char('/'));
        }
        baseUrl() = url;
    }

    QUrl FluxIconCatalog::iconBaseUrl()
    {
        QMutexLocker lock(&baseUrlMutex());
        return baseUrl();
    }
} // namespace gf::desktop
