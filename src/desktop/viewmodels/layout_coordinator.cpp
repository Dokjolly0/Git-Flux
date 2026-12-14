#include "desktop/viewmodels/layout_coordinator.hpp"

#include "core/modules/settings/bl/settings_service.hpp"
#include "core/modules/settings/ports/settings_store.hpp"
#include "desktop/viewmodels/diff_viewmodel.hpp"
#include "desktop/viewmodels/dock_layout_viewmodel.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>

#include <algorithm>

namespace gf::desktop
{
    namespace
    {
        using namespace layouts::bo;
        namespace names = layout_sections;
        constexpr auto layoutKey = "layout.dock.global";
        constexpr auto presetKey = "layout.dock.presets";
        constexpr int catalogVersion = 2;
        constexpr int presetLimit = 32;
        const QStringList allSections{names::kDock, names::kDiff, names::kToolbar};

        QString text(const std::string_view value) { return QString::fromLatin1(value.data(), static_cast<qsizetype>(value.size())); }

        QStringList present(const LayoutSections& s)
        {
            QStringList result;
            if (s.dock) result << names::kDock;
            if (s.diff) result << names::kDiff;
            if (s.toolbar) result << names::kToolbar;
            return result;
        }

        QJsonObject readJson(const std::optional<std::string>& stored)
        {
            if (!stored || stored->size() > 128 * 1024) return {};
            return QJsonDocument::fromJson(QByteArray::fromStdString(*stored)).object();
        }

        // Value of one diff field in the form shown to QML (and compared with the viewers).
        QVariant diffValue(const DiffProfile& p, const std::string_view field)
        {
            if (field == kDiffMode) return p.mode ? QVariant(text(settings::bo::toCode(*p.mode))) : QVariant();
            if (field == kDiffContextLines) return p.contextLines ? QVariant(*p.contextLines) : QVariant();
            if (field == kDiffWrapCode) return p.wrapCode ? QVariant(*p.wrapCode) : QVariant();
            if (field == kDiffWrapMarkdown) return p.wrapMarkdown ? QVariant(*p.wrapMarkdown) : QVariant();
            if (field == kDiffMarkdownPreview) return p.markdownPreview ? QVariant(*p.markdownPreview) : QVariant();
            if (field == kDiffSvgPreview) return p.svgPreview ? QVariant(*p.svgPreview) : QVariant();
            if (field == kDiffSidebarSide)
                return p.sidebarOnRight ? QVariant(*p.sidebarOnRight ? QStringLiteral("right") : QStringLiteral("left")) : QVariant();
            return {};
        }

        // State of an open viewer for the fields that apply to its file; invalid when the field has no effect
        // on it. Wrapping is decided by the viewer panel itself and is not compared.
        QVariant viewerValue(const DiffViewModel& vm, const std::string_view field)
        {
            if (vm.filePath().isEmpty()) return {};
            if (field == kDiffMode) return vm.viewMode();
            if (field == kDiffContextLines) return vm.contextLines();
            if (field == kDiffMarkdownPreview && vm.isMarkdown()) return vm.isMarkdownRendered();
            if (field == kDiffSvgPreview && vm.isSvgPreviewable()) return vm.isRichPreviewRendered();
            return {};
        }

        QVariantMap change(const QString& section, const QString& field, const QString& kind, const QVariant& from,
                           const QVariant& to)
        {
            return {{QStringLiteral("section"), section}, {QStringLiteral("field"), field},
                    {QStringLiteral("kind"), kind}, {QStringLiteral("from"), from}, {QStringLiteral("to"), to}};
        }

        void dockChanges(const DockLayout& from, const DockLayout& to, QVariantList& out)
        {
            const auto object = [](const DockLayout& l) { return encodeDock(l); };
            const auto a = object(from);
            const auto b = object(to);
            for (const char* field : {"inspectorLeft", "inspectorHidden", "terminal", "diff", "staging", "operations"})
            {
                const auto key = QString::fromLatin1(field);
                if (a.value(key) != b.value(key))
                    out.push_back(change(names::kDock, key, QStringLiteral("change"), a.value(key).toVariant(),
                                         b.value(key).toVariant()));
            }
        }
    }

