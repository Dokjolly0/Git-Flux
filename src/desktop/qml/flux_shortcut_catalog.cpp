#include "desktop/qml/flux_shortcut_catalog.hpp"

#include "desktop/viewmodels/settings_viewmodel.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyCombination>
#include <QLoggingCategory>
#include <QSaveFile>

#include <array>
#include <optional>
#include <string_view>

namespace gf::desktop
{
    namespace
    {
        Q_LOGGING_CATEGORY(lcShortcuts, "gitflux.shortcuts")

        constexpr const char* kTrContext = "FluxShortcuts";
        constexpr auto kFileFormat = "gitflux-shortcuts";
        constexpr int kFileVersion = 1;

        struct ShortcutEntry
        {
            std::string_view id;
            std::string_view category;
            std::string_view context;
            const char* title; // translated in the "FluxShortcuts" context
            // Default keys: portable text first (empty = unused), then the platform bindings of a standard key.
            // Shift+Tab is enough: the Backtab spelling Qt also needs is added automatically.
            std::array<std::string_view, 4> keys;
            QKeySequence::StandardKey standardKey = QKeySequence::UnknownKey;
        };

        // The one place where the app's keyboard shortcuts are defined. The ids are persistent (user
        // customizations are stored under "shortcuts.<id>"): never rename one.
        constexpr ShortcutEntry kShortcuts[] = {
            // ---- General (whole window)
            {"app.quickOpen", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Quick open repositories and groups"), {{"Ctrl+P", "Ctrl+Shift+P"}}},
            {"app.settings", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Open settings"), {{"Ctrl+,"}}},
            {"app.shortcuts", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Show the keyboard shortcuts"), {{"Ctrl+/"}}},
            {"app.addRepository", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Add a local repository"), {{}}, QKeySequence::Open},
            {"app.cloneRepository", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Clone a remote repository"), {{"Ctrl+Shift+O"}}, QKeySequence::New},
            {"app.refresh", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Refresh"), {{}}, QKeySequence::Refresh},
            {"repo.codeStats", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Show repository code statistics"), {{"Ctrl+Shift+L"}}},
            {"repo.secretScan", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Scan repository for secrets"), {{"Ctrl+Shift+K"}}},
            {"repo.changelog", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Generate repository changelog"), {{"Ctrl+Shift+G"}}},
            {"repo.codeSearch", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Search code across repository or tabs"), {{"Ctrl+Shift+F"}}},

            // ---- Repository tabs
            {"tabs.closeActive", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Close the active tab"), {{"Ctrl+W"}}},
            {"tabs.closeAll", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Close all tabs"), {{"Ctrl+Shift+W"}}},
            {"tabs.closeGroup", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Close the tabs of the active tab's group"), {{"Ctrl+Alt+W"}}},
            {"tabs.reopenClosed", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Reopen the last closed tabs"), {{"Ctrl+Shift+T"}}},
            // Alt+arrows also work on compact keyboards without PgUp/PgDown (and are the JetBrains IDEs' tab keys)
            {"tabs.next", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Next tab"), {{"Ctrl+Tab", "Alt+Right", "Ctrl+PgDown"}}},
            {"tabs.previous", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Previous tab"), {{"Ctrl+Shift+Tab", "Alt+Left", "Ctrl+PgUp"}}},
            {"tabs.goTo1", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 1"), {{"Ctrl+1"}}},
            {"tabs.goTo2", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 2"), {{"Ctrl+2"}}},
            {"tabs.goTo3", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 3"), {{"Ctrl+3"}}},
            {"tabs.goTo4", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 4"), {{"Ctrl+4"}}},
            {"tabs.goTo5", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 5"), {{"Ctrl+5"}}},
            {"tabs.goTo6", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 6"), {{"Ctrl+6"}}},
            {"tabs.goTo7", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 7"), {{"Ctrl+7"}}},
            {"tabs.goTo8", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to tab 8"), {{"Ctrl+8"}}},
            {"tabs.goToLast", "tabs", "window", QT_TRANSLATE_NOOP("FluxShortcuts", "Go to the last tab"), {{"Ctrl+9"}}},
            // Only with multi-digit tab numbers (Settings): second digit of tab 10, 20...
            {"tabs.digit0", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Tab number digit 0 (multi-digit tab numbers)"), {{"Ctrl+0"}}},

            // ---- Commit history
            {"history.search", "history", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Filter commits"), {{"Ctrl+F"}}},
            {"history.fileHistory", "history", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "File history"), {{"Ctrl+H"}}},
            {"history.selectionHistory", "history", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "History of the selected lines"), {{"Ctrl+Shift+H"}}},

            // ---- Integrated terminal
            {"terminal.toggle", "terminal", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Show or hide the terminal"), {{"Ctrl+T"}}},
            {"terminal.newTab", "terminal", "terminal",
             QT_TRANSLATE_NOOP("FluxShortcuts", "New terminal tab"), {{"Ctrl+Shift+T"}}},
            {"terminal.closeTab", "terminal", "terminal",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Close the terminal tab"), {{"Ctrl+W"}}},
            {"terminal.clear", "terminal", "terminal",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Clear the terminal"), {{"Ctrl+L"}}},
            {"terminal.suggest", "terminal", "terminal",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Show completion suggestions"), {{"Ctrl+Space"}}},
            {"terminal.interrupt", "terminal", "terminal",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Interrupt the running command"), {{"Ctrl+C"}}},
            {"terminal.historySearch", "terminal", "terminal",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Search the command history"), {{"Ctrl+R"}}},
        };

        struct CategoryEntry
        {
            std::string_view id;
            const char* title;
        };

        constexpr CategoryEntry kCategories[] = {
            {"general", QT_TRANSLATE_NOOP("FluxShortcuts", "General")},
            {"tabs", QT_TRANSLATE_NOOP("FluxShortcuts", "Repository tabs")},
            {"history", QT_TRANSLATE_NOOP("FluxShortcuts", "Commit history")},
            {"terminal", QT_TRANSLATE_NOOP("FluxShortcuts", "Terminal")},
        };

        constexpr auto kCommandModifiers =
            Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier;

        QString toQString(const std::string_view text)
        {
            return QString::fromLatin1(text.data(), static_cast<qsizetype>(text.size()));
        }

        QString idOf(const ShortcutEntry& entry)
        {
            return toQString(entry.id);
        }

        const ShortcutEntry* findEntry(const QString& id)
        {
            const QByteArray utf8 = id.toUtf8();
            const std::string_view key(utf8.constData(), static_cast<std::size_t>(utf8.size()));
            for (const auto& entry : kShortcuts)
            {
                if (entry.id == key)
                {
                    return &entry;
                }
            }
            return nullptr;
        }

        const ShortcutEntry* findEntryOrWarn(const QString& id)
        {
            const auto* entry = findEntry(id);
            if (!entry)
            {
                qCWarning(lcShortcuts) << "Unknown shortcut id:" << id;
            }
            return entry;
        }

        bool isModifierKey(const int key)
        {
            switch (key)
            {
            case 0:
            case Qt::Key_unknown:
            case Qt::Key_Shift:
            case Qt::Key_Control:
            case Qt::Key_Alt:
            case Qt::Key_AltGr:
            case Qt::Key_Meta:
            case Qt::Key_Super_L:
            case Qt::Key_Super_R:
            case Qt::Key_Hyper_L:
            case Qt::Key_Hyper_R:
            case Qt::Key_CapsLock:
            case Qt::Key_NumLock:
            case Qt::Key_ScrollLock:
                return true;
            default:
                return false;
            }
        }

        /// One chord with the command modifiers only, Backtab spelled Tab (Shift is in the modifiers anyway).
        std::optional<QKeyCombination> normalizedChord(int key, const int modifiers)
        {
            if (isModifierKey(key))
            {
                return std::nullopt;
            }
            auto mods = Qt::KeyboardModifiers(modifiers) & kCommandModifiers;
            if (key == Qt::Key_Backtab)
            {
                key = Qt::Key_Tab;
                mods |= Qt::ShiftModifier;
            }
            return QKeyCombination(mods, static_cast<Qt::Key>(key));
        }

        std::optional<QKeySequence> normalized(const QKeySequence& sequence)
        {
            if (sequence.count() != 1)
            {
                return std::nullopt;
            }
            const auto chord = sequence[0];
            const auto result = normalizedChord(chord.key(), chord.keyboardModifiers().toInt());
            return result ? std::optional<QKeySequence>(QKeySequence(*result)) : std::nullopt;
        }

        std::optional<QKeySequence> parseKey(const QString& portable)
        {
            const QString text = portable.trimmed();
            if (text.isEmpty())
            {
                return std::nullopt;
            }
            return normalized(QKeySequence::fromString(text, QKeySequence::PortableText));
        }

        QString portableText(const QKeySequence& sequence)
        {
            return sequence.toString(QKeySequence::PortableText);
        }

        void appendUnique(QList<QKeySequence>& list, const QKeySequence& sequence)
        {
            if (!list.contains(sequence))
            {
                list.append(sequence);
            }
        }

        QList<QKeySequence> defaultsOf(const ShortcutEntry& entry)
        {
            QList<QKeySequence> result;
            for (const auto text : entry.keys)
            {
                if (const auto key = parseKey(toQString(text)))
                {
                    appendUnique(result, *key);
                }
            }
            if (entry.standardKey != QKeySequence::UnknownKey)
            {
                for (const auto& binding : QKeySequence::keyBindings(entry.standardKey))
                {
                    if (const auto key = normalized(binding))
                    {
                        appendUnique(result, *key);
                    }
                }
            }
            return result;
        }

        /// The sequences Qt needs to match `keys`: Shift+Tab arrives as Shift+Backtab on Windows and X11.
        QList<QKeySequence> withPlatformSpellings(const QList<QKeySequence>& keys)
        {
            QList<QKeySequence> result;
            for (const auto& key : keys)
            {
                appendUnique(result, key);
                const auto chord = key[0];
                if (chord.key() == Qt::Key_Tab && chord.keyboardModifiers().testFlag(Qt::ShiftModifier))
                {
                    appendUnique(result, QKeySequence(QKeyCombination(chord.keyboardModifiers(), Qt::Key_Backtab)));
                }
            }
            return result;
        }

        bool containsPress(const QList<QKeySequence>& keys, const int key, const int modifiers)
        {
            // KeyEvent.modifiers also flags keypad keys and AltGr layouts: only the command modifiers count
            const auto pressed = normalizedChord(key, modifiers);
            return pressed && keys.contains(QKeySequence(*pressed));
        }

        /// Stored form of a customization: a JSON array of portable key texts.
        QString encodeKeys(const QList<QKeySequence>& keys)
        {
            QJsonArray array;
            for (const auto& key : keys)
            {
                array.append(portableText(key));
            }
            return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
        }

        /// Keys of a JSON array of portable texts; invalid entries are dropped with a warning.
        QList<QKeySequence> keysOfArray(const QJsonArray& array, const QString& id, int* skipped = nullptr)
        {
            QList<QKeySequence> keys;
            for (const auto& value : array)
            {
                const auto key = value.isString() ? parseKey(value.toString()) : std::nullopt;
                if (!key)
                {
                    qCWarning(lcShortcuts) << "Ignoring invalid key" << value << "of shortcut" << id;
                    if (skipped) ++*skipped;
                    continue;
                }
                appendUnique(keys, *key);
            }
            return keys;
        }

        std::optional<QList<QKeySequence>> decodeKeys(const QString& stored, const QString& id)
        {
            const auto document = QJsonDocument::fromJson(stored.toUtf8());
            if (!document.isArray())
            {
                qCWarning(lcShortcuts) << "Ignoring unreadable customization of shortcut" << id << ":" << stored;
                return std::nullopt;
            }
            return keysOfArray(document.array(), id);
        }

        bool isFunctionKey(const Qt::Key key)
        {
            return key >= Qt::Key_F1 && key <= Qt::Key_F35;
        }

        /// Keys that belong to text editing or the system, never to an app command.
        QList<QKeySequence> reservedKeys()
        {
            QList<QKeySequence> result;
            for (const auto standard : {QKeySequence::Copy, QKeySequence::Cut, QKeySequence::Paste,
                                        QKeySequence::SelectAll, QKeySequence::Undo, QKeySequence::Redo})
            {
                for (const auto& binding : QKeySequence::keyBindings(standard))
                {
                    if (const auto key = normalized(binding))
                    {
                        appendUnique(result, *key);
                    }
                }
            }
            appendUnique(result, QKeySequence(QKeyCombination(Qt::AltModifier, Qt::Key_F4)));
            return result;
        }

        QString translatedTitle(const ShortcutEntry& entry)
        {
            return QCoreApplication::translate(kTrContext, entry.title);
        }
    } // namespace

    FluxShortcutCatalog::FluxShortcutCatalog(QObject* parent)
        : QObject(parent),
          m_keys(QQmlPropertyMap::create(this)),
          m_labels(QQmlPropertyMap::create(this))
    {
        apply({});
    }

    FluxShortcutCatalog::~FluxShortcutCatalog() = default;

    void FluxShortcutCatalog::setSettingsViewModel(SettingsViewModel* settings)
    {
        if (m_settings == settings)
        {
            return;
        }
        if (m_settings)
        {
            disconnect(m_settings, nullptr, this, nullptr);
        }
        m_settings = settings;
        if (m_settings)
        {
            connect(m_settings, &SettingsViewModel::shortcutOverridesChanged, this,
                    &FluxShortcutCatalog::reloadFromSettings);
        }
        reloadFromSettings();
    }

    void FluxShortcutCatalog::reloadFromSettings()
    {
        KeyMap overrides;
        if (m_settings)
        {
            const QVariantMap stored = m_settings->shortcutOverrides();
            for (auto it = stored.cbegin(); it != stored.cend(); ++it)
            {
                const auto* entry = findEntry(it.key());
                if (!entry)
                {
                    qCWarning(lcShortcuts) << "Ignoring the customization of an unknown shortcut:" << it.key();
                    continue;
                }
                if (auto keys = decodeKeys(it.value().toString(), it.key()); keys && *keys != defaultsOf(*entry))
                {
                    overrides.insert(it.key(), *keys);
                }
            }
        }
        apply(std::move(overrides));
    }

    void FluxShortcutCatalog::apply(KeyMap overrides)
    {
        m_overrides = std::move(overrides);
        for (const auto& entry : kShortcuts)
        {
            const QString id = idOf(entry);
            const auto keys = currentKeys(id);
            QStringList sequences;
            for (const auto& key : withPlatformSpellings(keys))
            {
                sequences.append(portableText(key));
            }
            const QString label = keys.isEmpty() ? QString() : keys.first().toString(QKeySequence::NativeText);
            // Only changed values: every write re-evaluates the bindings that read it
            if (m_keys->value(id).toStringList() != sequences || !m_keys->contains(id))
            {
                m_keys->insert(id, sequences);
            }
            if (m_labels->value(id).toString() != label || !m_labels->contains(id))
            {
                m_labels->insert(id, label);
            }
        }
        ++m_revision;
        emit bindingsChanged();
    }

    QStringList FluxShortcutCatalog::categories() const
    {
        QStringList result;
        for (const auto& category : kCategories)
        {
            result.append(toQString(category.id));
        }
        return result;
    }

    QStringList FluxShortcutCatalog::ids() const
    {
        QStringList result;
        result.reserve(static_cast<qsizetype>(std::size(kShortcuts)));
        for (const auto& entry : kShortcuts)
        {
            result.append(idOf(entry));
        }
        return result;
    }

    bool FluxShortcutCatalog::has(const QString& id) const
    {
        return findEntry(id) != nullptr;
    }

    QList<QKeySequence> FluxShortcutCatalog::currentKeys(const QString& id) const
    {
        if (const auto it = m_overrides.constFind(id); it != m_overrides.cend())
        {
            return *it;
        }
        const auto* entry = findEntry(id);
        return entry ? defaultsOf(*entry) : QList<QKeySequence>{};
    }

    QStringList FluxShortcutCatalog::sequences(const QString& id) const
    {
        if (!findEntryOrWarn(id))
        {
            return {};
        }
        QStringList result;
        for (const auto& sequence : withPlatformSpellings(currentKeys(id)))
        {
            result.append(portableText(sequence));
        }
        return result;
    }

    QString FluxShortcutCatalog::label(const QString& id) const
    {
        if (!findEntryOrWarn(id))
        {
            return {};
        }
        const auto keys = currentKeys(id);
        return keys.isEmpty() ? QString() : keys.first().toString(QKeySequence::NativeText);
    }

    QString FluxShortcutCatalog::title(const QString& id) const
    {
        const auto* entry = findEntryOrWarn(id);
        return entry ? translatedTitle(*entry) : QString();
    }

    QString FluxShortcutCatalog::category(const QString& id) const
    {
        const auto* entry = findEntryOrWarn(id);
        return entry ? toQString(entry->category) : QString();
    }

    QString FluxShortcutCatalog::categoryTitle(const QString& category) const
    {
        for (const auto& entry : kCategories)
        {
            if (toQString(entry.id) == category)
            {
                return QCoreApplication::translate(kTrContext, entry.title);
            }
        }
        return category;
    }

    QString FluxShortcutCatalog::context(const QString& id) const
    {
        const auto* entry = findEntryOrWarn(id);
        return entry ? toQString(entry->context) : QString();
    }

    bool FluxShortcutCatalog::matches(const QString& id, const int key, const int modifiers) const
    {
        return findEntryOrWarn(id) && containsPress(currentKeys(id), key, modifiers);
    }

    QString FluxShortcutCatalog::actionFor(const QString& context, const int key, const int modifiers) const
    {
        const QByteArray utf8 = context.toUtf8();
        const std::string_view contextKey(utf8.constData(), static_cast<std::size_t>(utf8.size()));
        for (const auto& entry : kShortcuts)
        {
            if (entry.context == contextKey && containsPress(currentKeys(idOf(entry)), key, modifiers))
            {
                return idOf(entry);
            }
        }
        return {};
    }

    // ---- Customization

    QStringList FluxShortcutCatalog::editableKeys(const QString& id) const
    {
        QStringList result;
        for (const auto& key : currentKeys(id))
        {
            result.append(portableText(key));
        }
        return result;
    }

    QStringList FluxShortcutCatalog::defaultKeys(const QString& id) const
    {
        QStringList result;
        for (const auto& key : defaultKeySequences(id))
        {
            result.append(portableText(key));
        }
        return result;
    }

    bool FluxShortcutCatalog::isCustomized(const QString& id) const
    {
        return m_overrides.contains(id);
    }

    bool FluxShortcutCatalog::hasCustomizations() const
    {
        return !m_overrides.isEmpty();
    }

    QString FluxShortcutCatalog::keyLabel(const QString& portableKey) const
    {
        return QKeySequence::fromString(portableKey, QKeySequence::PortableText).toString(QKeySequence::NativeText);
    }

    QString FluxShortcutCatalog::keyFromEvent(const int key, const int modifiers) const
    {
        const auto chord = normalizedChord(key, modifiers);
        return chord ? portableText(QKeySequence(*chord)) : QString();
    }

    QString FluxShortcutCatalog::modifiersLabel(const int modifiers) const
    {
        const auto mods = Qt::KeyboardModifiers(modifiers) & kCommandModifiers;
        if (mods == Qt::NoModifier)
        {
            return {};
        }
        // The native text of the modifiers with a placeholder key, without the key: "Ctrl+Shift+" or "⌃⇧"
        const QString text = QKeySequence(QKeyCombination(mods, Qt::Key_A)).toString(QKeySequence::NativeText);
        return text.left(text.size() - 1);
    }

    QString FluxShortcutCatalog::validateKey(const QString& id, const QString& portableKey) const
    {
        const auto key = parseKey(portableKey);
        if (!key)
        {
            return tr("\"%1\" is not a valid key.").arg(portableKey);
        }
        const auto chord = (*key)[0];
        const bool isDefaultForCommand = defaultKeySequences(id).contains(*key);
        const bool hasCommandModifier =
            (chord.keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0;
        if (!hasCommandModifier && !isFunctionKey(chord.key()) && !isDefaultForCommand)
        {
            return tr("Add Ctrl, Alt or Meta: without them the key is needed for typing (function keys excepted).");
        }
        if (reservedKeys().contains(*key) && !isDefaultForCommand)
        {
            return tr("%1 is reserved for text editing or the system.")
                .arg(key->toString(QKeySequence::NativeText));
        }
        return {};
    }

    QVariantList FluxShortcutCatalog::conflicts(const QString& id, const QString& portableKey) const
    {
        QVariantList result;
        const auto* self = findEntry(id);
        const auto key = parseKey(portableKey);
        if (!self || !key)
        {
            return result;
        }
        for (const auto& entry : kShortcuts)
        {
            const QString otherId = idOf(entry);
            if (otherId == id || !currentKeys(otherId).contains(*key))
            {
                continue;
            }
            const bool sameContext = entry.context == self->context;
            if (!sameContext && entry.context != "window" && self->context != "window")
            {
                continue; // two different views are never focused together
            }
            result.append(QVariantMap{
                {QStringLiteral("id"), otherId},
                {QStringLiteral("title"), translatedTitle(entry)},
                {QStringLiteral("blocking"), sameContext},
            });
        }
        return result;
    }

    FluxShortcutCatalog::KeyMap FluxShortcutCatalog::keysWith(const QString& id, const QList<QKeySequence>& keys) const
    {
        KeyMap result = m_overrides;
        if (keys == defaultKeySequences(id))
        {
            result.remove(id);
        }
        else
        {
            result.insert(id, keys);
        }
        return result;
    }

    QString FluxShortcutCatalog::firstBlockingConflict(const KeyMap& overrides) const
    {
        QHash<QString, QString> owners; // "context|key" -> id
        for (const auto& entry : kShortcuts)
        {
            const QString id = idOf(entry);
            const auto keys = overrides.contains(id) ? overrides.value(id) : defaultsOf(entry);
            for (const auto& key : keys)
            {
                const QString slot = toQString(entry.context) + QLatin1Char('|') + portableText(key);
                if (const auto it = owners.constFind(slot); it != owners.cend())
                {
                    return tr("%1 would be used by both \"%2\" and \"%3\".")
                        .arg(key.toString(QKeySequence::NativeText), title(*it), translatedTitle(entry));
                }
                owners.insert(slot, id);
            }
        }
        return {};
    }

    QString FluxShortcutCatalog::store(const KeyMap& overrides)
    {
        if (!m_settings)
        {
            apply(overrides);
            return {};
        }
        QVariantMap stored;
        for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
        {
            stored.insert(it.key(), encodeKeys(*it));
        }
        // The settings signal reloads the catalog
        if (!m_settings->replaceShortcutOverrides(stored))
        {
            return tr("The shortcuts could not be saved: %1").arg(m_settings->lastError());
        }
        return {};
    }

    QString FluxShortcutCatalog::setKeys(const QString& id, const QStringList& portableKeys)
    {
        const auto* entry = findEntryOrWarn(id);
        if (!entry)
        {
            return tr("Unknown command: %1").arg(id);
        }
        QList<QKeySequence> keys;
        for (const QString& text : portableKeys)
        {
            if (const QString error = validateKey(id, text); !error.isEmpty())
            {
                return error;
            }
            appendUnique(keys, *parseKey(text));
        }
        for (const auto& key : keys)
        {
            for (const auto& conflict : conflicts(id, portableText(key)))
            {
                const auto map = conflict.toMap();
                if (map.value(QStringLiteral("blocking")).toBool())
                {
                    return tr("%1 is already used by \"%2\".")
                        .arg(key.toString(QKeySequence::NativeText), map.value(QStringLiteral("title")).toString());
                }
            }
        }
        return store(keysWith(id, keys));
    }

    QString FluxShortcutCatalog::assignKey(const QString& id, const int index, const QString& portableKey,
                                           const bool replaceConflicts)
    {
        if (!findEntryOrWarn(id))
        {
            return tr("Unknown command: %1").arg(id);
        }
        if (const QString error = validateKey(id, portableKey); !error.isEmpty())
        {
            return error;
        }
        const QKeySequence key = *parseKey(portableKey);
        auto keys = currentKeys(id);
        qsizetype target = index;
        if (index >= 0 && index < keys.size())
        {
            keys[index] = key;
        }
        else
        {
            keys.append(key);
            target = keys.size() - 1;
        }
        // The key may already be another alternative of the same command: keep it at its new position only
        QList<QKeySequence> unique;
        for (qsizetype i = 0; i < keys.size(); ++i)
        {
            if (i == target || keys[i] != key)
            {
                appendUnique(unique, keys[i]);
            }
        }

        if (!replaceConflicts)
        {
            QStringList texts;
            for (const auto& k : unique)
            {
                texts.append(portableText(k));
            }
            return setKeys(id, texts);
        }

        KeyMap overrides = keysWith(id, unique);
        for (const auto& conflict : conflicts(id, portableKey))
        {
            const auto map = conflict.toMap();
            if (!map.value(QStringLiteral("blocking")).toBool())
            {
                continue;
            }
            const QString otherId = map.value(QStringLiteral("id")).toString();
            auto otherKeys = currentKeys(otherId);
            otherKeys.removeAll(key);
            if (otherKeys == defaultKeySequences(otherId))
            {
                overrides.remove(otherId);
            }
            else
            {
                overrides.insert(otherId, otherKeys);
            }
        }
        if (const QString error = firstBlockingConflict(overrides); !error.isEmpty())
        {
            return error;
        }
        return store(overrides);
    }

    QString FluxShortcutCatalog::removeKey(const QString& id, const int index)
    {
        auto keys = editableKeys(id);
        if (index < 0 || index >= keys.size())
        {
            return {};
        }
        keys.removeAt(index);
        return setKeys(id, keys);
    }

    QString FluxShortcutCatalog::resetKeys(const QString& id)
    {
        if (!m_overrides.contains(id))
        {
            return {};
        }
        KeyMap overrides = m_overrides;
        overrides.remove(id);
        // A default key may meanwhile belong to another command: keep the shortcuts consistent
        if (const QString error = firstBlockingConflict(overrides); !error.isEmpty())
        {
            return error;
        }
        return store(overrides);
    }

    QString FluxShortcutCatalog::resetAll()
    {
        return m_overrides.isEmpty() ? QString() : store({});
    }

    QByteArray FluxShortcutCatalog::exportJson() const
    {
        QJsonObject shortcuts;
        for (const auto& entry : kShortcuts)
        {
            const QString id = idOf(entry);
            if (const auto it = m_overrides.constFind(id); it != m_overrides.cend())
            {
                QJsonArray keys;
                for (const auto& key : *it)
                {
                    keys.append(portableText(key));
                }
                shortcuts.insert(id, keys);
            }
        }
        const QJsonObject root{
            {QStringLiteral("format"), QString::fromLatin1(kFileFormat)},
            {QStringLiteral("version"), kFileVersion},
            {QStringLiteral("shortcuts"), shortcuts},
        };
        return QJsonDocument(root).toJson(QJsonDocument::Indented);
    }

    QVariantMap FluxShortcutCatalog::importJson(const QByteArray& json)
    {
        const auto failure = [](const QString& message)
        {
            return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("message"), message}};
        };

        QJsonParseError parseError{};
        const auto document = QJsonDocument::fromJson(json, &parseError);
        const QJsonObject root = document.object();
        if (parseError.error != QJsonParseError::NoError || !document.isObject()
            || root.value(QStringLiteral("format")).toString() != QLatin1String(kFileFormat)
            || !root.value(QStringLiteral("shortcuts")).isObject())
        {
            return failure(tr("The file is not a GitFlux keyboard shortcuts file."));
        }

        KeyMap overrides;
        int skippedCommands = 0;
        int skippedKeys = 0;
        const QJsonObject shortcuts = root.value(QStringLiteral("shortcuts")).toObject();
        for (auto it = shortcuts.constBegin(); it != shortcuts.constEnd(); ++it)
        {
            const QString id = it.key();
            if (!findEntry(id) || !it.value().isArray())
            {
                ++skippedCommands;
                continue;
            }
            QList<QKeySequence> keys;
            for (const auto& key : keysOfArray(it.value().toArray(), id, &skippedKeys))
            {
                if (validateKey(id, portableText(key)).isEmpty())
                {
                    keys.append(key);
                }
                else
                {
                    ++skippedKeys;
                }
            }
            if (keys != defaultKeySequences(id))
            {
                overrides.insert(id, keys);
            }
        }
        if (const QString conflict = firstBlockingConflict(overrides); !conflict.isEmpty())
        {
            return failure(tr("The file was not imported: %1").arg(conflict));
        }
        if (const QString error = store(overrides); !error.isEmpty())
        {
            return failure(error);
        }

        QString message = tr("Shortcuts imported: %1 customized commands.").arg(overrides.size());
        if (skippedCommands > 0 || skippedKeys > 0)
        {
            message += QLatin1Char(' ')
                + tr("Skipped: %1 unknown commands, %2 invalid keys.").arg(skippedCommands).arg(skippedKeys);
        }
        return QVariantMap{{QStringLiteral("ok"), true}, {QStringLiteral("message"), message}};
    }

    QString FluxShortcutCatalog::exportToFile(const QUrl& fileUrl) const
    {
        const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(exportJson()) < 0 || !file.commit())
        {
            return tr("Cannot write %1: %2").arg(path, file.errorString());
        }
        return {};
    }

    QVariantMap FluxShortcutCatalog::importFromFile(const QUrl& fileUrl)
    {
        const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
        {
            return QVariantMap{{QStringLiteral("ok"), false},
                               {QStringLiteral("message"), tr("Cannot read %1: %2").arg(path, file.errorString())}};
        }
        return importJson(file.readAll());
    }

    QList<QKeySequence> FluxShortcutCatalog::defaultKeySequences(const QString& id)
    {
        const auto* entry = findEntry(id);
        return entry ? defaultsOf(*entry) : QList<QKeySequence>{};
    }
} // namespace gf::desktop
