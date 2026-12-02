#include "desktop/services/legacy_settings_importer.hpp"

#include <QSettings>
#include <QString>
#include <QStringList>

namespace gf::desktop
{
    namespace
    {
        using gf::settings::bl::SettingsServiceError;
        using gf::settings::bo::HomeColumn;

        struct LegacyColumn
        {
            const char* key;
            HomeColumn column;
        };

        constexpr LegacyColumn kLegacyColumns[] = {
            {"home/showRepositories", HomeColumn::Repositories},
            {"home/showGroups", HomeColumn::Groups},
            {"home/showWorkspaces", HomeColumn::Workspaces},
        };

        constexpr const char* kLegacyCloneFolderKey = "clone/lastDestinationParentFolder";
    } // namespace

    std::expected<LegacySettingsImporter::Result, SettingsServiceError>
    LegacySettingsImporter::run(QSettings& legacy, const gf::settings::bl::SettingsService& service)
    {
        const auto done = service.isLegacyImportDone();
        if (!done)
        {
            return std::unexpected(done.error());
        }
        if (*done)
        {
            return Result{.alreadyDone = true, .importedCount = 0};
        }

        Result result;
        QStringList importedKeys;

        for (const auto& [key, column] : kLegacyColumns)
        {
            if (!legacy.contains(QLatin1StringView(key)))
            {
                continue;
            }
            const bool visible = legacy.value(QLatin1StringView(key)).toBool();
            const auto res = service.setHomeColumnVisible(column, visible);
            if (!res && res.error().kind != SettingsServiceError::Kind::LastVisibleHomeColumn)
            {
                return std::unexpected(res.error());
            }
            // A rejected "hide last column" is a corrupted legacy state: drop it, keep the default.
            importedKeys.push_back(QLatin1StringView(key));
            if (res)
            {
                ++result.importedCount;
            }
        }

        if (legacy.contains(QLatin1StringView(kLegacyCloneFolderKey)))
        {
            const QString folder = legacy.value(QLatin1StringView(kLegacyCloneFolderKey)).toString();
            if (!folder.isEmpty())
            {
                if (const auto res = service.setCloneDefaultParentFolder(folder.toStdString()); !res)
                {
                    return std::unexpected(res.error());
                }
                ++result.importedCount;
            }
            importedKeys.push_back(QLatin1StringView(kLegacyCloneFolderKey));
        }

        if (const auto res = service.markLegacyImportDone(); !res)
        {
            return std::unexpected(res.error());
        }

        for (const auto& key : importedKeys)
        {
            legacy.remove(key);
        }
        legacy.sync();
        return result;
    }
} // namespace gf::desktop
