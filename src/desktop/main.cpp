#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QIcon>
#include <QLibraryInfo>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QQmlApplicationEngine>
#include <QQmlNetworkAccessManagerFactory>
#include <QQuickStyle>
#include <QQuickWindow>
#include <iostream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <initializer_list>
#include <string_view>

namespace
{
    void setupWindowsConsole(bool forceNewConsole = false)
    {
        bool attached = false;
        if (!forceNewConsole)
        {
            attached = (AttachConsole(ATTACH_PARENT_PROCESS) != 0);
        }
        if (!attached)
        {
            if (!AllocConsole())
            {
                return;
            }
        }

        FILE* fp = nullptr;
        freopen_s(&fp, "CONOUT$", "w", stdout);
        freopen_s(&fp, "CONOUT$", "w", stderr);
        freopen_s(&fp, "CONIN$", "r", stdin);

        std::cout.clear();
        std::cerr.clear();
        std::cin.clear();

        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
    }

    bool hasCliFlag(int argc, char* argv[], std::initializer_list<std::string_view> flags)
    {
        for (int i = 1; i < argc; ++i)
        {
            std::string_view arg = argv[i];
            for (auto flag : flags)
            {
                if (arg == flag)
                {
                    return true;
                }
            }
        }
        return false;
    }
} // namespace
#endif

namespace
{
    class RedirectNetworkAccessManagerFactory final : public QQmlNetworkAccessManagerFactory
    {
    public:
        QNetworkAccessManager* create(QObject* parent) override
        {
            auto* manager = new QNetworkAccessManager(parent);
            manager->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
            return manager;
        }
    };

#ifdef _WIN32
    void initWindowsConsoleFromArgs(int argc, char* argv[])
    {
        const bool wantsDebug = hasCliFlag(argc, argv, {"--debug", "-debug", "--console", "-console", "--verbose", "-v"});
        const bool wantsCliInfo = hasCliFlag(argc, argv, {"--help", "-h", "-?", "/?", "--version", "--test-startup"});

        if (wantsDebug)
        {
            setupWindowsConsole(false);
            qputenv("QT_ASSUME_STDERR_HAS_CONSOLE", "1");
            std::cout << "[DEBUG] Git Flux console logging enabled." << std::endl;
        }
        else if (wantsCliInfo && AttachConsole(ATTACH_PARENT_PROCESS))
        {
            FILE* fp = nullptr;
            freopen_s(&fp, "CONOUT$", "w", stdout);
            freopen_s(&fp, "CONOUT$", "w", stderr);
            std::cout.clear();
            std::cerr.clear();
        }
    }
#endif

    QString configureQtEnvironment()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("GitFlux"));
        QCoreApplication::setApplicationName(QStringLiteral("GitFlux"));
        // From project(GitFlux VERSION ...) in CMakeLists.txt; shown on the Home hub (Qt.application.version)
        QCoreApplication::setApplicationVersion(QStringLiteral(GF_APP_VERSION));
        QGuiApplication::setApplicationDisplayName(QStringLiteral("Git Flux"));
        // Set desktopFileName before constructing QGuiApplication so xdg-desktop-portal
        // registers the canonical "git-flux" app ID once instead of failing on a second registration.
        QGuiApplication::setDesktopFileName(QStringLiteral("git-flux"));

        // Ensure smooth, fluid scrolling across all Flickables, ListViews, and ScrollViews (Qt 6.6+ physics)
        if (qEnvironmentVariableIsEmpty("QT_QUICK_FLICKABLE_WHEEL_DECELERATION"))
        {
            qputenv("QT_QUICK_FLICKABLE_WHEEL_DECELERATION", "2500");
        }

        // Use "Basic" Qt Quick Controls style so custom backgrounds and contentItems in QML components are fully supported
        if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        {
            qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
        }
        QQuickStyle::setStyle(QStringLiteral("Basic"));

#ifdef _WIN32
        // Ensure Qt bin directory is in DLL search path before system PATH
        const QString qtBinPath = QLibraryInfo::path(QLibraryInfo::BinariesPath);
        if (!qtBinPath.isEmpty() && std::filesystem::exists(qtBinPath.toStdWString()))
        {
            SetDllDirectoryW(reinterpret_cast<LPCWSTR>(qtBinPath.utf16()));
        }
