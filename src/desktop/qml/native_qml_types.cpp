#include "desktop/qml/native_qml_types.hpp"

#include "desktop/qml/circular_avatar_mask_item.hpp"
#include "desktop/qml/commit_graph_routes_item.hpp"
#include "desktop/qml/context_action_registry.hpp"
#include "desktop/qml/flux_icon_catalog.hpp"
#include "desktop/qml/flux_shortcut_catalog.hpp"
#include "desktop/qml/smooth_scroll_registry.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/viewmodels/dock_layout_viewmodel.hpp"

#include <QQmlEngine>

namespace gf::desktop
{
    namespace
    {
        constexpr const char* kUri = "GitFlux.Native";

        template <typename T>
        void registerSingleton(const char* name)
        {
            qmlRegisterSingletonType<T>(kUri, 1, 0, name, [](QQmlEngine*, QJSEngine*) -> QObject* { return new T(); });
        }
    } // namespace

    void registerNativeQmlTypes()
    {
        static const bool registered = []
        {
            // The application shares its instance with the C++ layer (the toolbar profile belongs to the layouts).
            qmlRegisterSingletonType<ContextActionRegistry>(kUri, 1, 0, "ContextActions",
                [](QQmlEngine*, QJSEngine*) -> QObject*
                {
                    if (auto* registry = ContextActionRegistry::shared())
                    {
                        QQmlEngine::setObjectOwnership(registry, QQmlEngine::CppOwnership);
                        return registry;
                    }
                    return new ContextActionRegistry();
                });
            registerSingleton<FluxIconCatalog>("FluxIcons");
            registerSingleton<FluxShortcutCatalog>("FluxShortcuts");
            registerSingleton<QmlUiUtils>("UiUtils");
            registerSingleton<SmoothScrollRegistry>("SmoothScrollRegistry");
            qmlRegisterType<CommitGraphRoutesItem>(kUri, 1, 0, "CommitGraphRoutes");
            qmlRegisterType<DockLayoutViewModel>(kUri, 1, 0, "DockLayoutViewModel");
            qmlRegisterType<CircularAvatarMaskItem>(kUri, 1, 0, "CircularAvatarMask");
            qmlRegisterType<ModalOverlayWatcher>(kUri, 1, 0, "ModalOverlayWatcher");
            qmlRegisterModule(kUri, 1, 0);
            return true;
        }();
        (void)registered;
    }
} // namespace gf::desktop
