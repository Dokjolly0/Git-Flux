#include "support/viewmodel_test_prelude.hpp"

#include "core/modules/syntax/language_detector.hpp"
#include "desktop/qml/flux_icon_catalog.hpp"
#include "desktop/theme/flux_icon_provider.hpp"

#include <QFontDatabase>
#include <QFontMetrics>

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
        std::map<QString, int> glyphs;    // name -> code point in the icon font (0 = missing)
    };

    QString iconFontPath()
    {
        return QString::fromStdString((qmlRootDir() / "icons" / "lucide-icons.ttf").string());
    }

    Catalog loadCatalog(QQmlEngine& engine)
    {
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import GitFlux.Native
            QtObject {
                function names() { return FluxIcons.names(); }
                function fileFor(n) { return FluxIcons.fileFor(n); }
                function glyphFor(n) { const g = FluxIcons.glyph(n); return g.length > 0 ? g.charCodeAt(0) : 0; }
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
            QVariant glyphVar;
            QMetaObject::invokeMethod(probe.get(), "glyphFor", Q_RETURN_ARG(QVariant, glyphVar), Q_ARG(QVariant, name));
            catalog.names.insert(name);
            catalog.files[name] = fileVar.toString();
            catalog.glyphs[name] = glyphVar.toInt();
        }
        return catalog;
    }
} // namespace

