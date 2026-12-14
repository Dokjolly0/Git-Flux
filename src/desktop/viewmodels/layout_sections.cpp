#include "desktop/viewmodels/layout_sections.hpp"

#include "core/modules/session/bo/session_layout.hpp"
#include "core/modules/settings/bo/app_settings.hpp"
#include "desktop/qml/context_action_registry.hpp"

#include <QJsonArray>

#include <algorithm>
#include <array>

namespace gf::desktop
{
    namespace
    {
        using namespace layouts::bo;
        constexpr int sectionVersion = 1;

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

        QString key(const std::string_view name) { return QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size())); }

        std::optional<bool> readBool(const QJsonObject& o, const std::string_view name)
        {
            const auto value = o.value(key(name));
            return value.isBool() ? std::optional<bool>(value.toBool()) : std::nullopt;
        }

        bool readable(const QJsonValue& value)
        {
            return value.isObject() && value.toObject().value(QStringLiteral("version")).toInt(-1) == sectionVersion;
        }
    }

    QJsonObject encodeDock(const DockLayout& layout)
    {
        return {{QStringLiteral("version"), sectionVersion},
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

    std::optional<DockLayout> decodeDock(const QJsonValue& value)
    {
        if (!readable(value)) return std::nullopt;
        const auto o = value.toObject();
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

    QJsonObject encodeDiff(const DiffProfile& p, QJsonObject over)
    {
        // Fields the profile no longer sets must not survive from the stored object.
        for (const auto name : {kDiffMode, kDiffContextLines, kDiffWrapCode, kDiffWrapMarkdown, kDiffMarkdownPreview,
                                kDiffSvgPreview, kDiffSidebarSide})
            over.remove(key(name));
        over.insert(QStringLiteral("version"), sectionVersion);
        if (p.mode)
        {
            const auto code = settings::bo::toCode(*p.mode);
            over.insert(key(kDiffMode), QString::fromLatin1(code.data(), static_cast<qsizetype>(code.size())));
        }
        if (p.contextLines) over.insert(key(kDiffContextLines), settings::bo::clampDiffContextLines(*p.contextLines));
        if (p.wrapCode) over.insert(key(kDiffWrapCode), *p.wrapCode);
        if (p.wrapMarkdown) over.insert(key(kDiffWrapMarkdown), *p.wrapMarkdown);
        if (p.markdownPreview) over.insert(key(kDiffMarkdownPreview), *p.markdownPreview);
        if (p.svgPreview) over.insert(key(kDiffSvgPreview), *p.svgPreview);
        if (p.sidebarOnRight)
            over.insert(key(kDiffSidebarSide), *p.sidebarOnRight ? QStringLiteral("right") : QStringLiteral("left"));
        return over;
    }

    std::optional<DiffProfile> decodeDiff(const QJsonValue& value)
    {
        if (!readable(value)) return std::nullopt;
        const auto o = value.toObject();
        DiffProfile p;
        p.mode = settings::bo::parseDiffViewMode(o.value(key(kDiffMode)).toString().toStdString());
        if (const auto lines = o.value(key(kDiffContextLines)); lines.isDouble())
            p.contextLines = settings::bo::clampDiffContextLines(lines.toInt());
        p.wrapCode = readBool(o, kDiffWrapCode);
        p.wrapMarkdown = readBool(o, kDiffWrapMarkdown);
        p.markdownPreview = readBool(o, kDiffMarkdownPreview);
        p.svgPreview = readBool(o, kDiffSvgPreview);
        const auto side = o.value(key(kDiffSidebarSide)).toString();
        if (side == QLatin1String("left") || side == QLatin1String("right")) p.sidebarOnRight = side == QLatin1String("right");
        if (p.empty()) return std::nullopt;
        return p;
    }

    std::optional<QVariantList> decodeToolbar(const QJsonValue& value, const ContextActionRegistry& registry)
    {
        if (!readable(value)) return std::nullopt;
        const auto items = value.toObject().value(QStringLiteral("items"));
        if (!items.isArray()) return std::nullopt;
        return registry.normalize(layout_sections::kToolbar, items.toArray().toVariantList(), true);
    }

    LayoutSections decodeSections(const QJsonObject& sections, const ContextActionRegistry& registry)
    {
        LayoutSections result;
        result.raw = sections;
        result.dock = decodeDock(sections.value(layout_sections::kDock));
        result.diff = decodeDiff(sections.value(layout_sections::kDiff));
        result.toolbar = decodeToolbar(sections.value(layout_sections::kToolbar), registry);
        return result;
    }

    QJsonObject encodeSections(const LayoutSections& model, const QSet<QString>& modified, const QSet<QString>& removed)
    {
        QJsonObject result = model.raw;
        for (const auto& name : removed) result.remove(name);
        for (const auto& name : modified)
        {
            const auto stored = result.value(name);
            // A stored section of an unknown version is replaced as a whole: its fields cannot be interpreted.
            QJsonObject over = readable(stored) ? stored.toObject() : QJsonObject{};
            if (name == layout_sections::kDock && model.dock)
            {
                const auto encoded = encodeDock(*model.dock);
                for (auto it = encoded.begin(); it != encoded.end(); ++it) over.insert(it.key(), it.value());
                result.insert(name, over);
            }
            else if (name == layout_sections::kDiff && model.diff && !model.diff->empty())
                result.insert(name, encodeDiff(*model.diff, over));
            else if (name == layout_sections::kToolbar && model.toolbar)
            {
                over.insert(QStringLiteral("version"), sectionVersion);
                over.insert(QStringLiteral("items"), QJsonArray::fromVariantList(*model.toolbar));
                result.insert(name, over);
            }
            else result.remove(name);
        }
        return result;
    }

    QJsonObject wrapSections(const QJsonObject& sections)
    {
        return {{QStringLiteral("version"), layout_sections::kLayoutVersion}, {QStringLiteral("sections"), sections}};
    }

    WorkspaceLayout decodeWorkspaceLayout(const QJsonValue& layout, const QJsonValue& legacyDock,
                                          const ContextActionRegistry& registry)
    {
        WorkspaceLayout result;
        if (layout.isObject())
        {
            const auto object = layout.toObject();
            const int version = object.value(QStringLiteral("version")).toInt(-1);
            if (version > layout_sections::kLayoutVersion)
            {
                result.readOnly = true;
                result.original = layout;
                return result;
            }
            if (version == layout_sections::kLayoutVersion)
                result.sections = decodeSections(object.value(QStringLiteral("sections")).toObject(), registry);
            return result; // anything else is unreadable: the workspace inherits until it is edited
        }
        if (!legacyDock.isUndefined() && !legacyDock.isNull())
            result.sections = decodeSections(QJsonObject{{layout_sections::kDock, legacyDock}}, registry);
        return result;
    }
} // namespace gf::desktop
