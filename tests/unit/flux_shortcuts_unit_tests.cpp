#include "support/viewmodel_test_prelude.hpp"

#include "desktop/qml/flux_shortcut_catalog.hpp"

#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>

#include <map>
#include <set>

namespace
{
    std::filesystem::path qmlRootDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml";
    }

    QStringList qmlSources()
    {
        QStringList files;
        QDirIterator it(QString::fromStdString(qmlRootDir().string()), {QStringLiteral("*.qml")}, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            files.append(it.next());
        }
        return files;
    }

    QString readText(const QString& path)
    {
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        return QString::fromUtf8(file.readAll());
    }
} // namespace

TEST_CASE("Shortcut catalog: every entry is complete and no key is bound twice in the same context",
          "[qml][ui][shortcuts]")
{
    ensureQtApp();
    const gf::desktop::FluxShortcutCatalog catalog;
    const QStringList ids = catalog.ids();
    REQUIRE(ids.size() >= 16);

    const std::set<QString> categories{
        QStringLiteral("general"), QStringLiteral("tabs"), QStringLiteral("history"), QStringLiteral("terminal")};
    const std::set<QString> contexts{QStringLiteral("window"), QStringLiteral("terminal")};

    std::set<QString> seenIds;
    std::map<QString, QString> keyOwner; // "context|sequence" -> id
    for (const QString& id : ids)
    {
        INFO("shortcut id '" << id.toStdString() << "'");
        CHECK(seenIds.insert(id).second);
        CHECK(catalog.has(id));
        CHECK_FALSE(catalog.title(id).isEmpty());
        CHECK(categories.contains(catalog.category(id)));
        CHECK(contexts.contains(catalog.context(id)));
        CHECK_FALSE(catalog.label(id).isEmpty());

        const auto sequences = gf::desktop::FluxShortcutCatalog::keySequences(id);
        REQUIRE_FALSE(sequences.isEmpty());
        CHECK(catalog.sequences(id).size() == sequences.size());
        for (const auto& sequence : sequences)
        {
            CHECK_FALSE(sequence.isEmpty());
            const QString key = catalog.context(id) + QLatin1Char('|') + sequence.toString(QKeySequence::PortableText);
            const auto [it, inserted] = keyOwner.emplace(key, id);
            INFO("key " << key.toStdString() << " already bound to " << it->second.toStdString());
            CHECK(inserted);
        }
    }

    CHECK_FALSE(catalog.has(QStringLiteral("does.not.exist")));
    CHECK(catalog.sequences(QStringLiteral("does.not.exist")).isEmpty());
    CHECK(catalog.label(QStringLiteral("does.not.exist")).isEmpty());
}

TEST_CASE("Shortcut catalog: key presses match their command and the context lookup", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    const gf::desktop::FluxShortcutCatalog catalog;
    const int ctrl = Qt::ControlModifier;
    const int ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;

    CHECK(catalog.sequences(QStringLiteral("tabs.closeAll")) == QStringList{QStringLiteral("Ctrl+Shift+W")});
    CHECK(catalog.sequences(QStringLiteral("app.quickOpen"))
          == QStringList({QStringLiteral("Ctrl+P"), QStringLiteral("Ctrl+Shift+P")}));
    CHECK(catalog.label(QStringLiteral("tabs.closeActive"))
          == QKeySequence(QStringLiteral("Ctrl+W")).toString(QKeySequence::NativeText));
    // Standard keys expand to the platform bindings, and an explicit key comes first
    CHECK(catalog.sequences(QStringLiteral("app.cloneRepository")).first() == QStringLiteral("Ctrl+Shift+O"));
    CHECK(catalog.sequences(QStringLiteral("app.cloneRepository")).contains(QStringLiteral("Ctrl+N")));

    // Exact modifiers: Ctrl+W is not Ctrl+Shift+W
    CHECK(catalog.matches(QStringLiteral("tabs.closeActive"), Qt::Key_W, ctrl));
    CHECK_FALSE(catalog.matches(QStringLiteral("tabs.closeActive"), Qt::Key_W, ctrlShift));
    CHECK(catalog.matches(QStringLiteral("tabs.closeAll"), Qt::Key_W, ctrlShift));
    CHECK(catalog.matches(QStringLiteral("terminal.newTab"), Qt::Key_T, ctrlShift));
    // Tab navigation also with Alt+arrows (compact keyboards have no PgUp/PgDown)
    const int alt = Qt::AltModifier;
    CHECK(catalog.matches(QStringLiteral("tabs.next"), Qt::Key_Right, alt));
    CHECK(catalog.matches(QStringLiteral("tabs.previous"), Qt::Key_Left, alt));
    CHECK(catalog.matches(QStringLiteral("tabs.next"), Qt::Key_PageDown, ctrl));
    CHECK(catalog.matches(QStringLiteral("tabs.previous"), Qt::Key_Tab, ctrlShift));
    CHECK(catalog.sequences(QStringLiteral("tabs.previous")).size() == 4);
    CHECK(catalog.matches(QStringLiteral("terminal.suggest"), Qt::Key_Space, ctrl));
    // The keypad flag is not a command modifier
    CHECK(catalog.matches(QStringLiteral("terminal.clear"), Qt::Key_L, ctrl | Qt::KeypadModifier));
    CHECK_FALSE(catalog.matches(QStringLiteral("terminal.clear"), Qt::Key_L, Qt::NoModifier));

    // The terminal claims its own keys while focused (ShortcutOverride), e.g. Ctrl+W over tabs.closeActive
    CHECK(catalog.actionFor(QStringLiteral("terminal"), Qt::Key_W, ctrl) == QStringLiteral("terminal.closeTab"));
    CHECK(catalog.actionFor(QStringLiteral("terminal"), Qt::Key_W, ctrlShift).isEmpty());
    CHECK(catalog.actionFor(QStringLiteral("window"), Qt::Key_W, ctrlShift) == QStringLiteral("tabs.closeAll"));
}

TEST_CASE("Shortcut catalog: QML views use catalog ids only, never literal key sequences", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    const gf::desktop::FluxShortcutCatalog catalog;
    const QRegularExpression catalogCall(
        QStringLiteral(R"re(FluxShortcuts\.(?:sequences|label|matches|title|category|context)\(\s*"([^"]+)"\s*[,)])re"));
    const QRegularExpression literalSequence(QStringLiteral(R"re(^\s*sequences?\s*:\s*(?:"|\[))re"),
                                             QRegularExpression::MultilineOption);

    int calls = 0;
    for (const QString& path : qmlSources())
    {
        const QString text = readText(path);
        auto it = catalogCall.globalMatch(text);
        while (it.hasNext())
        {
            const QString id = it.next().captured(1);
            INFO(path.toStdString() << ": FluxShortcuts id '" << id.toStdString() << "'");
            CHECK(catalog.has(id));
            ++calls;
        }

        // Escape is the only literal sequence left (a convention, not a command)
        auto lit = literalSequence.globalMatch(text);
        while (lit.hasNext())
        {
            const auto match = lit.next();
            const QString line = text.mid(match.capturedStart(), text.indexOf(QLatin1Char('\n'), match.capturedStart())
                                                                     - match.capturedStart());
            INFO(path.toStdString() << ": " << line.trimmed().toStdString());
            CHECK(line.contains(QStringLiteral("\"Escape\"")));
        }
    }
    CHECK(calls > 20);

    // Ids built at runtime in main.qml ("tabs.goTo" + n)
    for (int n = 1; n <= 8; ++n)
    {
        CHECK(catalog.has(QStringLiteral("tabs.goTo%1").arg(n)));
    }
}