TEST_CASE (
"Icon catalog: every icon name maps to a bundled SVG and a glyph of the icon font"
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

    // Single-color icons are glyphs of the icon font: every catalog entry has one, and the font contains it
    REQUIRE(gf::desktop::FluxIconProvider::registerIconFont(iconFontPath()));
    CHECK(QFontDatabase::families().contains(QStringLiteral("lucide")));
    const QFontMetrics metrics(QFont(QStringLiteral("lucide"), 16));
    for (const auto& [name, code] : catalog.glyphs)
    {
        INFO("icon name '" << name.toStdString() << "' -> glyph U+" << QString::number(code, 16).toStdString());
        CHECK(code != 0);
        CHECK(metrics.inFontUcs4(static_cast<uint>(code)));
    }

    // FluxIcon shows that glyph with the "lucide" family and is immediately ready
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        FluxIcon { name: "branch"; size: 16; color: "#ff0000" }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlRootDir() / "views" / "IconProbe.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> icon(component.create());
    REQUIRE(icon != nullptr);
    CHECK(icon->property("status").toInt() == 1);
    CHECK(icon->property("text").toString() == QString(QChar(catalog.glyphs.at(QStringLiteral("branch")))));
    CHECK(icon->property("font").value<QFont>().family() == QStringLiteral("lucide"));
    CHECK(icon->property("color").value<QColor>() == QColor(QStringLiteral("#ff0000")));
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

TEST_CASE (
"No emoji or Unicode symbol is used as an icon in the QML"
,
"[qml][ui][icons]"
)
 {
    // Icons go through FluxIcon / iconName (FluxIcons catalog). Pictographs, dingbats, technical and
    // geometric symbols, arrows used as glyphs, variation selectors... are rejected.
    // Typographic characters stay allowed: plain arrows in sentences ("A → B", "↑↓ navigate"),
    // the minus sign and ≤ / ≥.
    const auto isForbidden = [](const char32_t c)
    {
        static const std::set<char32_t> allowed{0x2190, 0x2191, 0x2192, 0x2193, 0x2212, 0x2264, 0x2265};
        if (allowed.contains(c)) return false;
        return (c >= 0x1F000 && c <= 0x1FAFF)  // emoji & pictographs
            || (c >= 0x2100 && c <= 0x214F)    // letterlike symbols (ℹ ...)
            || (c >= 0x2190 && c <= 0x21FF)    // arrows
            || (c >= 0x2200 && c <= 0x22FF)    // math operators (∑ ⊞ ⋮ ...)
            || (c >= 0x2300 && c <= 0x23FF)    // misc technical (⌫ ⎇ ⏳ ...)
            || (c >= 0x2460 && c <= 0x24FF)    // enclosed alphanumerics
            || (c >= 0x2500 && c <= 0x27BF)    // box drawing, shapes, misc symbols, dingbats (▾ ● ⚠ ✓ ✕ ...)
            || (c >= 0x2900 && c <= 0x2BFF)    // supplemental arrows & symbols (⤢ ⧉ ⬇ ⭐ ...)
            || c == 0xFE0F;                    // emoji presentation selector
    };

    // Icons drawn as text ("+", "A+", ">_" ...) through the legacy `iconText` are not allowed either:
    // FluxIconButton / FluxActionButton take an `iconName`.
    const QRegularExpression iconTextAssignment(QStringLiteral(R"(^\s*iconText\s*:)"));

    int scanned = 0;
    QDirIterator it(QString::fromStdString(qmlRootDir().string()), {QStringLiteral("*.qml")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString path = it.next();
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
        ++scanned;
        for (int i = 0; i < lines.size(); ++i)
        {
            if (iconTextAssignment.match(lines.at(i)).hasMatch())
            {
                FAIL_CHECK(QFileInfo(path).fileName().toStdString() << ":" << (i + 1)
                           << " draws an icon as text (iconText), use iconName: " << lines.at(i).trimmed().toStdString());
            }
            for (const char32_t c : lines.at(i).toUcs4())
            {
                if (isForbidden(c))
                {
                    FAIL_CHECK(QFileInfo(path).fileName().toStdString() << ":" << (i + 1) << " uses U+"
                               << QString::number(static_cast<uint>(c), 16).toUpper().toStdString()
                               << " as an icon: " << lines.at(i).trimmed().toStdString());
                }
            }
        }
    }
    CHECK(scanned > 50);
}

TEST_CASE (
"Icon catalog: language icons provided by the core exist in the catalog"
,
"[qml][ui][icons]"
)
 {
    ensureQtApp();
    QQmlEngine engine;
    const Catalog catalog = loadCatalog(engine);

    using gf::core::syntax::LanguageDetector;
    for (const char* file : {"a.cpp", "a.c", "a.cs", "a.java", "a.kt", "a.swift", "a.py", "a.ts", "a.js", "a.rs", "a.go",
                             "a.rb", "a.php", "a.html", "a.css", "a.json", "a.yaml", "a.xml", "a.xaml", "a.sql", "a.sh",
                             "a.ps1", "a.qml", "a.md", "CMakeLists.txt", "Makefile", "Dockerfile", ".gitignore",
                             "notes.unknownext"})
    {
        const auto info = LanguageDetector::detect(file);
        INFO(file << " -> icon '" << info.icon << "'");
        CHECK(catalog.names.contains(QString::fromStdString(info.icon)));
    }
}

TEST_CASE (
"FluxIconCatalog resolves names in plain C++"
,
"[icons]"
)
 {
    ensureQtApp();
    const gf::desktop::FluxIconCatalog catalog;

    CHECK(catalog.has(QStringLiteral("branch")));
    CHECK_FALSE(catalog.has(QStringLiteral("no-such-icon")));
    CHECK(catalog.fileFor(QStringLiteral("branch")) == QStringLiteral("git-branch"));

    // One private-use glyph per icon name; unknown names give nothing
    const QString branch = catalog.glyph(QStringLiteral("branch"));
    REQUIRE(branch.size() == 1);
    CHECK(branch.at(0).unicode() >= 0xE000);
    CHECK(catalog.glyph(QStringLiteral("no-such-icon")).isEmpty());
    CHECK(catalog.glyph(QString()).isEmpty());

    // SVG URL under the configured base directory (the tests point it to the source tree)
    CHECK(catalog.url(QStringLiteral("branch")).toString().endsWith(QStringLiteral("/icons/git-branch.svg")));
    CHECK(catalog.url(QStringLiteral("no-such-icon")).isEmpty());

    CHECK(catalog.names().size() > 100);
    CHECK(catalog.names().contains(QStringLiteral("stash-pop")));
}
