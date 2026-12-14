#pragma once

#include "core/modules/layouts/bo/diff_profile.hpp"
#include "core/modules/layouts/bo/dock_layout.hpp"

#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QString>
#include <QVariantList>

#include <optional>

namespace gf::desktop
{
    class ContextActionRegistry;

    namespace layout_sections
    {
        inline constexpr int kLayoutVersion = 2;
        inline const QString kDock = QStringLiteral("dock");
        inline const QString kDiff = QStringLiteral("diff");
        inline const QString kToolbar = QStringLiteral("toolbar");
    }

    /// The sections of a workspace layout or of a preset. A section that is not set is inherited (workspace) or
    /// left untouched (preset). `raw` keeps the stored JSON of every section, known or not: sections that are not
    /// modified are written back unchanged, and a modified section is written over its own stored object so
    /// that fields unknown to this version survive.
    struct LayoutSections
    {
        std::optional<layouts::bo::DockLayout> dock;
        std::optional<layouts::bo::DiffProfile> diff; // sparse: only the fields it sets
        std::optional<QVariantList> toolbar;          // complete rows, hidden ones included
        QJsonObject raw;

        [[nodiscard]] bool applicable() const noexcept { return dock || diff || toolbar; }
        /// The stored object holds a section of this name, readable or not.
        [[nodiscard]] bool stores(const QString& section) const { return raw.contains(section); }
    };

    // Section codecs. Decoding returns nullopt for an unreadable section (unknown version, wrong type).
    [[nodiscard]] QJsonObject encodeDock(const layouts::bo::DockLayout& layout);
    [[nodiscard]] std::optional<layouts::bo::DockLayout> decodeDock(const QJsonValue& value);
    [[nodiscard]] QJsonObject encodeDiff(const layouts::bo::DiffProfile& profile, QJsonObject over = {});
    /// Invalid fields are dropped one by one; an empty result means no override.
    [[nodiscard]] std::optional<layouts::bo::DiffProfile> decodeDiff(const QJsonValue& value);
    [[nodiscard]] std::optional<QVariantList> decodeToolbar(const QJsonValue& value, const ContextActionRegistry& registry);

    /// Reads the sections of a preset or of a workspace layout (`{version, sections}`).
    [[nodiscard]] LayoutSections decodeSections(const QJsonObject& sections, const ContextActionRegistry& registry);

    /// The sections object to store: `raw`, with the sections in `modified` rewritten from the model over their
    /// stored object (or removed when the model has none) and the sections in `removed` dropped.
    [[nodiscard]] QJsonObject encodeSections(const LayoutSections& model, const QSet<QString>& modified,
                                             const QSet<QString>& removed = {});

    /// A workspace layout as stored in WorkspaceSession.customStateJson.
    struct WorkspaceLayout
    {
        LayoutSections sections;
        bool readOnly = false; // stored by a newer version: kept as is until the user restores the shared layout
        QJsonValue original;   // the stored value, for a read-only layout
    };

    /// `layout` is the stored `layout` value; `legacyDock` the `dockLayout` value of the 6.2 format, read when
    /// there is no `layout`.
    [[nodiscard]] WorkspaceLayout decodeWorkspaceLayout(const QJsonValue& layout, const QJsonValue& legacyDock,
                                                        const ContextActionRegistry& registry);
    [[nodiscard]] QJsonObject wrapSections(const QJsonObject& sections);
} // namespace gf::desktop
