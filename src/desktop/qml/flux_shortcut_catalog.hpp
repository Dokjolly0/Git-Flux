#pragma once

#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace gf::desktop
{
    /// Keyboard shortcut catalog exposed to QML as the `FluxShortcuts` singleton (`import GitFlux.Native`).
    ///
    /// Every app command bound to a key lives in the table of the .cpp, under a stable id (`tabs.closeActive`,
    /// `terminal.clear`, ...). Views never spell a key themselves:
    /// - `Shortcut { sequences: FluxShortcuts.sequences("tabs.closeAll") }` for window-wide commands;
    /// - `FluxShortcuts.matches("terminal.clear", event.key, event.modifiers)` in Keys handlers, for commands that
    ///   only exist while a view has focus;
    /// - `qsTr("Close tab (%1)").arg(FluxShortcuts.label("tabs.closeActive"))` wherever a key is shown to the user.
    ///
    /// Each entry has a context: "window" (a QML Shortcut, active anywhere in the window) or the name of the view
    /// that handles it, e.g. "terminal". Two entries may share a key only in different contexts; a focused view
    /// claims its own keys from the window shortcuts by accepting the ShortcutOverride event (see actionFor()).
    ///
    /// Standard editing and navigation keys (Esc, Enter, arrows, copy / paste / select all, the pager's less-style
    /// keys) are platform conventions, not app commands, and stay in the views.
    class FluxShortcutCatalog final : public QObject
    {
        Q_OBJECT

    public:
        explicit FluxShortcutCatalog(QObject* parent = nullptr);

        /// Every shortcut id, in catalog order.
        Q_INVOKABLE [[nodiscard]] QStringList ids() const;

        /// True when `id` is in the catalog.
        Q_INVOKABLE [[nodiscard]] bool has(const QString& id) const;

        /// Key sequences of `id` in portable text ("Ctrl+Shift+W"), for Shortcut.sequences; empty (and a warning)
        /// for unknown ids.
        Q_INVOKABLE [[nodiscard]] QStringList sequences(const QString& id) const;

        /// First key sequence of `id` as shown to the user (native text); "" (and a warning) for unknown ids.
        Q_INVOKABLE [[nodiscard]] QString label(const QString& id) const;

        /// Translated description of the command, for a shortcut list.
        Q_INVOKABLE [[nodiscard]] QString title(const QString& id) const;

        /// Group of the command in a shortcut list: "general", "tabs", "history" or "terminal".
        Q_INVOKABLE [[nodiscard]] QString category(const QString& id) const;

        /// "window" or the view that handles the shortcut (e.g. "terminal").
        Q_INVOKABLE [[nodiscard]] QString context(const QString& id) const;

        /// True when a key press (KeyEvent.key / KeyEvent.modifiers) is one of the sequences of `id`.
        Q_INVOKABLE [[nodiscard]] bool matches(const QString& id, int key, int modifiers) const;

        /// Id of the shortcut of `context` bound to this key press, "" if none.
        Q_INVOKABLE [[nodiscard]] QString actionFor(const QString& context, int key, int modifiers) const;

        /// Key sequences of `id` (C++ side and tests); empty for unknown ids.
        [[nodiscard]] static QList<QKeySequence> keySequences(const QString& id);
    };
} // namespace gf::desktop