    struct LayoutCoordinator::Plan
    {
        QString reason; // set when nothing can be applied
        bool workspace = false;
        QStringList sections;
        QVariantList excluded;
        QVariantList changes;
        std::optional<DockLayout> dock;
        std::optional<DiffProfile> diff;
        std::optional<QVariantList> toolbar;
        std::optional<ContextActionRegistry::PreparedLayout> preparedToolbar;
        QStringList forced;
    };

    LayoutCoordinator::LayoutCoordinator(DockLayoutViewModel& dock, DiffViewModel& viewer, DiffViewModel& commitViewer,
                                         QObject* parent)
        : QObject(parent), m_dock(dock), m_viewer(viewer), m_commitViewer(commitViewer)
    {
        const auto builtIn = [](const char* id, const DockLayout& dockLayout, std::optional<DiffProfile> diff = {})
        {
            Preset preset{QString::fromLatin1(id), {}, {.dock = dockLayout, .diff = diff}, {}, true};
            preset.sections.raw = encodeSections(preset.sections, QSet<QString>{names::kDock, names::kDiff});
            return preset;
        };
        using settings::bo::DiffViewMode;
        m_builtIn = {
            builtIn("classic", {}),
            builtIn("review", {.diff = DiffPosition::Right}, DiffProfile{.mode = DiffViewMode::Split}),
            builtIn("development", {.terminal = TerminalPosition::Bottom, .diff = DiffPosition::Tabbed,
                                    .staging = ToolPosition::WithInspector}, DiffProfile{.mode = DiffViewMode::Inline}),
            builtIn("focus", {.inspectorHidden = true, .diff = DiffPosition::Tabbed})};

        m_dock.setPresetResolver([this](const QString& id) -> std::optional<DockLayout>
        {
            const auto* preset = findPreset(id);
            return preset ? preset->sections.dock : std::nullopt;
        });
        connect(&m_dock, &DockLayoutViewModel::layoutEdited, this, [this]
        {
            if (!workspaceScoped() || m_workspace.readOnly) return; // a newer layout is never overwritten by an edit
            m_workspace.sections.dock = m_dock.layout();
            commitWorkspace({names::kDock});
        });
        connect(&m_fallbackRegistry, &ContextActionRegistry::layoutsChanged, this, &LayoutCoordinator::notifyToolbar);
        m_shownToolbar = toolbarProfile();
    }

    const ContextActionRegistry& LayoutCoordinator::registry() const
    {
        return m_registry ? *m_registry : m_fallbackRegistry;
    }

    ContextActionRegistry& LayoutCoordinator::registry() { return m_registry ? *m_registry : m_fallbackRegistry; }

    void LayoutCoordinator::setRegistry(ContextActionRegistry* registry)
    {
        if (m_registry) disconnect(m_registry, nullptr, this, nullptr);
        m_registry = registry;
        if (registry)
            connect(registry, &ContextActionRegistry::layoutsChanged, this, &LayoutCoordinator::notifyToolbar);
        // Decoded with the previous registry: decode the workspace toolbar again with the actions of this one.
        if (m_workspace.sections.toolbar)
            m_workspace.sections.toolbar = decodeToolbar(m_workspace.sections.raw.value(names::kToolbar), this->registry());
        notifyToolbar();
    }

    void LayoutCoordinator::notifyToolbar()
    {
        auto shown = toolbarProfile();
        if (shown == m_shownToolbar) return;
        m_shownToolbar = std::move(shown);
        emit toolbarChanged();
    }

    void LayoutCoordinator::setStore(settings::ports::ISettingsStore* store)
    {
        m_store = store;
        loadCatalog();
        DockLayout global;
        if (store)
        {
            const auto stored = store->get(layoutKey);
            if (stored && !*stored)
            {
                // First start: the dock of the default preset; the other sections wait for an explicit restore.
                const auto* preset = findPreset(m_defaultPreset);
                global = preset && preset->sections.dock ? *preset->sections.dock : DockLayout{};
            }
            else if (stored) global = decodeDock(readJson(*stored)).value_or(DockLayout{});
        }
        m_dock.setStore(store, global);
        emit presetsChanged();
    }

