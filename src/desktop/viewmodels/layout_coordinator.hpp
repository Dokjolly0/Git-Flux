#pragma once

#include "desktop/qml/context_action_registry.hpp"
#include "desktop/viewmodels/layout_sections.hpp"

#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <vector>

namespace gf::settings::ports { class ISettingsStore; }

namespace gf::desktop
{
    class DiffViewModel;
    class DockLayoutViewModel;
    class SettingsViewModel;

    /// Presets made of sections (dock, diff, toolbar) and the layout of the current workspace.
    ///
    /// The shared level is the global value of each section: `layout.dock.global`, the diff settings and the
    /// toolbar of the action registry. A named workspace stores only the sections changed explicitly, and the
    /// diff field by field. Preview and apply use the same prepared plan. Applying to the shared level stores
    /// every section in one transaction and updates the ViewModels only afterwards; applying to a workspace is
    /// immediate in memory and saved with the session (deferred, one write).
    class LayoutCoordinator : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QVariantList presets READ presets NOTIFY presetsChanged)
        Q_PROPERTY(QString defaultPreset READ defaultPreset NOTIFY presetsChanged)
        Q_PROPERTY(bool workspaceScoped READ workspaceScoped NOTIFY scopeChanged)
        Q_PROPERTY(bool readOnly READ readOnly NOTIFY scopeChanged)
        Q_PROPERTY(QString targetName READ targetName NOTIFY scopeChanged)
        Q_PROPERTY(QVariantMap diffProfile READ diffProfile NOTIFY diffProfileChanged)
        Q_PROPERTY(QVariantList toolbarProfile READ toolbarProfile NOTIFY toolbarChanged)
        Q_PROPERTY(QVariantList toolbarItems READ toolbarItems NOTIFY toolbarChanged)
        Q_PROPERTY(QStringList diffOverrides READ diffOverrides NOTIFY overridesChanged)
        Q_PROPERTY(bool toolbarOverridden READ toolbarOverridden NOTIFY overridesChanged)
        Q_PROPERTY(QString saveError READ saveError NOTIFY saveErrorChanged)

    public:
        LayoutCoordinator(DockLayoutViewModel& dock, DiffViewModel& viewer, DiffViewModel& commitViewer,
                          QObject* parent = nullptr);

        void setStore(settings::ports::ISettingsStore* store);
        void setSettings(SettingsViewModel* settings);
        void setRegistry(ContextActionRegistry* registry);
        /// An empty id shows the shared layout. `layout` and `legacyDock` are the stored values (or the queued one).
        void setWorkspace(const QString& id, const QString& name, const QJsonValue& layout,
                          const QJsonValue& legacyDock = {});
        void setSaveError(const QString& message);

        [[nodiscard]] QVariantList presets() const;
        [[nodiscard]] QString defaultPreset() const { return m_defaultPreset; }
        [[nodiscard]] bool workspaceScoped() const { return !m_workspaceId.isEmpty(); }
        [[nodiscard]] bool readOnly() const { return m_workspace.readOnly; }
        [[nodiscard]] QString targetName() const { return m_workspaceName; }
        [[nodiscard]] QVariantMap diffProfile() const;
        [[nodiscard]] layouts::bo::DiffProfile effectiveDiff() const;
        [[nodiscard]] QVariantList toolbarProfile() const;
        [[nodiscard]] QVariantList toolbarItems() const;
        [[nodiscard]] QStringList diffOverrides() const;
        [[nodiscard]] bool toolbarOverridden() const { return m_workspace.sections.toolbar.has_value(); }
        [[nodiscard]] QString saveError() const { return m_saveError; }

        /// What applying the preset would do: target, applied and excluded sections, and the changes in three
        /// kinds: "change" (the effective value changes), "pin" (a workspace fixes an inherited value) and
        /// "viewer" (an open diff changes although the preference does not). `sections` empty means all.
        Q_INVOKABLE QVariantMap preview(const QString& id, const QStringList& sections = {}) const;
        Q_INVOKABLE bool apply(const QString& id, const QStringList& sections = {});
        /// Captures the effective state of the chosen sections (all when empty) into a new named preset.
        Q_INVOKABLE bool savePreset(const QString& name, const QStringList& sections = {});
        Q_INVOKABLE bool removePreset(const QString& id);
        Q_INVOKABLE bool setDefaultPreset(const QString& id);
        /// Workspace: back to the shared layout. Shared: applies every section of the default preset.
        Q_INVOKABLE void restoreDefault();
        /// Removes every override of the workspace, a read-only (newer) layout included.
        Q_INVOKABLE void useShared();
        /// Removes the override of one section ("dock", "diff" or "toolbar") of the workspace.
        Q_INVOKABLE void resetSection(const QString& section);
        /// Writes the pending layouts again; a failed preset application is only acknowledged.
        Q_INVOKABLE void retrySave();
        Q_INVOKABLE QVariantList layoutDiagram(const QString& preset, const QString& panel,
                                               const QString& destination) const;

    signals:
        void presetsChanged();
        void scopeChanged();
        void diffProfileChanged();
        void toolbarChanged();
        void overridesChanged();
        void saveErrorChanged();
        /// Fields pushed to the diff viewers.
        void diffFieldsChanged(const QStringList& fields);
        /// The layout to save for the workspace; null removes it.
        void workspaceLayoutChanged(const QString& workspaceId, const QJsonValue& layout);
        void saveRequested();

    private:
        struct Preset
        {
            QString id;
            QString name;
            LayoutSections sections;
            QJsonObject entry; // stored entry, for the fields this version does not know
            bool builtIn = false;
        };
        struct Plan;

        [[nodiscard]] static QString applyError();
        [[nodiscard]] const Preset* findPreset(const QString& id) const;
        [[nodiscard]] const ContextActionRegistry& registry() const;
        [[nodiscard]] ContextActionRegistry& registry();
        [[nodiscard]] layouts::bo::DiffProfile baseDiff() const;
        [[nodiscard]] Plan prepare(const QString& id, const QStringList& sections) const;
        void loadCatalog();
        bool writeCatalog(const std::vector<Preset>& custom, const QString& defaultId);
        void commitWorkspace(const QSet<QString>& modified, const QSet<QString>& removed = {});
        void refreshDiff(const QStringList& forced = {}, bool all = false);
        void pushToViewers(const layouts::bo::DiffProfile& profile, const QStringList& fields);
        void showWorkspaceDock();
        /// Emits toolbarChanged only when the profile really changed: the toolbar recreates its buttons.
        void notifyToolbar();

        DockLayoutViewModel& m_dock;
        DiffViewModel& m_viewer;
        DiffViewModel& m_commitViewer;
        settings::ports::ISettingsStore* m_store = nullptr;
        QPointer<SettingsViewModel> m_settings;
        QPointer<ContextActionRegistry> m_registry;
        ContextActionRegistry m_fallbackRegistry;
        std::vector<Preset> m_builtIn;
        std::vector<Preset> m_custom;
        QJsonArray m_hiddenEntries; // stored entries this version cannot list, written back unchanged
        QString m_defaultPreset = QStringLiteral("classic");
        bool m_catalogWritable = true;
        QString m_workspaceId;
        QString m_workspaceName;
        WorkspaceLayout m_workspace;
        layouts::bo::DiffProfile m_pushed;
        QVariantList m_shownToolbar;
        QString m_saveError;
    };
} // namespace gf::desktop
