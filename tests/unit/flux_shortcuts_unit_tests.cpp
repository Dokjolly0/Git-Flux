#include "support/viewmodel_test_prelude.hpp"

#include "desktop/qml/flux_shortcut_catalog.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "core/modules/settings/bl/settings_service.hpp"
#include "support/fake_settings_store.hpp"

#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>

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

        const auto sequences = gf::desktop::FluxShortcutCatalog::defaultKeySequences(id);
        REQUIRE_FALSE(sequences.isEmpty());
        CHECK(catalog.sequences(id).size() >= sequences.size()); // plus the platform spellings (Backtab)
        CHECK(catalog.editableKeys(id).size() == sequences.size());
        CHECK_FALSE(catalog.isCustomized(id));
        for (const QString& key : catalog.editableKeys(id))
        {
            INFO("default key " << key.toStdString());
            CHECK(catalog.validateKey(id, key).isEmpty()); // every default could also be chosen by the user
        }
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
    // Shift+Tab arrives as Backtab on Windows and X11: both spellings for the QML Shortcut, one editable key
    CHECK(catalog.matches(QStringLiteral("tabs.previous"), Qt::Key_Backtab, ctrlShift));
    CHECK(catalog.sequences(QStringLiteral("tabs.previous")).contains(QStringLiteral("Ctrl+Shift+Backtab")));
    CHECK(catalog.editableKeys(QStringLiteral("tabs.previous"))
          == QStringList({QStringLiteral("Ctrl+Shift+Tab"), QStringLiteral("Alt+Left"), QStringLiteral("Ctrl+PgUp")}));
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
    const QRegularExpression catalogCall(QStringLiteral(
        R"re(FluxShortcuts\.(?:(?:keys|labels)\[\s*"([^"]+)"\s*\]|(?:matches|title|category|context)\(\s*"([^"]+)"\s*[,)]))re"));
    // The invokable getters are not reactive: views bind to the keys / labels maps instead
    const QRegularExpression staleCall(QStringLiteral(R"re(FluxShortcuts\.(?:sequences|label)\()re"));
    const QRegularExpression literalSequence(QStringLiteral(R"re(^\s*sequences?\s*:\s*(?:"|\[))re"),
                                             QRegularExpression::MultilineOption);

    int calls = 0;
    for (const QString& path : qmlSources())
    {
        const QString text = readText(path);
        auto it = catalogCall.globalMatch(text);
        while (it.hasNext())
        {
            const auto match = it.next();
            const QString id = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
            INFO(path.toStdString() << ": FluxShortcuts id '" << id.toStdString() << "'");
            CHECK(catalog.has(id));
            ++calls;
        }

        INFO(path.toStdString() << ": non-reactive FluxShortcuts.sequences() / label() call");
        CHECK_FALSE(staleCall.match(text).hasMatch());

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

// ---- Customization

namespace
{
    using gf::desktop::FluxShortcutCatalog;

    const int kCtrl = Qt::ControlModifier;
    const int kCtrlShift = Qt::ControlModifier | Qt::ShiftModifier;

    QVariantMap conflictWith(const QVariantList& conflicts, const QString& id)
    {
        for (const auto& conflict : conflicts)
        {
            if (conflict.toMap().value(QStringLiteral("id")).toString() == id)
            {
                return conflict.toMap();
            }
        }
        return {};
    }
} // namespace

TEST_CASE("Shortcut catalog: customized keys replace the defaults everywhere", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    FluxShortcutCatalog catalog;
    QSignalSpy changed(&catalog, &FluxShortcutCatalog::bindingsChanged);
    const QString closeAll = QStringLiteral("tabs.closeAll");

    REQUIRE(catalog.setKeys(closeAll, {QStringLiteral("Ctrl+Shift+Q"), QStringLiteral("Alt+F9")}).isEmpty());
    CHECK(changed.count() == 1);
    CHECK(catalog.isCustomized(closeAll));
    CHECK(catalog.hasCustomizations());
    CHECK(catalog.editableKeys(closeAll) == QStringList({QStringLiteral("Ctrl+Shift+Q"), QStringLiteral("Alt+F9")}));
    CHECK(catalog.defaultKeys(closeAll) == QStringList{QStringLiteral("Ctrl+Shift+W")});
    CHECK(catalog.matches(closeAll, Qt::Key_Q, kCtrlShift));
    CHECK_FALSE(catalog.matches(closeAll, Qt::Key_W, kCtrlShift));
    CHECK(catalog.actionFor(QStringLiteral("window"), Qt::Key_F9, Qt::AltModifier) == closeAll);
    // The reactive maps used by the QML bindings follow
    CHECK(catalog.keys()->value(closeAll).toStringList()
          == QStringList({QStringLiteral("Ctrl+Shift+Q"), QStringLiteral("Alt+F9")}));
    CHECK(catalog.labels()->value(closeAll).toString()
          == QKeySequence(QStringLiteral("Ctrl+Shift+Q")).toString(QKeySequence::NativeText));

    // No key at all: the command stays in the catalog, unbound
    REQUIRE(catalog.setKeys(closeAll, {}).isEmpty());
    CHECK(catalog.keys()->value(closeAll).toStringList().isEmpty());
    CHECK(catalog.labels()->value(closeAll).toString().isEmpty());
    CHECK_FALSE(catalog.matches(closeAll, Qt::Key_W, kCtrlShift));

    // Back to the defaults; setting the default keys explicitly is not a customization either
    REQUIRE(catalog.resetKeys(closeAll).isEmpty());
    CHECK_FALSE(catalog.isCustomized(closeAll));
    CHECK(catalog.matches(closeAll, Qt::Key_W, kCtrlShift));
    REQUIRE(catalog.setKeys(closeAll, {QStringLiteral("Ctrl+Shift+W")}).isEmpty());
    CHECK_FALSE(catalog.isCustomized(closeAll));

    // Shift+Tab: one editable key, the Backtab spelling added for the QML Shortcut
    REQUIRE(catalog.setKeys(QStringLiteral("tabs.next"), {QStringLiteral("Alt+Shift+Tab")}).isEmpty());
    const QStringList nextKeys = catalog.keys()->value(QStringLiteral("tabs.next")).toStringList();
    CHECK(nextKeys.size() == 2);
    CHECK(QKeySequence::fromString(nextKeys.value(0)) == QKeySequence(Qt::AltModifier | Qt::ShiftModifier | Qt::Key_Tab));
    CHECK(QKeySequence::fromString(nextKeys.value(1))
          == QKeySequence(Qt::AltModifier | Qt::ShiftModifier | Qt::Key_Backtab));
    CHECK(catalog.editableKeys(QStringLiteral("tabs.next")).size() == 1);
    CHECK(catalog.matches(QStringLiteral("tabs.next"), Qt::Key_Backtab, Qt::AltModifier | Qt::ShiftModifier));
    REQUIRE(catalog.resetAll().isEmpty());
    CHECK_FALSE(catalog.hasCustomizations());
}

TEST_CASE("Shortcut catalog: only command keys can be assigned", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    const FluxShortcutCatalog catalog;
    const QString closeAll = QStringLiteral("tabs.closeAll");

    CHECK(catalog.validateKey(closeAll, QStringLiteral("Ctrl+K")).isEmpty());
    CHECK(catalog.validateKey(closeAll, QStringLiteral("F6")).isEmpty()); // function keys alone are fine
    CHECK(catalog.validateKey(closeAll, QStringLiteral("Shift+F6")).isEmpty());
    CHECK_FALSE(catalog.validateKey(closeAll, QStringLiteral("K")).isEmpty()); // needed for typing
    CHECK_FALSE(catalog.validateKey(closeAll, QStringLiteral("Shift+K")).isEmpty());
    CHECK_FALSE(catalog.validateKey(closeAll, QStringLiteral("Ctrl+K, Ctrl+S")).isEmpty()); // one chord only
    CHECK_FALSE(catalog.validateKey(closeAll, QStringLiteral("nonsense+++")).isEmpty());
    CHECK_FALSE(catalog.validateKey(closeAll, QString()).isEmpty());
    // Text editing keys are reserved, except as the command's own default (Ctrl+C interrupts the terminal)
    CHECK_FALSE(catalog.validateKey(closeAll, QStringLiteral("Ctrl+C")).isEmpty());
    CHECK_FALSE(catalog.validateKey(closeAll, QStringLiteral("Ctrl+V")).isEmpty());
    CHECK_FALSE(catalog.validateKey(closeAll, QStringLiteral("Alt+F4")).isEmpty());
    CHECK(catalog.validateKey(QStringLiteral("terminal.interrupt"), QStringLiteral("Ctrl+C")).isEmpty());

    FluxShortcutCatalog editable;
    CHECK_FALSE(editable.setKeys(closeAll, {QStringLiteral("Ctrl+K"), QStringLiteral("K")}).isEmpty());
    CHECK_FALSE(editable.isCustomized(closeAll)); // refused as a whole
    CHECK_FALSE(editable.setKeys(QStringLiteral("does.not.exist"), {QStringLiteral("Ctrl+K")}).isEmpty());
}

TEST_CASE("Shortcut catalog: the key recorder reads key presses", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    const FluxShortcutCatalog catalog;

    CHECK(catalog.keyFromEvent(Qt::Key_K, kCtrlShift) == QStringLiteral("Ctrl+Shift+K"));
    CHECK(catalog.keyFromEvent(Qt::Key_F5, Qt::NoModifier) == QStringLiteral("F5"));
    // Modifiers alone do not end the recording
    CHECK(catalog.keyFromEvent(Qt::Key_Control, kCtrl).isEmpty());
    CHECK(catalog.keyFromEvent(Qt::Key_Shift, kCtrlShift).isEmpty());
    CHECK(catalog.keyFromEvent(Qt::Key_Alt, Qt::AltModifier).isEmpty());
    // Backtab is recorded as Shift+Tab; the keypad flag is dropped
    CHECK(catalog.keyFromEvent(Qt::Key_Backtab, kCtrlShift) == QStringLiteral("Ctrl+Shift+Tab"));
    CHECK(catalog.keyFromEvent(Qt::Key_5, kCtrl | Qt::KeypadModifier) == QStringLiteral("Ctrl+5"));

    CHECK(catalog.modifiersLabel(Qt::NoModifier).isEmpty());
    const QString held = catalog.modifiersLabel(kCtrlShift);
    CHECK_FALSE(held.isEmpty());
    CHECK(held + QStringLiteral("A")
          == QKeySequence(QStringLiteral("Ctrl+Shift+A")).toString(QKeySequence::NativeText));
    CHECK(catalog.keyLabel(QStringLiteral("Ctrl+Shift+K"))
          == QKeySequence(QStringLiteral("Ctrl+Shift+K")).toString(QKeySequence::NativeText));
}

TEST_CASE("Shortcut catalog: a key belongs to one command per context", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    FluxShortcutCatalog catalog;
    const QString closeAll = QStringLiteral("tabs.closeAll");
    const QString closeActive = QStringLiteral("tabs.closeActive");
    const QString clear = QStringLiteral("terminal.clear");

    // Same context: blocking; the terminal's Ctrl+W is shared (the focused terminal wins)
    auto conflicts = catalog.conflicts(closeAll, QStringLiteral("Ctrl+W"));
    REQUIRE(conflicts.size() == 2);
    CHECK(conflictWith(conflicts, closeActive).value(QStringLiteral("blocking")).toBool());
    CHECK_FALSE(conflictWith(conflicts, QStringLiteral("terminal.closeTab")).value(QStringLiteral("blocking")).toBool());
    CHECK_FALSE(catalog.setKeys(closeAll, {QStringLiteral("Ctrl+W")}).isEmpty());
    CHECK_FALSE(catalog.assignKey(closeAll, 0, QStringLiteral("Ctrl+W"), false).isEmpty());
    CHECK_FALSE(catalog.isCustomized(closeAll));

    // A terminal key also used by a window command is shared (the focused terminal wins); by another terminal
    // command it is blocking
    conflicts = catalog.conflicts(clear, QStringLiteral("Ctrl+W"));
    REQUIRE(conflicts.size() == 2);
    CHECK_FALSE(conflictWith(conflicts, closeActive).value(QStringLiteral("blocking")).toBool());
    CHECK(conflictWith(conflicts, QStringLiteral("terminal.closeTab")).value(QStringLiteral("blocking")).toBool());
    CHECK(catalog.conflicts(clear, QStringLiteral("Ctrl+H")).size() == 1); // history.fileHistory, shared
    CHECK(catalog.setKeys(clear, {QStringLiteral("Ctrl+H")}).isEmpty());

    // Replace: the key moves, the previous owner keeps its other keys
    REQUIRE(catalog.assignKey(closeAll, 0, QStringLiteral("Ctrl+W"), true).isEmpty());
    CHECK(catalog.editableKeys(closeAll) == QStringList{QStringLiteral("Ctrl+W")});
    CHECK(catalog.editableKeys(closeActive).isEmpty());
    CHECK(catalog.isCustomized(closeActive));
    CHECK(catalog.actionFor(QStringLiteral("window"), Qt::Key_W, kCtrl) == closeAll);

    // Resetting the previous owner would bind Ctrl+W twice: refused until the key is free again
    CHECK_FALSE(catalog.resetKeys(closeActive).isEmpty());
    REQUIRE(catalog.resetKeys(closeAll).isEmpty());
    REQUIRE(catalog.resetKeys(closeActive).isEmpty());
    CHECK(catalog.actionFor(QStringLiteral("window"), Qt::Key_W, kCtrl) == closeActive);
}

TEST_CASE("Shortcut catalog: keys are added, changed and removed by position", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    FluxShortcutCatalog catalog;
    const QString next = QStringLiteral("tabs.next"); // Ctrl+Tab, Alt+Right, Ctrl+PgDown

    REQUIRE(catalog.assignKey(next, -1, QStringLiteral("Ctrl+Alt+N"), false).isEmpty());
    CHECK(catalog.editableKeys(next).size() == 4);
    CHECK(catalog.editableKeys(next).last() == QStringLiteral("Ctrl+Alt+N"));

    REQUIRE(catalog.assignKey(next, 1, QStringLiteral("Ctrl+Alt+M"), false).isEmpty());
    CHECK(catalog.editableKeys(next)
          == QStringList({QStringLiteral("Ctrl+Tab"), QStringLiteral("Ctrl+Alt+M"), QStringLiteral("Ctrl+PgDown"),
                          QStringLiteral("Ctrl+Alt+N")}));

    // A key the command already has moves to the new position instead of appearing twice
    REQUIRE(catalog.assignKey(next, 0, QStringLiteral("Ctrl+Alt+N"), false).isEmpty());
    CHECK(catalog.editableKeys(next)
          == QStringList({QStringLiteral("Ctrl+Alt+N"), QStringLiteral("Ctrl+Alt+M"), QStringLiteral("Ctrl+PgDown")}));

    REQUIRE(catalog.removeKey(next, 1).isEmpty());
    CHECK(catalog.editableKeys(next) == QStringList({QStringLiteral("Ctrl+Alt+N"), QStringLiteral("Ctrl+PgDown")}));
    CHECK(catalog.removeKey(next, 7).isEmpty()); // out of range: nothing to do
    CHECK(catalog.editableKeys(next).size() == 2);
}

TEST_CASE("Shortcut catalog: customizations are exported and imported as JSON", "[qml][ui][shortcuts]")
{
    ensureQtApp();
    FluxShortcutCatalog source;
    REQUIRE(source.setKeys(QStringLiteral("tabs.closeAll"), {QStringLiteral("Ctrl+Shift+Q")}).isEmpty());
    REQUIRE(source.setKeys(QStringLiteral("terminal.clear"), {}).isEmpty());

    const QByteArray json = source.exportJson();
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    CHECK(root.value(QStringLiteral("format")).toString() == QStringLiteral("gitflux-shortcuts"));
    CHECK(root.value(QStringLiteral("version")).toInt() == 1);
    CHECK(root.value(QStringLiteral("shortcuts")).toObject().size() == 2); // only the customized commands

    FluxShortcutCatalog target;
    REQUIRE(target.setKeys(QStringLiteral("app.refresh"), {QStringLiteral("Ctrl+Alt+R")}).isEmpty());
    const auto result = target.importJson(json);
    INFO(result.value(QStringLiteral("message")).toString().toStdString());
    REQUIRE(result.value(QStringLiteral("ok")).toBool());
    CHECK(target.editableKeys(QStringLiteral("tabs.closeAll")) == QStringList{QStringLiteral("Ctrl+Shift+Q")});
    CHECK(target.editableKeys(QStringLiteral("terminal.clear")).isEmpty());
    CHECK_FALSE(target.isCustomized(QStringLiteral("app.refresh"))); // not in the file: back to the default

    // Through a file
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QUrl file = QUrl::fromLocalFile(dir.filePath(QStringLiteral("keys.json")));
    REQUIRE(source.exportToFile(file).isEmpty());
    FluxShortcutCatalog fromFile;
    CHECK(fromFile.importFromFile(file).value(QStringLiteral("ok")).toBool());
    CHECK(fromFile.isCustomized(QStringLiteral("tabs.closeAll")));
    CHECK_FALSE(fromFile.importFromFile(QUrl::fromLocalFile(dir.filePath(QStringLiteral("missing.json"))))
                    .value(QStringLiteral("ok"))
                    .toBool());

    // Unknown commands and invalid keys are skipped
    const auto partial = target.importJson(R"({"format":"gitflux-shortcuts","version":1,"shortcuts":{
        "removed.command":["Ctrl+K"], "tabs.next":["Ctrl+Alt+N","K","Ctrl+V"]}})");
    REQUIRE(partial.value(QStringLiteral("ok")).toBool());
    CHECK(target.editableKeys(QStringLiteral("tabs.next")) == QStringList{QStringLiteral("Ctrl+Alt+N")});
    CHECK_FALSE(target.isCustomized(QStringLiteral("tabs.closeAll")));

    // A file binding a key twice in the same context, or not a shortcut file at all, changes nothing
    const auto twice = target.importJson(R"({"format":"gitflux-shortcuts","version":1,"shortcuts":{
        "tabs.closeAll":["Ctrl+W"]}})");
    CHECK_FALSE(twice.value(QStringLiteral("ok")).toBool());
    CHECK_FALSE(twice.value(QStringLiteral("message")).toString().isEmpty());
    CHECK_FALSE(target.importJson("{\"shortcuts\":{}}").value(QStringLiteral("ok")).toBool());
    CHECK_FALSE(target.importJson("not json").value(QStringLiteral("ok")).toBool());
    CHECK(target.isCustomized(QStringLiteral("tabs.next")));
}