#endif

        // Ensure Qt plugins (e.g. platforms/qwindows.dll) and QML imports are found in dev environments
        const QString qtPluginsPath = QLibraryInfo::path(QLibraryInfo::PluginsPath);
        if (!qtPluginsPath.isEmpty())
        {
            QCoreApplication::addLibraryPath(qtPluginsPath);
            if (qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH"))
            {
                qputenv("QT_PLUGIN_PATH", qtPluginsPath.toLocal8Bit());
            }
        }

        const QString qtQmlPath = QLibraryInfo::path(QLibraryInfo::QmlImportsPath);
        if (!qtQmlPath.isEmpty() && qEnvironmentVariableIsEmpty("QML2_IMPORT_PATH"))
        {
            qputenv("QML2_IMPORT_PATH", qtQmlPath.toLocal8Bit());
        }
        return qtQmlPath;
    }

    QIcon resolveAppIcon()
    {
        for (const QString& candidate : {
                 QStringLiteral(":/qt/qml/GitFlux/Desktop/assets/logo.png"),
                 QStringLiteral("assets/logo.png"),
                 QStringLiteral("../assets/logo.png")
             })
        {
            if (QIcon icon(candidate); !icon.isNull())
            {
                return icon;
            }
        }
        return {};
    }

    struct CliOptions
    {
        bool debug = false;
        bool smokeTest = false;
        std::filesystem::path dbPath;
    };

    CliOptions parseCliOptions(const QGuiApplication& app)
    {
        QCommandLineParser parser;
        parser.setApplicationDescription(QStringLiteral("Git Flux — Modern local-first desktop Git client"));
        parser.addHelpOption();
        parser.addVersionOption();

        QCommandLineOption debugOption(
            QStringList() << QStringLiteral("debug") << QStringLiteral("console"),
            QStringLiteral("Enables debug console output and logs")
        );
        parser.addOption(debugOption);

        QCommandLineOption dbOption(
            QStringList() << QStringLiteral("d") << QStringLiteral("db"),
            QStringLiteral("Specifies SQLite database path"),
            QStringLiteral("path")
        );
        parser.addOption(dbOption);

        QCommandLineOption smokeTestOption(
            QStringLiteral("test-startup"),
            QStringLiteral("Verifies complete bootstrap and QML loading then exits immediately")
        );
        parser.addOption(smokeTestOption);

        parser.process(app);

        CliOptions opts;
        opts.debug = parser.isSet(debugOption);
        opts.smokeTest = parser.isSet(smokeTestOption);
        if (parser.isSet(dbOption))
        {
            opts.dbPath = gf::desktop::qStringToPath(parser.value(dbOption));
        }
        else if (opts.smokeTest)
        {
            opts.dbPath = ":memory:";
        }
        else
        {
            opts.dbPath = gf::desktop::AppBootstrap::defaultDatabasePath();
        }
        return opts;
    }

    void applyWindowIcons(const QQmlApplicationEngine& engine, const QIcon& appIcon)
    {
        if (appIcon.isNull())
        {
            return;
        }
        for (auto* rootObj : engine.rootObjects())
        {
            if (auto* win = qobject_cast<QQuickWindow*>(rootObj))
            {
                win->setIcon(appIcon);
            }
        }
    }
} // namespace

int main(int argc, char* argv[])
{
    gf::desktop::ui_utils::configureProcessAllocator();

    QElapsedTimer startupTimer;
    startupTimer.start();

#ifdef _WIN32
    initWindowsConsoleFromArgs(argc, argv);
#endif

    const QString qtQmlPath = configureQtEnvironment();

    QGuiApplication app(argc, argv);
    QGuiApplication::setPalette(gf::desktop::ThemeManager::darkPreset().toQPalette());

    const QIcon appIcon = resolveAppIcon();
    if (!appIcon.isNull())
    {
        app.setWindowIcon(appIcon);
    }

    const CliOptions cli = parseCliOptions(app);
#ifndef _WIN32
    if (cli.debug)
    {
        std::cout << "[DEBUG] Git Flux console logging enabled." << std::endl;
    }
#endif

    try
    {
        gf::desktop::AppBootstrap bootstrap(cli.dbPath);
        bootstrap.initialize();
        QObject::connect(&bootstrap.themeManager(), &gf::desktop::ThemeManager::themeChanged,
                         &app, [&bootstrap]()
                         {
                             QGuiApplication::setPalette(bootstrap.themeManager().currentQPalette());
                         });
        // initialize() already applied the persisted theme: sync the palette set above with it.
        QGuiApplication::setPalette(bootstrap.themeManager().currentQPalette());

        QQmlApplicationEngine engine;
        engine.setNetworkAccessManagerFactory(new RedirectNetworkAccessManagerFactory());
        bootstrap.registerWithQml(engine);

        if (!qtQmlPath.isEmpty())
        {
            engine.addImportPath(qtQmlPath);
        }

        const QUrl url(QStringLiteral("qrc:/qt/qml/GitFlux/Desktop/src/desktop/ui/qml/main.qml"));
        QObject::connect(
            &engine,
            &QQmlApplicationEngine::objectCreated,
            &app,
            [url](QObject* obj, const QUrl& objUrl)
            {
                if (!obj && url == objUrl)
                {
                    std::cerr << "Critical error: unable to load main QML file: "
                        << url.toString().toStdString() << std::endl;
                    QCoreApplication::exit(-1);
                }
            },
            Qt::QueuedConnection
        );

        engine.load(url);

        if (engine.rootObjects().isEmpty())
        {
            std::cerr << "Error: no QML root objects loaded." << std::endl;
            return 1;
        }

        applyWindowIcons(engine, appIcon);

        if (cli.smokeTest)
        {
            std::cout << "[SMOKE_TEST] Git Flux bootstrap & QML engine initialized successfully." << std::endl;
            return 0;
        }

        // Proof of life for the debug console: from here on it only shows warnings, which may never come
        if (cli.debug)
        {
            std::cout << "[DEBUG] Main window loaded in " << startupTimer.elapsed() << " ms"
                << (cli.dbPath.empty() ? std::string() : " (database: " + gf::core::pathToUtf8(cli.dbPath) + ")")
                << ". Warnings and logs follow; close the window or press Ctrl+C to stop." << std::endl;
        }

        const int exitCode = app.exec();
        if (cli.debug)
        {
            std::cout << "[DEBUG] Git Flux exited with code " << exitCode << "." << std::endl;
        }
        return exitCode;
    }
    catch (const std::exception& ex)
    {
        std::cerr << "Fatal error starting Git Flux: " << ex.what() << std::endl;
        return 1;
    }
}
