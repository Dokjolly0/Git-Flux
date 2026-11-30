#include "support/viewmodel_test_prelude.hpp"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <set>

namespace
{
    std::filesystem::path qmlRootDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml";
    }

    struct Catalog
    {
        std::set<QString> names;
        std::map<QString, QString> files; // name -> svg file name (without extension)
    };

    Catalog loadCatalog(QQmlEngine& engine)
    {
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import "FluxIcons.js" as FluxIcons
            QtObject {
                function names() { return FluxIcons.names(); }
                function fileFor(n) { return FluxIcons.fileFor(n); }
            }
        )", QUrl::fromLocalFile(QString::fromStdString((qmlRootDir() / "views" / "CatalogProbe.qml").string())));
        INFO("QML errors: " << component.errorString().toStdString());
        REQUIRE(component.isReady());
        std::unique_ptr<QObject> probe(component.create());
        REQUIRE(probe != nullptr);

        QVariant namesVar;
        QMetaObject::invokeMethod(probe.get(), "names", Q_RETURN_ARG(QVariant, namesVar));
        Catalog catalog;
        for (const QVariant& n : namesVar.toList())
        {
            const QString name = n.toString();
            QVariant fileVar;
            QMetaObject::invokeMethod(probe.get(), "fileFor", Q_RETURN_ARG(QVariant, fileVar), Q_ARG(QVariant, name));
            catalog.names.insert(name);
            catalog.files[name] = fileVar.toString();
        }
        return catalog;
    }
} // namespace

TEST_CASE (
"Icon catalog: every icon name maps to a bundled SVG and renders"
,
"[qml][ui][icons]"
)
 {
    ensureQtApp();
    QQmlEngine engine;
    const Catalog catalog = loadCatalog(engine);
    REQUIRE(catalog.names.size() > 50);

    for (const auto& [name, file] : catalog.files)
    {
        INFO("icon name '" << name.toStdString() << "' -> " << file.toStdString() << ".svg");
        CHECK(std::filesystem::exists(qmlRootDir() / "icons" / (file.toStdString() + ".svg")));
    }

    // FluxIcon loads the SVG (the image is Ready) and can be tinted
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        FluxIcon { name: "branch"; size: 16; color: "#ff0000" }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlRootDir() / "views" / "IconProbe.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> icon(component.create());
    REQUIRE(icon != nullptr);
    QElapsedTimer timer;
    timer.start();
    while (icon->property("status").toInt() == 2 /* Loading */ && timer.elapsed() < 2000)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    CHECK(icon->property("status").toInt() == 1 /* Image.Ready */);
    CHECK(icon->property("source").toUrl().toString().endsWith(QStringLiteral("icons/git-branch.svg")));
}

TEST_CASE (
"Icon catalog: every icon name written in the QML exists in the catalog"
,
"[qml][ui][icons]"
)
 {
    ensureQtApp();
    QQmlEngine engine;
    const Catalog catalog = loadCatalog(engine);

    // Where icon names appear as string literals:
    //  - properties whose name ends with "iconName" / "IconName" (iconName, leadingIconName, ...)
    //  - `name:` inside a FluxIcon { } block
    //  - `return "..."` inside functions whose name ends with "IconName"
    const QRegularExpression iconProperty(QStringLiteral(R"(\b\w*[iI]conName\s*:\s*(.*)$)"));
    const QRegularExpression fluxIconOpen(QStringLiteral(R"(\bFluxIcon\s*\{)"));
    const QRegularExpression nameProperty(QStringLiteral(R"(^\s*name\s*:\s*(.*)$)"));
    const QRegularExpression iconFunction(QStringLiteral(R"(\bfunction\s+(\w*IconName)\s*\()"));
    const QRegularExpression returnLiteral(QStringLiteral(R"(\breturn\s+(.*)$)"));
    const QRegularExpression stringLiteral(QStringLiteral(R"x("([a-z0-9-]*)")x"));

    int checked = 0;
    QDirIterator it(QString::fromStdString(qmlRootDir().string()), {QStringLiteral("*.qml")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString path = it.next();
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));

        int fluxIconDepth = -1; // brace depth of the innermost open FluxIcon block, -1 when outside
        int depth = 0;
        int iconFunctionDepth = -1;
        for (int i = 0; i < lines.size(); ++i)
        {
            const QString& line = lines.at(i);
            QStringList candidates;

            if (const auto m = iconProperty.match(line); m.hasMatch())
            {
                candidates << m.captured(1);
            }
            if (fluxIconDepth >= 0)
            {
                if (const auto m = nameProperty.match(line); m.hasMatch())
                {
                    candidates << m.captured(1);
                }
            }
            if (iconFunctionDepth >= 0)
            {
                if (const auto m = returnLiteral.match(line); m.hasMatch())
                {
                    candidates << m.captured(1);
                }
            }

            for (const QString& expression : candidates)
            {
                auto literals = stringLiteral.globalMatch(expression);
                while (literals.hasNext())
                {
                    const QString name = literals.next().captured(1);
                    if (name.isEmpty())
                    {
                        continue; // "" means "no icon"
                    }
                    ++checked;
                    INFO(QFileInfo(path).fileName().toStdString() << ":" << (i + 1) << " uses icon '"
                         << name.toStdString() << "'");
                    CHECK(catalog.names.contains(name));
                }
            }

            // Track blocks after reading the line, so `FluxIcon { name: "x" }` on one line counts
            const bool opensFluxIcon = fluxIconOpen.match(line).hasMatch();
            // `function xxxIconName(...) {` and multi-line bindings `iconName: { ... return "x"; }`
            const auto iconPropertyMatch = iconProperty.match(line);
            const bool opensIconFunction = iconFunction.match(line).hasMatch()
                || (iconPropertyMatch.hasMatch() && iconPropertyMatch.captured(1).trimmed() == QStringLiteral("{"));
            for (const QChar c : line)
            {
                if (c == QLatin1Char('{'))
                {
                    ++depth;
                }
                else if (c == QLatin1Char('}'))
                {
                    --depth;
                    if (fluxIconDepth >= 0 && depth < fluxIconDepth) fluxIconDepth = -1;
                    if (iconFunctionDepth >= 0 && depth < iconFunctionDepth) iconFunctionDepth = -1;
                }
            }
            if (opensFluxIcon && line.count(QLatin1Char('{')) > line.count(QLatin1Char('}')))
            {
                fluxIconDepth = depth;
            }
            if (opensIconFunction && line.count(QLatin1Char('{')) > line.count(QLatin1Char('}')))
            {
                iconFunctionDepth = depth;
            }
        }
    }

    CHECK(checked > 0);
}