    void LayoutCoordinator::loadCatalog()
    {
        m_custom.clear();
        m_hiddenEntries = {};
        m_defaultPreset = QStringLiteral("classic");
        m_catalogWritable = true;
        if (!m_store) return;
        const auto stored = m_store->get(presetKey);
        m_catalogWritable = stored.has_value();
        if (!stored || !*stored) return;
        const auto doc = readJson(*stored);
        const int version = doc.value(QStringLiteral("version")).toInt();
        m_catalogWritable = version <= catalogVersion;
        if (version != 1 && version != catalogVersion) return;
        for (const auto& item : doc.value(QStringLiteral("presets")).toArray())
        {
            const auto entry = item.toObject();
            const auto id = entry.value(QStringLiteral("id")).toString();
            const auto name = entry.value(QStringLiteral("name")).toString().trimmed();
            if (m_custom.size() >= presetLimit || !id.startsWith(QLatin1String("custom/")) || name.isEmpty()
                || name.size() > 64 || findPreset(id))
            {
                m_hiddenEntries.append(entry);
                continue;
            }
            // 6.2 entries hold only the dock, as `layout`.
            const auto sections = version == 1
                ? QJsonObject{{names::kDock, entry.value(QStringLiteral("layout"))}}
                : entry.value(QStringLiteral("sections")).toObject();
            m_custom.push_back({id, name, decodeSections(sections, registry()), entry, false});
        }
        const auto id = doc.value(QStringLiteral("default")).toString();
        if (const auto* preset = findPreset(id); preset && preset->sections.applicable()) m_defaultPreset = id;
    }

    bool LayoutCoordinator::writeCatalog(const std::vector<Preset>& custom, const QString& defaultId)
    {
        if (!m_catalogWritable) return false;
        QJsonArray entries;
        for (const auto& p : custom)
        {
            auto entry = p.entry;
            entry.remove(QStringLiteral("layout"));
            entry.insert(QStringLiteral("id"), p.id);
            entry.insert(QStringLiteral("name"), p.name);
            entry.insert(QStringLiteral("sections"), p.sections.raw);
            entries.append(entry);
        }
        for (const auto& hidden : m_hiddenEntries) entries.append(hidden);
        const QJsonObject doc{{QStringLiteral("version"), catalogVersion}, {QStringLiteral("default"), defaultId},
                              {QStringLiteral("presets"), entries}};
        return !m_store || m_store->set(presetKey, QJsonDocument(doc).toJson(QJsonDocument::Compact).toStdString()).has_value();
    }

    const LayoutCoordinator::Preset* LayoutCoordinator::findPreset(const QString& id) const
    {
        for (const auto& preset : m_builtIn)
            if (preset.id == id) return &preset;
        for (const auto& preset : m_custom)
            if (preset.id == id) return &preset;
        return nullptr;
    }

