#pragma once

#include <QCoreApplication>
#include <QGuiApplication>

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
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QGuiApplication(argc, argv);
    }
} // namespace gf::tests