TEST_CASE("Shortcut catalog: customizations persist through the settings", "[qml][ui][shortcuts][settings]")
{
    ensureQtApp();
    gf::tests::FakeSettingsStore store;
    const gf::settings::bl::SettingsService service(store);

    {
        gf::desktop::SettingsViewModel settings(service);
        FluxShortcutCatalog catalog;
        catalog.setSettingsViewModel(&settings);
        REQUIRE(catalog
                    .setKeys(QStringLiteral("tabs.closeAll"), {QStringLiteral("Ctrl+Shift+Q"), QStringLiteral("Alt+F9")})
                    .isEmpty());
        REQUIRE(catalog.setKeys(QStringLiteral("terminal.clear"), {}).isEmpty());
        CHECK(store.data.at("shortcuts.tabs.closeAll") == R"(["Ctrl+Shift+Q","Alt+F9"])");
        CHECK(store.data.at("shortcuts.terminal.clear") == "[]");

        REQUIRE(catalog.resetKeys(QStringLiteral("terminal.clear")).isEmpty());
        CHECK_FALSE(store.data.contains("shortcuts.terminal.clear"));
    }

    // Next launch: loaded from the store; unreadable values and unknown commands are ignored
    store.data["shortcuts.app.refresh"] = "{broken";
    store.data["shortcuts.removed.command"] = R"(["Ctrl+K"])";
    gf::desktop::SettingsViewModel settings(service);
    FluxShortcutCatalog catalog;
    catalog.setSettingsViewModel(&settings);
    CHECK(catalog.editableKeys(QStringLiteral("tabs.closeAll"))
          == QStringList({QStringLiteral("Ctrl+Shift+Q"), QStringLiteral("Alt+F9")}));
    CHECK(catalog.matches(QStringLiteral("tabs.closeAll"), Qt::Key_F9, Qt::AltModifier));
    CHECK_FALSE(catalog.isCustomized(QStringLiteral("app.refresh")));
    CHECK_FALSE(catalog.isCustomized(QStringLiteral("terminal.clear")));

    // Changes made on the settings side (another catalog, i.e. another QML engine) are followed
    QSignalSpy changed(&catalog, &FluxShortcutCatalog::bindingsChanged);
    REQUIRE(settings.removeShortcutOverride(QStringLiteral("tabs.closeAll")));
    CHECK(changed.count() == 1);
    CHECK_FALSE(catalog.isCustomized(QStringLiteral("tabs.closeAll")));

    // A storage failure is reported and leaves the shortcuts as they were
    store.failing = true;
    CHECK_FALSE(catalog.setKeys(QStringLiteral("tabs.closeAll"), {QStringLiteral("Ctrl+Shift+Q")}).isEmpty());
    CHECK_FALSE(catalog.isCustomized(QStringLiteral("tabs.closeAll")));
}