    QVariantList LayoutCoordinator::presets() const
    {
        QVariantList result;
        const auto add = [&](const Preset& p)
        {
            result.push_back(QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name},
                                         {QStringLiteral("builtIn"), p.builtIn},
                                         {QStringLiteral("applicable"), p.sections.applicable()},
                                         {QStringLiteral("sections"), present(p.sections)}});
        };
        for (const auto& p : m_builtIn) add(p);
        for (const auto& p : m_custom) add(p);
        return result;
    }

    void LayoutCoordinator::setSettings(SettingsViewModel* settings)
    {
        if (m_settings == settings) return;
        if (m_settings) disconnect(m_settings, nullptr, this, nullptr);
        m_settings = settings;
        if (settings)
        {
            const auto refresh = [this] { refreshDiff(); };
            connect(settings, &SettingsViewModel::diffDefaultViewModeChanged, this, refresh);
            connect(settings, &SettingsViewModel::diffDefaultContextLinesChanged, this, refresh);
            connect(settings, &SettingsViewModel::diffWrapCodeChanged, this, refresh);
            connect(settings, &SettingsViewModel::diffWrapMarkdownChanged, this, refresh);
            connect(settings, &SettingsViewModel::diffMarkdownPreviewChanged, this, refresh);
            connect(settings, &SettingsViewModel::diffSvgPreviewChanged, this, refresh);
            connect(settings, &SettingsViewModel::diffSidebarSideChanged, this, refresh);
        }
        refreshDiff({}, true);
    }

    DiffProfile LayoutCoordinator::baseDiff() const
    {
        return profileFromSettings(m_settings ? m_settings->settings() : settings::bo::AppSettings{});
    }

    DiffProfile LayoutCoordinator::effectiveDiff() const
    {
        return resolve(baseDiff(), m_workspace.sections.diff.value_or(DiffProfile{}));
    }

    QVariantMap LayoutCoordinator::diffProfile() const
    {
        const auto profile = effectiveDiff();
        QVariantMap result;
        for (const auto field : presentFields(profile)) result.insert(text(field), diffValue(profile, field));
        return result;
    }

    QStringList LayoutCoordinator::diffOverrides() const
    {
        QStringList result;
        if (m_workspace.sections.diff)
            for (const auto field : presentFields(*m_workspace.sections.diff)) result << text(field);
        return result;
    }

    QVariantList LayoutCoordinator::toolbarProfile() const
    {
        if (m_workspace.sections.toolbar) return *m_workspace.sections.toolbar;
        return registry().editorLayout(names::kToolbar);
    }

    QVariantList LayoutCoordinator::toolbarItems() const
    {
        return registry().normalize(names::kToolbar, toolbarProfile(), false);
    }

    void LayoutCoordinator::setSaveError(const QString& message)
    {
        if (m_saveError == message) return;
        m_saveError = message;
        emit saveErrorChanged();
    }

    void LayoutCoordinator::showWorkspaceDock()
    {
        if (!workspaceScoped()) m_dock.setScope(false, m_dock.global());
        else if (m_workspace.readOnly) m_dock.setScope(true, DockLayout{});
        else if (m_workspace.sections.dock) m_dock.setScope(true, *m_workspace.sections.dock);
        // A stored dock this version cannot read shows Classic, as in 6.2.
        else if (m_workspace.sections.stores(names::kDock)) m_dock.setScope(true, DockLayout{});
        else m_dock.setScope(true, m_dock.global());
    }

    void LayoutCoordinator::setWorkspace(const QString& id, const QString& name, const QJsonValue& layout,
                                         const QJsonValue& legacyDock)
    {
        m_workspaceId = id;
        m_workspaceName = id.isEmpty() ? QString() : name;
        m_workspace = id.isEmpty() ? WorkspaceLayout{} : decodeWorkspaceLayout(layout, legacyDock, registry());
        showWorkspaceDock();
        emit scopeChanged();
        emit overridesChanged();
        notifyToolbar();
        // A mode chosen on the fly in the previous session must not survive: reinitialize every field.
        refreshDiff({}, true);
    }

    void LayoutCoordinator::commitWorkspace(const QSet<QString>& modified, const QSet<QString>& removed)
    {
        // Every change starts from the object already queued (raw is kept up to date), so two edits before the
        // same write are both saved.
        m_workspace.sections.raw = encodeSections(m_workspace.sections, modified, removed);
        emit overridesChanged();
        emit workspaceLayoutChanged(m_workspaceId, wrapSections(m_workspace.sections.raw));
    }

    void LayoutCoordinator::refreshDiff(const QStringList& forced, const bool all)
    {
        const auto next = effectiveDiff();
        QStringList fields;
        for (const auto field : changedFields(m_pushed, next)) fields << text(field);
        if (all)
            for (const auto field : presentFields(next)) fields << text(field);
        for (const auto& field : forced) fields << field;
        fields.removeDuplicates();
        const bool changed = next != m_pushed;
        m_pushed = next;
        if (changed) emit diffProfileChanged();
        // Without settings the viewers keep their own defaults (as before the coordinator existed).
        if (!m_settings || fields.isEmpty()) return;
        pushToViewers(next, fields);
        emit diffFieldsChanged(fields);
    }

    void LayoutCoordinator::pushToViewers(const DiffProfile& p, const QStringList& fields)
    {
        for (DiffViewModel* vm : {&m_viewer, &m_commitViewer})
        {
            if (fields.contains(text(kDiffContextLines)) && p.contextLines) vm->setDefaultContextLines(*p.contextLines);
            if (fields.contains(text(kDiffMode)) && p.mode) vm->setDefaultViewMode(text(settings::bo::toCode(*p.mode)));
            if ((fields.contains(text(kDiffWrapCode)) || fields.contains(text(kDiffWrapMarkdown))) && p.wrapCode
                && p.wrapMarkdown)
                vm->setDefaultWrap(*p.wrapCode, *p.wrapMarkdown);
            if (fields.contains(text(kDiffMarkdownPreview)) && p.markdownPreview)
                vm->setDefaultMarkdownRendered(*p.markdownPreview);
            if (fields.contains(text(kDiffSvgPreview)) && p.svgPreview)
                vm->setDefaultRichPreviewRendered(*p.svgPreview);
        }
    }

    LayoutCoordinator::Plan LayoutCoordinator::prepare(const QString& id, const QStringList& sections) const
    {
        Plan plan;
        plan.workspace = workspaceScoped();
        const auto* preset = findPreset(id);
        if (!preset)
        {
            plan.reason = tr("This preset no longer exists.");
            return plan;
        }
        if (!preset->sections.applicable())
        {
            plan.reason = tr("This preset was saved by a newer version of GitFlux.");
            return plan;
        }
        if (plan.workspace && m_workspace.readOnly)
        {
            plan.reason = tr("This workspace layout was saved by a newer version of GitFlux.");
            return plan;
        }
        const auto wanted = [&](const QString& section) { return sections.isEmpty() || sections.contains(section); };
        const auto exclude = [&](const QString& section, const QString& reason)
        {
            plan.excluded.push_back(QVariantMap{{QStringLiteral("section"), section}, {QStringLiteral("reason"), reason}});
        };

        if (preset->sections.dock && wanted(names::kDock))
        {
            if (m_dock.locked()) exclude(names::kDock, tr("The layout is locked."));
            else if (m_dock.diffSidebar()) exclude(names::kDock, tr("Close the file history to change the panels."));
            else
            {
                plan.dock = preset->sections.dock;
                plan.sections << names::kDock;
                dockChanges(m_dock.layout(), *plan.dock, plan.changes);
                if (plan.workspace && !m_workspace.sections.dock && m_dock.layout() == *plan.dock)
                    plan.changes.push_back(change(names::kDock, QStringLiteral("layout"), QStringLiteral("pin"), {}, {}));
            }
        }

        if (preset->sections.diff && wanted(names::kDiff))
        {
            const auto& set = *preset->sections.diff;
            plan.diff = set;
            plan.sections << names::kDiff;
            const auto current = effectiveDiff();
            const auto workspaceDiff = m_workspace.sections.diff.value_or(DiffProfile{});
            const auto next = plan.workspace ? resolve(baseDiff(), resolve(workspaceDiff, set)) : resolve(baseDiff(), set);
            const auto inherited = presentFields(workspaceDiff);
            for (const auto field : presentFields(set))
            {
                const auto name = text(field);
                plan.forced << name;
                const auto from = diffValue(current, field);
                const auto to = diffValue(next, field);
                if (from != to) plan.changes.push_back(change(names::kDiff, name, QStringLiteral("change"), from, to));
                else if (plan.workspace && std::ranges::find(inherited, field) == inherited.end())
                    plan.changes.push_back(change(names::kDiff, name, QStringLiteral("pin"), from, to));
                // The open diff follows a forced field even when the preference does not change.
                for (const DiffViewModel* vm : {&m_viewer, &m_commitViewer})
                {
                    const auto shown = viewerValue(*vm, field);
                    if (shown.isValid() && shown != to)
                    {
                        plan.changes.push_back(change(names::kDiff, name, QStringLiteral("viewer"), shown, to));
                        break;
                    }
                }
            }
        }

        if (preset->sections.toolbar && wanted(names::kToolbar))
        {
            std::optional<ContextActionRegistry::PreparedLayout> prepared;
            QString failure;
            if (!plan.workspace)
            {
                if (auto result = registry().prepareLayout(names::kToolbar, *preset->sections.toolbar)) prepared = *result;
                else failure = result.error();
            }
            if (!failure.isEmpty()) exclude(names::kToolbar, failure);
            else
            {
                plan.toolbar = preset->sections.toolbar;
                plan.preparedToolbar = prepared;
                plan.sections << names::kToolbar;
                const auto visible = [&](const QVariantList& rows)
                {
                    QStringList ids;
                    for (const auto& row : registry().normalize(names::kToolbar, rows, false))
                    {
                        const auto map = row.toMap();
                        ids << (map.value(QStringLiteral("kind")) == QLatin1String("action")
                                    ? map.value(QStringLiteral("id")).toString() : map.value(QStringLiteral("kind")).toString());
                    }
                    return ids;
                };
                const auto from = visible(toolbarProfile());
                const auto to = visible(*plan.toolbar);
                if (toolbarProfile() != *plan.toolbar)
                    plan.changes.push_back(change(names::kToolbar, QStringLiteral("items"), QStringLiteral("change"), from, to));
                else if (plan.workspace && !m_workspace.sections.toolbar)
                    plan.changes.push_back(change(names::kToolbar, QStringLiteral("items"), QStringLiteral("pin"), from, to));
            }
        }

        if (plan.sections.isEmpty())
            plan.reason = plan.excluded.isEmpty() ? tr("Choose at least one part of the preset.")
                                                  : plan.excluded.first().toMap().value(QStringLiteral("reason")).toString();
        return plan;
    }

    QVariantMap LayoutCoordinator::preview(const QString& id, const QStringList& sections) const
    {
        const auto plan = prepare(id, sections);
        return {{QStringLiteral("ok"), plan.reason.isEmpty()}, {QStringLiteral("reason"), plan.reason},
                {QStringLiteral("workspace"), plan.workspace}, {QStringLiteral("target"), m_workspaceName},
                {QStringLiteral("sections"), plan.sections}, {QStringLiteral("excluded"), plan.excluded},
                {QStringLiteral("changes"), plan.changes}};
    }

    bool LayoutCoordinator::apply(const QString& id, const QStringList& sections)
    {
        const auto plan = prepare(id, sections);
        if (!plan.reason.isEmpty()) return false;
        if (plan.workspace)
        {
            QSet<QString> modified;
            if (plan.dock)
            {
                m_workspace.sections.dock = plan.dock;
                m_dock.showLayout(*plan.dock);
                modified << names::kDock;
            }
            if (plan.diff)
            {
                m_workspace.sections.diff = resolve(m_workspace.sections.diff.value_or(DiffProfile{}), *plan.diff);
                modified << names::kDiff;
            }
            if (plan.toolbar)
            {
                m_workspace.sections.toolbar = plan.toolbar;
                modified << names::kToolbar;
            }
            commitWorkspace(modified);
            notifyToolbar();
        }
        else
        {
            // Every section in one transaction; the ViewModels follow only once it is stored.
            std::vector<settings::ports::SettingEntry> entries;
            if (plan.dock)
                entries.emplace_back(layoutKey,
                    QJsonDocument(encodeDock(*plan.dock)).toJson(QJsonDocument::Compact).toStdString());
            if (plan.diff)
                for (auto& entry : settings::bl::SettingsService::diffEntries(*plan.diff)) entries.push_back(std::move(entry));
            if (plan.preparedToolbar) entries.emplace_back(plan.preparedToolbar->key, plan.preparedToolbar->data);
            if (m_store && !m_store->setMany(entries))
            {
                setSaveError(applyError());
                return false;
            }
            if (plan.dock) m_dock.adoptGlobal(*plan.dock);
            if (plan.diff && m_settings) m_settings->adoptDiff(*plan.diff);
            if (plan.preparedToolbar) registry().adopt(plan.preparedToolbar->profiles);
        }
        refreshDiff(plan.forced);
        if (m_saveError == applyError()) setSaveError({});
        return true;
    }

    QString LayoutCoordinator::applyError() { return tr("Could not apply the preset. Nothing was changed."); }

    void LayoutCoordinator::retrySave()
    {
        if (m_saveError == applyError()) setSaveError({});
        emit saveRequested();
    }

    bool LayoutCoordinator::savePreset(const QString& input, const QStringList& sections)
    {
        const QString name = input.trimmed();
        if (name.isEmpty() || name.size() > 64 || m_custom.size() >= presetLimit) return false;
        for (const auto& preset : m_custom)
            if (name.compare(preset.name, Qt::CaseInsensitive) == 0) return false;
        const auto wanted = [&](const QString& section) { return sections.isEmpty() || sections.contains(section); };
        LayoutSections captured;
        if (wanted(names::kDock))
        {
            if (m_dock.diffSidebar()) return false; // the file history arrangement is temporary
            captured.dock = m_dock.captured();
        }
        // The session's profile, never the viewer state (blame, whole file chosen for one file).
        if (wanted(names::kDiff)) captured.diff = effectiveDiff();
        if (wanted(names::kToolbar)) captured.toolbar = toolbarProfile();
        if (!captured.applicable()) return false;
        captured.raw = encodeSections(captured, QSet<QString>(allSections.begin(), allSections.end()));
        auto custom = m_custom;
        custom.push_back({QStringLiteral("custom/") + QUuid::createUuid().toString(QUuid::WithoutBraces), name,
                          captured, {}, false});
        if (!writeCatalog(custom, m_defaultPreset)) return false;
        m_custom = std::move(custom);
        emit presetsChanged();
        return true;
    }

    bool LayoutCoordinator::removePreset(const QString& id)
    {
        auto custom = m_custom;
        if (std::erase_if(custom, [&](const Preset& p) { return p.id == id; }) == 0) return false;
        const auto defaultId = id == m_defaultPreset ? QStringLiteral("classic") : m_defaultPreset;
        if (!writeCatalog(custom, defaultId)) return false;
        m_custom = std::move(custom);
        m_defaultPreset = defaultId;
        emit presetsChanged();
        return true;
    }

    bool LayoutCoordinator::setDefaultPreset(const QString& id)
    {
        const auto* preset = findPreset(id);
        if (!preset || !preset->sections.applicable() || !writeCatalog(m_custom, id)) return false;
        m_defaultPreset = id;
        emit presetsChanged();
        return true;
    }

    void LayoutCoordinator::restoreDefault()
    {
        if (workspaceScoped()) useShared();
        else apply(m_defaultPreset);
    }

    void LayoutCoordinator::useShared()
    {
        if (!workspaceScoped()) return;
        m_workspace = {};
        showWorkspaceDock();
        emit scopeChanged();
        emit overridesChanged();
        notifyToolbar();
        emit workspaceLayoutChanged(m_workspaceId, QJsonValue(QJsonValue::Null));
        refreshDiff();
    }

    void LayoutCoordinator::resetSection(const QString& section)
    {
        if (!workspaceScoped() || m_workspace.readOnly || !allSections.contains(section)) return;
        if (section == names::kDock) m_workspace.sections.dock.reset();
        if (section == names::kDiff) m_workspace.sections.diff.reset();
        if (section == names::kToolbar) m_workspace.sections.toolbar.reset();
        commitWorkspace({}, {section});
        if (section == names::kDock) showWorkspaceDock();
        if (section == names::kToolbar) notifyToolbar();
        if (section == names::kDiff) refreshDiff();
    }

    QVariantList LayoutCoordinator::layoutDiagram(const QString& preset, const QString& panel,
                                                  const QString& destination) const
    {
        return m_dock.layoutDiagram(preset, panel, destination);
    }
} // namespace gf::desktop
