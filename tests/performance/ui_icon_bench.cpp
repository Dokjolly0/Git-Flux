// UI icon benchmark: cost of the icon rendering paths and of the main window with them.
//
// One scenario per process (so caches and the allocator of a scenario never skew the next one):
//   gf_bench_ui_icons <scenario> [count] [qmlRoot]
// Prints one JSON line: {"scenario":..., "count":..., "createMs":..., "frameMs":..., "privateKiB":..., ...}
//
// Scenarios
//   emoji        N Text items showing emoji (the pre-Lucide approach)
//   mono         N single-color FluxIcon (IconImage path), 12 icon names, one theme color
//   iconimage    diagnostic: N bare IconImage (no FluxIcon wrapper)
//   mono-shared-theme  diagnostic: N FluxIcon sharing one FluxTheme
//   mono-colors  N single-color FluxIcon, each with its own color
//   duo          N two-color FluxIcon (image provider), 6 icon names, one color pair
//   duo-colors   N two-color FluxIcon, each with its own color pair (provider cache misses)
//   provider     recolor + render of the 6 two-color SVGs, N rounds (no QML)
//   app          main.qml with AppBootstrap(":memory:") from `qmlRoot` (to compare QML trees)

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/theme/flux_icon_provider.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>

#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace
{
    struct Memory
    {
        double privateKiB = 0;
        double workingSetKiB = 0;
    };

    Memory processMemory()
    {
        Memory m;
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
        {
            m.privateKiB = static_cast<double>(pmc.PrivateUsage) / 1024.0;
            m.workingSetKiB = static_cast<double>(pmc.WorkingSetSize) / 1024.0;
        }
#else
        if (FILE* f = std::fopen("/proc/self/statm", "r"))
        {
            long size = 0, resident = 0, shared = 0;
            if (std::fscanf(f, "%ld %ld %ld", &size, &resident, &shared) == 3)
            {
                m.privateKiB = static_cast<double>(resident - shared) * 4.0;
                m.workingSetKiB = static_cast<double>(resident) * 4.0;
            }
            std::fclose(f);
        }
#endif
        return m;
    }

    bool waitUntil(const std::function<bool()>& condition, int timeoutMs = 10000)
    {
        QElapsedTimer timer;
        timer.start();
        while (!condition() && timer.elapsed() < timeoutMs)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
        return condition();
    }

    /// Waits for the next frame actually presented by `window`.
    bool waitFrame(QQuickWindow& window)
    {
        bool swapped = false;
        const auto c = QObject::connect(&window, &QQuickWindow::frameSwapped, [&]() { swapped = true; });
        window.requestUpdate();
        const bool ok = waitUntil([&]() { return swapped; });
        QObject::disconnect(c);
        return ok;
    }

    QString gridQml(const QString& scenario, int count)
    {
        // Icon names / emoji cycled through the grid (same variety for every scenario)
        const QString item = [&]() -> QString
        {
            if (scenario == QLatin1String("emoji"))
            {
                return QStringLiteral(R"(Text {
                    readonly property var glyphs: ["📁","🗂️","💼","✏️","🗑️","📋","⬇","⚡","⚙","🌿","📦","🔍"]
                    text: glyphs[index % glyphs.length]; font.pixelSize: 14; width: 16; height: 16 })");
            }
            if (scenario == QLatin1String("mono"))
            {
                return QStringLiteral(R"(FluxIcon {
                    readonly property var names: ["repository","group","workspace","edit","delete","copy","fetch","quick-open","settings","branch","stash","search"]
                    name: names[index % names.length]; size: 16; color: "#94A3B8" })");
            }
            if (scenario == QLatin1String("iconimage"))
            {
                // Diagnostic: the bare tinted image, without the FluxIcon wrapper
                return QStringLiteral(R"(IconImage {
                    readonly property var files: ["folder-git-2","folders","briefcase","pencil","trash-2","copy","cloud-download","zap","settings","git-branch","package","search"]
                    source: Qt.resolvedUrl("../icons/" + files[index % files.length] + ".svg")
                    sourceSize: Qt.size(16, 16); width: 16; height: 16; color: "#94A3B8" })");
            }
            if (scenario == QLatin1String("mono-shared-theme"))
            {
                // Diagnostic: FluxIcon receiving one shared theme instead of creating its own
                return QStringLiteral(R"(FluxIcon {
                    readonly property var names: ["repository","group","workspace","edit","delete","copy","fetch","quick-open","settings","branch","stash","search"]
                    theme: root.sharedTheme
                    name: names[index % names.length]; size: 16; color: "#94A3B8" })");
            }
            if (scenario == QLatin1String("provider-mono"))
            {
                // Prototype: single-color icon pre-tinted by the C++ provider, shared by the pixmap cache
                return QStringLiteral(R"(Image {
                    readonly property var files: ["folder-git-2","folders","briefcase","pencil","trash-2","copy","cloud-download","zap","settings","git-branch","package","search"]
                    source: "image://fluxicon/" + encodeURIComponent(Qt.resolvedUrl("../icons/" + files[index % files.length] + ".svg")) + "?p=%2394A3B8"
                    sourceSize: Qt.size(16, 16); width: 16; height: 16 })");
            }
            if (scenario == QLatin1String("lean"))
            {
                // Prototype: lightweight wrapper (no FluxTheme per icon, one Image, provider for every icon)
                return QStringLiteral(R"(LeanIcon {
                    readonly property var names: ["repository","group","workspace","edit","delete","copy","fetch","quick-open","settings","branch","stash","search"]
                    name: names[index % names.length]; size: 16; color: "#94A3B8" })");
            }
            if (scenario == QLatin1String("font"))
            {
                // Prototype: Lucide icon font (one Text per icon, glyphs shared through the font cache)
                return QStringLiteral(R"(Text {
                    readonly property var codes: [58383,58179,57446,57849,57742,57506,57485,57780,57688,57573,57645,57685]
                    text: String.fromCharCode(codes[index % codes.length])
                    font.family: lucideFont.name; font.pixelSize: 16; color: "#94A3B8"
                    width: 16; height: 16 })");
            }
            if (scenario == QLatin1String("mono-colors"))
            {
                return QStringLiteral(R"(FluxIcon {
                    readonly property var names: ["repository","group","workspace","edit","delete","copy","fetch","quick-open","settings","branch","stash","search"]
                    name: names[index % names.length]; size: 16; color: Qt.hsva((index % 360) / 360, 0.6, 0.9, 1) })");
            }
            if (scenario == QLatin1String("duo"))
            {
                return QStringLiteral(R"(FluxIcon {
                    readonly property var names: ["branch-create","file-added","file-deleted","success","error","warning"]
                    name: names[index % names.length]; size: 16; color: "#94A3B8"; accentColor: "#34D399" })");
            }
            // duo-colors
            return QStringLiteral(R"(FluxIcon {
                readonly property var names: ["branch-create","file-added","file-deleted","success","error","warning"]
                name: names[index % names.length]; size: 16; color: "#94A3B8"
                accentColor: Qt.hsva((index % 360) / 360, 0.7, 0.9, 1) })");
        }();

        return QStringLiteral(R"(
            import QtQuick
            import QtQuick.Controls.impl
            import "../themes"
            import "FluxIcons.js" as FluxIcons
            Item {
                id: root
                width: 1200; height: 800
                readonly property FluxTheme sharedTheme: FluxTheme {}
                // Only used by the "font" prototype (GF_BENCH_FONT = path of lucide.ttf)
                FontLoader { id: lucideFont; source: "%3" }
                readonly property bool fontReady: lucideFont.status === FontLoader.Ready && lucideFont.name.length > 0
                component LeanIcon: Image {
                    property string name: ""
                    property int size: 16
                    property color color: "#94A3B8"
                    property color accentColor: "transparent"
                    width: size; height: size
                    sourceSize: Qt.size(size, size)
                    source: name.length === 0 ? "" : ("image://fluxicon/" + encodeURIComponent(FluxIcons.url(name).toString())
                        + "?p=" + encodeURIComponent(color.toString())
                        + (accentColor.a > 0 ? "&a=" + encodeURIComponent(accentColor.toString()) : ""))
                }
                readonly property int total: %1
                // Count of icons whose image is loaded (Text items count as loaded)
                function readyCount() {
                    let n = 0;
                    for (let i = 0; i < rep.count; ++i) {
                        const it = rep.itemAt(i);
                        if (it && (it.status === undefined || it.status === 1)) ++n;
                    }
                    return n;
                }
                Flow {
                    anchors.fill: parent
                    spacing: 4
                    Repeater {
                        id: rep
                        model: root.total
                        delegate: %2
                    }
                }
            }
        )").arg(count).arg(item).arg(qEnvironmentVariableIsSet("GF_BENCH_FONT")
            ? QUrl::fromLocalFile(qEnvironmentVariable("GF_BENCH_FONT")).toString() : QString());
    }

    void printResult(const QString& scenario, int count, double createMs, double frameMs, const Memory& before,
                     const Memory& after, const QString& extra = {})
    {
        std::printf("{\"scenario\":\"%s\",\"count\":%d,\"createMs\":%.3f,\"frameMs\":%.3f,"
                    "\"privateKiB\":%.0f,\"workingSetKiB\":%.0f,\"deltaPrivateKiB\":%.0f,\"deltaWorkingSetKiB\":%.0f%s}\n",
                    scenario.toUtf8().constData(), count, createMs, frameMs, after.privateKiB, after.workingSetKiB,
                    after.privateKiB - before.privateKiB, after.workingSetKiB - before.workingSetKiB,
                    extra.toUtf8().constData());
        std::fflush(stdout);
    }

    int runGrid(const QString& scenario, int count, const QString& viewsDir)
    {
        QQmlEngine engine;
        gf::desktop::FluxIconProvider::install(engine);
        QQuickWindow window;
        window.resize(1200, 800);
        window.show();
        if (!waitFrame(window)) return 2; // first empty frame: GPU / scene graph warmed up

        const Memory before = processMemory();
        QElapsedTimer timer;
        timer.start();

        QQmlComponent component(&engine);
        component.setData(gridQml(scenario, count).toUtf8(), QUrl::fromLocalFile(viewsDir + QStringLiteral("/BenchGrid.qml")));
        if (!component.isReady())
        {
            std::fprintf(stderr, "%s\n", component.errorString().toUtf8().constData());
            return 3;
        }
        std::unique_ptr<QObject> object(component.create());
        auto* item = qobject_cast<QQuickItem*>(object.get());
        if (!item) return 4;
        item->setParentItem(window.contentItem());

        const bool ready = waitUntil([&]()
        {
            QVariant n;
            QMetaObject::invokeMethod(item, "readyCount", Q_RETURN_ARG(QVariant, n));
            return n.toInt() == count;
        });
        const double createMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        if (!ready) return 5;

        if (!waitFrame(window)) return 6;
        const double frameMs = static_cast<double>(timer.nsecsElapsed()) / 1e6 - createMs;
        QString extra;
        if (scenario == QLatin1String("font"))
        {
            // Proof that the glyphs come from the Lucide font and not from a fallback font
            extra = QStringLiteral(",\"fontReady\":%1").arg(item->property("fontReady").toBool() ? "true" : "false");
        }
        printResult(scenario, count, createMs, frameMs, before, processMemory(), extra);
        return 0;
    }

    int runProvider(int rounds, const QString& iconsDir)
    {
        const char* files[] = {"git-branch-plus.svg", "file-plus.svg", "file-minus.svg",
                               "circle-check.svg", "circle-x.svg", "triangle-alert.svg"};
        QList<QByteArray> sources;
        for (const char* f : files)
        {
            QFile file(iconsDir + QLatin1Char('/') + QLatin1String(f));
            if (!file.open(QIODevice::ReadOnly)) return 7;
            sources << file.readAll();
        }
        const Memory before = processMemory();
        QElapsedTimer timer;
        timer.start();
        qint64 recolorNs = 0;
        int rendered = 0;
        for (int r = 0; r < rounds; ++r)
        {
            for (const QByteArray& svg : sources)
            {
                QElapsedTimer t;
                t.start();
                const QByteArray colored = gf::desktop::FluxIconProvider::recolor(svg, QColor(0x94, 0xA3, 0xB8),
                                                                                  QColor::fromHsv((r * 7) % 360, 180, 230));
                recolorNs += t.nsecsElapsed();
                rendered += gf::desktop::FluxIconProvider::render(colored, QSize(32, 32)).isNull() ? 0 : 1;
            }
        }
        const double totalMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        const int icons = rounds * static_cast<int>(sources.size());
        printResult(QStringLiteral("provider"), icons, totalMs, 0.0, before, processMemory(),
                    QStringLiteral(",\"usPerIcon\":%1,\"recolorUsPerIcon\":%2,\"rendered\":%3")
                        .arg(totalMs * 1000.0 / icons, 0, 'f', 2)
                        .arg(static_cast<double>(recolorNs) / 1000.0 / icons, 0, 'f', 2)
                        .arg(rendered));
        return 0;
    }

    int runApp(const QString& qmlRoot)
    {
        const Memory before = processMemory();
        QElapsedTimer timer;
        timer.start();

        gf::desktop::AppBootstrap bootstrap(":memory:");
        bootstrap.initialize();
        QQmlApplicationEngine engine;
        bootstrap.registerWithQml(engine);
        engine.load(QUrl::fromLocalFile(qmlRoot + QStringLiteral("/main.qml")));
        if (engine.rootObjects().isEmpty()) return 8;
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
        if (!window) return 9;
        const double createMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        if (!waitFrame(*window)) return 10;
        const double frameMs = static_cast<double>(timer.nsecsElapsed()) / 1e6 - createMs;

        // Let pending image loads and bindings settle, then sample memory
        waitUntil([]() { return false; }, 300);
        printResult(QStringLiteral("app"), 1, createMs, frameMs, before, processMemory());
        return 0;
    }
} // namespace

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    const QString scenario = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("mono");
    const int count = argc > 2 ? QString::fromLocal8Bit(argv[2]).toInt() : 500;
    const QString qmlRoot = argc > 3
        ? QString::fromLocal8Bit(argv[3])
        : QString::fromStdString((std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
                                  / "src" / "desktop" / "ui" / "qml").string());

    if (scenario == QLatin1String("provider")) return runProvider(count, qmlRoot + QStringLiteral("/icons"));
    if (scenario == QLatin1String("app")) return runApp(qmlRoot);
    return runGrid(scenario, count, qmlRoot + QStringLiteral("/views"));
}
