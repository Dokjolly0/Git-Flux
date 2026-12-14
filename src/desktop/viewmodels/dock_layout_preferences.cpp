#include "desktop/viewmodels/dock_layout_viewmodel.hpp"

#include "core/modules/session/bo/session_layout.hpp"
#include "core/modules/settings/ports/settings_store.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>

#include <algorithm>
#include <array>
#include <optional>

namespace gf::desktop
{
    namespace
    {
        using namespace layouts::bo;
        constexpr auto layoutKey = "layout.dock.global";
        constexpr auto presetKey = "layout.dock.presets";
        constexpr int version = 1;
        constexpr int presetLimit = 32;

        // Explicit tokens keep stored layouts compatible when enum declarations evolve.
        constexpr std::array terminals{"under", "top", "bottom", "tabs"};
        constexpr std::array diffs{"replace", "left", "right", "top", "bottom", "tabs"};
        constexpr std::array tools{"default", "tabs", "opposite"};

        template <typename Enum, std::size_t N>
        std::optional<Enum> readChoice(const QJsonObject& object, const QString& key,
                                       const std::array<const char*, N>& choices)
        {
            if (!object.contains(key)) return Enum{};
            const QString value = object.value(key).toString();
            const auto found = std::ranges::find_if(choices, [&](const char* name) { return value == QLatin1String(name); });
            if (found == choices.end()) return std::nullopt;
            return static_cast<Enum>(found - choices.begin());
        }

        QJsonObject encode(const DockLayout& layout)
        {
            return {{QStringLiteral("version"), version},
                    {QStringLiteral("inspectorLeft"), layout.inspectorLeft},
                    {QStringLiteral("inspectorHidden"), layout.inspectorHidden},
                    {QStringLiteral("locked"), layout.locked},
                    {QStringLiteral("terminal"), QLatin1String(terminals[static_cast<std::size_t>(layout.terminal)])},
                    {QStringLiteral("diff"), QLatin1String(diffs[static_cast<std::size_t>(layout.diff)])},
                    {QStringLiteral("staging"), QLatin1String(tools[static_cast<std::size_t>(layout.staging)])},
                    {QStringLiteral("operations"), QLatin1String(tools[static_cast<std::size_t>(layout.operations)])},
                    {QStringLiteral("inspectorWidth"), layout.inspectorWidth},
                    {QStringLiteral("terminalHeight"), layout.terminalHeight},
                    {QStringLiteral("auxiliaryWidth"), layout.auxiliaryWidth},
                    {QStringLiteral("diffWidth"), layout.diffWidth},
                    {QStringLiteral("diffHeight"), layout.diffHeight}};
        }

        std::optional<DockLayout> decode(const QJsonValue& value)
        {
            const auto o = value.toObject();
            if (o.value(QStringLiteral("version")).toInt(-1) != version) return std::nullopt;
            const auto t = readChoice<TerminalPosition>(o, QStringLiteral("terminal"), terminals);
            const auto diff = readChoice<DiffPosition>(o, QStringLiteral("diff"), diffs);
            const auto staging = readChoice<ToolPosition>(o, QStringLiteral("staging"), tools);
            const auto operations = readChoice<ToolPosition>(o, QStringLiteral("operations"), tools);
            if (!t || !diff || !staging || !operations) return std::nullopt;
            DockLayout layout;
            layout.terminal = *t;
            layout.diff = *diff;
            layout.staging = *staging;
            layout.operations = *operations;
            layout.inspectorLeft = o.value(QStringLiteral("inspectorLeft")).toBool();
            layout.inspectorHidden = !layout.inspectorHasTabs() && o.value(QStringLiteral("inspectorHidden")).toBool();
            layout.locked = o.value(QStringLiteral("locked")).toBool();
            const auto width = o.value(QStringLiteral("inspectorWidth")).toInt();
            const auto height = o.value(QStringLiteral("terminalHeight")).toInt();
            layout.inspectorWidth = width > 0 ? session::bo::clampInspectorWidth(width) : 0;
            layout.terminalHeight = height > 0 ? session::bo::clampTerminalHeight(height) : 0;
            layout.auxiliaryWidth = session::bo::clampInspectorWidth(o.value(QStringLiteral("auxiliaryWidth")).toInt(370));
            layout.diffWidth = std::clamp(o.value(QStringLiteral("diffWidth")).toInt(), 0, 10000);
            layout.diffHeight = std::clamp(o.value(QStringLiteral("diffHeight")).toInt(), 0, 10000);
            return layout;
        }

