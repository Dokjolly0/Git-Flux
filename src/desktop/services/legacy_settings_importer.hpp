#pragma once

#include "core/modules/settings/bl/settings_service.hpp"

#include <expected>

class QSettings;

namespace gf::desktop
{
    /// One-shot migration of preferences previously kept in QSettings into the database.
    class LegacySettingsImporter
    {
    public:
        struct Result
        {
            bool alreadyDone = false; // the import had run in a previous launch
            int importedCount = 0;    // number of legacy values copied into the database
        };

        /// Imports `home/show*` and `clone/lastDestinationParentFolder`, removes the imported keys
        /// from `legacy` and records the completion flag. On a storage error nothing is removed and
        /// the flag is not set, so the import is retried at the next launch.
        [[nodiscard]] static std::expected<Result, gf::settings::bl::SettingsServiceError>
        run(QSettings& legacy, const gf::settings::bl::SettingsService& service);
    };
} // namespace gf::desktop
