#pragma once

#include "desktop/qml/flux_icon_catalog.hpp"
#include "desktop/qml/native_qml_types.hpp"
#include "desktop/theme/flux_icon_provider.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QUrl>

#include <filesystem>

namespace gf::tests
{
    /// Creates the (offscreen) QGuiApplication used by the Qt unit tests, once.
    /// The application is destroyed by the Catch2 listener in viewmodels_unit_tests.cpp.
    inline void ensureQtApp()
    {
        if (QCoreApplication::instance())
        {
            return;
        }

        static int argc = 1;
        static char appName[] = "gf_viewmodels_tests";
        static char* argv[] = {appName, nullptr};

        if (qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH") && std::filesystem::exists("C:/Qt/6.6.2/msvc2019_64/plugins"))
        {
            qputenv("QT_PLUGIN_PATH", "C:/Qt/6.6.2/msvc2019_64/plugins");
        }
        if (qEnvironmentVariableIsEmpty("QML2_IMPORT_PATH") && std::filesystem::exists("C:/Qt/6.6.2/msvc2019_64/qml"))
        {
            qputenv("QML2_IMPORT_PATH", "C:/Qt/6.6.2/msvc2019_64/qml");
        }
        if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
#ifdef _WIN32
        // The offscreen platform looks for fonts in <Qt>/lib/fonts, which Qt no longer ships: without fonts every
        // text measures zero, and layout-dependent tests (text selection by drag, content height) fail.
        if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
        {
            const QByteArray windowsDir = qgetenv("WINDIR");
            const auto fontDir = std::filesystem::path(windowsDir.isEmpty() ? "C:/Windows" : windowsDir.toStdString())
                / "Fonts";
            if (std::filesystem::exists(fontDir))
            {
                qputenv("QT_QPA_FONTDIR", fontDir.generic_string().c_str());
            }
        }
#endif
        new QGuiApplication(argc, argv);

        // C++ helpers of the views (import GitFlux.Native); the tests load the QML from the source tree, so the
        // icons and the icon font come from there instead of the app resources
        gf::desktop::registerNativeQmlTypes();
        const auto icons = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "icons";
        gf::desktop::FluxIconCatalog::setIconBaseUrl(QUrl::fromLocalFile(QString::fromStdString(icons.string()) + '/'));
        gf::desktop::FluxIconProvider::registerIconFont(QString::fromStdString((icons / "lucide-icons.ttf").string()));
    }
} // namespace gf::tests
