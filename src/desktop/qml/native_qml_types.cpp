#include "desktop/qml/native_qml_types.hpp"

#include "desktop/qml/flux_icon_catalog.hpp"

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
            registerSingleton<FluxIconCatalog>("FluxIcons");
            qmlRegisterModule(kUri, 1, 0);
            return true;
        }();
        (void)registered;
    }
} // namespace gf::desktop