        QJsonObject readJson(const std::optional<std::string>& stored)
        {
            if (!stored || stored->size() > 128 * 1024) return {};
            return QJsonDocument::fromJson(QByteArray::fromStdString(*stored)).object();
        }
    }

    const DockLayoutViewModel::Preset* DockLayoutViewModel::findPreset(const QString& id) const
    {
        static const std::array builtIn{
            Preset{QStringLiteral("classic"), {}, {}},
            Preset{QStringLiteral("review"), {}, {.diff = DiffPosition::Right}},
            Preset{QStringLiteral("development"), {}, {.terminal = TerminalPosition::Bottom,
                .diff = DiffPosition::Tabbed, .staging = ToolPosition::WithInspector}},
            Preset{QStringLiteral("focus"), {}, {.inspectorHidden = true, .diff = DiffPosition::Tabbed}}
        };
        for (const auto& preset : builtIn)
            if (preset.id == id) return &preset;
        for (const auto& preset : m_custom)
            if (preset.id == id) return &preset;
        return nullptr;
    }

    QVariantList DockLayoutViewModel::presets() const
    {
        QVariantList result;
        for (const char* id : {"classic", "review", "development", "focus"})
            result.push_back(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(id)}});
        for (const auto& preset : m_custom)
            result.push_back(QVariantMap{{QStringLiteral("id"), preset.id}, {QStringLiteral("name"), preset.name}});
        return result;
    }

    void DockLayoutViewModel::setStore(settings::ports::ISettingsStore* store)
    {
        m_store = store;
        if (!store) return;
        const auto presets = store->get(presetKey);
        m_presetsWritable = presets.has_value();
        if (presets && *presets)
        {
            const auto doc = readJson(*presets);
            m_presetsWritable = doc.value(QStringLiteral("version")).toInt() <= version;
            if (doc.value(QStringLiteral("version")).toInt() == version)
            {
                const auto entries = doc.value(QStringLiteral("presets")).toArray();
                for (const auto& item : entries)
                {
                    if (m_custom.size() >= presetLimit) break;
                    const auto entry = item.toObject();
                    const auto id = entry.value(QStringLiteral("id")).toString();
                    const auto name = entry.value(QStringLiteral("name")).toString().trimmed();
                    if (!id.startsWith(QLatin1String("custom/")) || name.isEmpty() || name.size() > 64 || findPreset(id))
                        continue;
                    if (const auto layout = decode(entry.value(QStringLiteral("layout"))))
                        m_custom.push_back({id, name, *layout});
                }
                const auto id = doc.value(QStringLiteral("default")).toString();
                if (findPreset(id)) m_defaultPreset = id;
            }
        }
        const auto global = store->get(layoutKey);
        m_global = global && !*global ? findPreset(m_defaultPreset)->layout
            : global ? decode(readJson(*global)).value_or(DockLayout{}) : DockLayout{};
        replaceLayout(m_global);
        emit presetsChanged();
    }

    void DockLayoutViewModel::setWorkspace(const QString& id, const QJsonValue& saved)
    {
        m_workspaceId = id;
        const bool inherits = id.isEmpty() || saved.isUndefined() || saved.isNull();
        replaceLayout(inherits ? m_global : decode(saved).value_or(DockLayout{}));
        emit scopeChanged();
    }

    QJsonObject DockLayoutViewModel::snapshot() const { return encode(m_layout); }

    void DockLayoutViewModel::replaceLayout(const DockLayout& layout)
    {
        m_layout = layout;
        emit framesChanged();
        emit layoutReset();
    }

    void DockLayoutViewModel::edited(const bool inheritGlobal)
    {
        if (!workspaceScoped())
        {
            m_global = m_layout;
            m_globalDirty = true;
        }
        emit framesChanged();
        emit layoutEdited(inheritGlobal);
    }

    void DockLayoutViewModel::flushGlobal()
    {
        if (!m_globalDirty || !m_store) return;
        const auto data = QJsonDocument(encode(m_global)).toJson(QJsonDocument::Compact);
        if (m_store->set(layoutKey, data.toStdString()))
        {
            m_globalDirty = false;
            setSaveError({});
        }
        else setSaveError(tr("Could not save the panel layout."));
    }

    void DockLayoutViewModel::setSaveError(const QString& message)
    {
        if (m_saveError == message) return;
        m_saveError = message;
        emit saveErrorChanged();
    }

    bool DockLayoutViewModel::writePresets(const std::vector<Preset>& custom, const QString& defaultId)
    {
        if (!m_presetsWritable) return false;
        QJsonArray entries;
        for (const auto& p : custom)
            entries.append(QJsonObject{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name},
                                       {QStringLiteral("layout"), encode(p.layout)}});
        const QJsonObject doc{{QStringLiteral("version"), version}, {QStringLiteral("default"), defaultId},
                              {QStringLiteral("presets"), entries}};
        return !m_store || m_store->set(presetKey, QJsonDocument(doc).toJson(QJsonDocument::Compact).toStdString()).has_value();
    }

    bool DockLayoutViewModel::applyPreset(const QString& id)
    {
        const auto* preset = findPreset(id);
        if (!preset || m_diffSidebar || m_layout.locked) return false;
        replaceLayout(preset->layout);
        edited();
        return true;
    }

    bool DockLayoutViewModel::savePreset(const QString& input)
    {
        const QString name = input.trimmed();
        if (name.isEmpty() || name.size() > 64 || m_custom.size() >= presetLimit || m_diffSidebar) return false;
        for (const auto& preset : m_custom)
            if (name.compare(preset.name, Qt::CaseInsensitive) == 0) return false;
        auto custom = m_custom;
        const auto id = QStringLiteral("custom/") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto layout = m_layout;
        layout.locked = false;
        if (layout.inspectorWidth == 0) layout.inspectorWidth = m_inspectorWidth;
        if (layout.terminalHeight == 0) layout.terminalHeight = m_terminalHeight;
        custom.push_back({id, name, layout});
        if (!writePresets(custom, m_defaultPreset)) return false;
        m_custom = std::move(custom);
        emit presetsChanged();
        return true;
    }

    bool DockLayoutViewModel::removePreset(const QString& id)
    {
        auto custom = m_custom;
        if (std::erase_if(custom, [&](const Preset& p) { return p.id == id; }) == 0) return false;
        const auto defaultId = id == m_defaultPreset ? QStringLiteral("classic") : m_defaultPreset;
        if (!writePresets(custom, defaultId)) return false;
        m_custom = std::move(custom);
        m_defaultPreset = defaultId;
        emit presetsChanged();
        return true;
    }

    bool DockLayoutViewModel::setDefaultPreset(const QString& id)
    {
        if (!findPreset(id) || !writePresets(m_custom, id)) return false;
        m_defaultPreset = id;
        emit presetsChanged();
        return true;
    }

    void DockLayoutViewModel::restoreDefault()
    {
        if (m_layout.locked || m_diffSidebar) return;
        replaceLayout(workspaceScoped() ? m_global : findPreset(m_defaultPreset)->layout);
        edited(workspaceScoped());
    }
} // namespace gf::desktop
