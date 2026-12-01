#include "desktop/qml/flux_shortcut_catalog.hpp"

#include <QCoreApplication>
#include <QKeyCombination>
#include <QLoggingCategory>

#include <array>
#include <string_view>

namespace gf::desktop
{
    namespace
    {
        Q_LOGGING_CATEGORY(lcShortcuts, "gitflux.shortcuts")

        constexpr const char* kTrContext = "FluxShortcuts";

        struct ShortcutEntry
        {
            std::string_view id;
            std::string_view category;
            std::string_view context;
            const char* title; // translated in the "FluxShortcuts" context
            // Default keys: portable text first (empty = unused), then the platform bindings of a standard key
            std::array<std::string_view, 4> keys;
            QKeySequence::StandardKey standardKey = QKeySequence::UnknownKey;
        };

        // The one place where the app's keyboard shortcuts are defined.
        constexpr ShortcutEntry kShortcuts[] = {
            // ---- General (whole window)
            {"app.quickOpen", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Quick open repositories and groups"), {{"Ctrl+P", "Ctrl+Shift+P"}}},
            {"app.settings", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Open settings"), {{"Ctrl+,"}}},
            {"app.addRepository", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Add a local repository"), {{}}, QKeySequence::Open},
            {"app.cloneRepository", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Clone a remote repository"), {{"Ctrl+Shift+O"}}, QKeySequence::New},
            {"app.refresh", "general", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Refresh"), {{}}, QKeySequence::Refresh},

            // ---- Repository tabs
            {"tabs.closeActive", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Close the active tab"), {{"Ctrl+W"}}},
            {"tabs.closeAll", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Close all tabs"), {{"Ctrl+Shift+W"}}},
            {"tabs.closeGroup", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Close the tabs of the active tab's group"), {{"Ctrl+Alt+W"}}},
            {"tabs.reopenClosed", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Reopen the last closed tabs"), {{"Ctrl+Shift+T"}}},
            // Shift+Tab arrives as Backtab on Windows and X11: "previous" lists both spellings. Alt+arrows also
            // work on compact keyboards without PgUp/PgDown (and are the JetBrains IDEs' tab keys)
            {"tabs.next", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Next tab"), {{"Ctrl+Tab", "Alt+Right", "Ctrl+PgDown"}}},
            {"tabs.previous", "tabs", "window",
             QT_TRANSLATE_NOOP("FluxShortcuts", "Previous tab"),
             {{"Ctrl+Shift+Tab", "Ctrl+Shift+Backtab", "Alt+Left", "Ctrl+PgUp"}}},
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
        };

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

        QList<QKeySequence> sequencesOf(const ShortcutEntry& entry)
        {
            QList<QKeySequence> result;
            for (const auto text : entry.keys)
            {
                if (text.empty())
                {
                    continue;
                }
                result.append(QKeySequence::fromString(
                    QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())), QKeySequence::PortableText));
            }
            if (entry.standardKey != QKeySequence::UnknownKey)
            {
                for (const auto& binding : QKeySequence::keyBindings(entry.standardKey))
                {
                    if (!result.contains(binding))
                    {
                        result.append(binding);
                    }
                }
            }
            return result;
        }

        bool sequencesMatch(const ShortcutEntry& entry, const int key, const int modifiers)
        {
            // KeyEvent.modifiers also flags keypad keys and AltGr layouts: only the command modifiers count
            const auto commandModifiers = Qt::KeyboardModifiers(modifiers)
                & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
            const QKeyCombination pressed(commandModifiers, static_cast<Qt::Key>(key));
            for (const auto& sequence : sequencesOf(entry))
            {
                if (sequence.count() == 1 && sequence[0] == pressed)
                {
                    return true;
                }
            }
            return false;
        }

        QString toQString(const std::string_view text)
        {
            return QString::fromLatin1(text.data(), static_cast<qsizetype>(text.size()));
        }
    } // namespace

    FluxShortcutCatalog::FluxShortcutCatalog(QObject* parent)
        : QObject(parent)
    {
    }

    QStringList FluxShortcutCatalog::ids() const
    {
        QStringList result;
        result.reserve(static_cast<qsizetype>(std::size(kShortcuts)));
        for (const auto& entry : kShortcuts)
        {
            result.append(toQString(entry.id));
        }
        return result;
    }

    bool FluxShortcutCatalog::has(const QString& id) const
    {
        return findEntry(id) != nullptr;
    }

    QStringList FluxShortcutCatalog::sequences(const QString& id) const
    {
        QStringList result;
        for (const auto& sequence : keySequences(id))
        {
            result.append(sequence.toString(QKeySequence::PortableText));
        }
        if (result.isEmpty())
        {
            (void)findEntryOrWarn(id);
        }
        return result;
    }

    QString FluxShortcutCatalog::label(const QString& id) const
    {
        const auto* entry = findEntryOrWarn(id);
        if (!entry)
        {
            return {};
        }
        const auto all = sequencesOf(*entry);
        return all.isEmpty() ? QString() : all.first().toString(QKeySequence::NativeText);
    }

    QString FluxShortcutCatalog::title(const QString& id) const
    {
        const auto* entry = findEntryOrWarn(id);
        return entry ? QCoreApplication::translate(kTrContext, entry->title) : QString();
    }

    QString FluxShortcutCatalog::category(const QString& id) const
    {
        const auto* entry = findEntryOrWarn(id);
        return entry ? toQString(entry->category) : QString();
    }

    QString FluxShortcutCatalog::context(const QString& id) const
    {
        const auto* entry = findEntryOrWarn(id);
        return entry ? toQString(entry->context) : QString();
    }

    bool FluxShortcutCatalog::matches(const QString& id, const int key, const int modifiers) const
    {
        const auto* entry = findEntryOrWarn(id);
        return entry && sequencesMatch(*entry, key, modifiers);
    }

    QString FluxShortcutCatalog::actionFor(const QString& context, const int key, const int modifiers) const
    {
        const QByteArray utf8 = context.toUtf8();
        const std::string_view contextKey(utf8.constData(), static_cast<std::size_t>(utf8.size()));
        for (const auto& entry : kShortcuts)
        {
            if (entry.context == contextKey && sequencesMatch(entry, key, modifiers))
            {
                return toQString(entry.id);
            }
        }
        return {};
    }

    QList<QKeySequence> FluxShortcutCatalog::keySequences(const QString& id)
    {
        const auto* entry = findEntry(id);
        return entry ? sequencesOf(*entry) : QList<QKeySequence>{};
    }
} // namespace gf::desktop
