#pragma once

#include <QHash>
#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQmlPropertyMap>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

namespace gf::desktop
{
    class SettingsViewModel;

    /// Keyboard shortcut catalog exposed to QML as the `FluxShortcuts` singleton (`import GitFlux.Native`).
    ///
    /// Every app command bound to a key lives in the table of the .cpp, under a stable id (`tabs.closeActive`,
    /// `terminal.clear`, ...). The ids are also the persistent keys of the user's customizations
    /// (`shortcuts.<id>` settings): never rename one. Views never spell a key themselves:
    /// - `Shortcut { sequences: FluxShortcuts.keys["tabs.closeAll"] }` for window-wide commands;
    /// - `FluxShortcuts.matches("terminal.clear", event.key, event.modifiers)` in Keys handlers, for commands that
    ///   only exist while a view has focus;
    /// - `qsTr("Close tab (%1)").arg(FluxShortcuts.labels["tabs.closeActive"])` wherever a key is shown.
    /// `keys` and `labels` are property maps, so bindings follow the user's customizations at once.
    ///
    /// Each entry has a context: "window" (a QML Shortcut, active anywhere in the window) or the name of the view
    /// that handles it, e.g. "terminal". Two entries may share a key only in different contexts; a focused view
    /// claims its own keys from the window shortcuts by accepting the ShortcutOverride event (see actionFor()).
    ///
    /// Customization: each command has a list of single-chord keys (alternatives). The defaults come from the
    /// table; the user's lists live in SettingsViewModel::shortcutOverrides (a JSON array of portable key texts,
    /// e.g. `["Ctrl+K","Alt+K"]`; `[]` = no key) and are edited through setKeys() / assignKey() / removeKey().
    /// Without a linked SettingsViewModel (tests) the customizations are kept in memory.
    ///
    /// Standard editing and navigation keys (Esc, Enter, arrows, copy / paste / select all, the pager's less-style
    /// keys) are platform conventions, not app commands, and stay in the views; they cannot be assigned.
    class FluxShortcutCatalog final : public QObject
    {
        Q_OBJECT

        /// id -> key sequences (portable text) for Shortcut.sequences, customizations included.
        Q_PROPERTY(QQmlPropertyMap* keys READ keys CONSTANT)
        /// id -> first key as shown to the user (native text), "" when the command has no key.
        Q_PROPERTY(QQmlPropertyMap* labels READ labels CONSTANT)
        /// Bumped at every customization change, for views that list the catalog (Settings, cheat sheet).
        Q_PROPERTY(int revision READ revision NOTIFY bindingsChanged)
        /// Categories in display order ("general", "tabs", "history", "terminal").
        Q_PROPERTY(QStringList categories READ categories CONSTANT)

    public:
        explicit FluxShortcutCatalog(QObject* parent = nullptr);
        ~FluxShortcutCatalog() override;

        /// Follows the customizations stored in `settings` and writes changes there (nullptr: in memory).
        void setSettingsViewModel(SettingsViewModel* settings);

        [[nodiscard]] QQmlPropertyMap* keys() const noexcept { return m_keys; }
        [[nodiscard]] QQmlPropertyMap* labels() const noexcept { return m_labels; }
        [[nodiscard]] int revision() const noexcept { return m_revision; }
        [[nodiscard]] QStringList categories() const;

        /// Every shortcut id, in catalog order.
        Q_INVOKABLE [[nodiscard]] QStringList ids() const;

        /// True when `id` is in the catalog.
        Q_INVOKABLE [[nodiscard]] bool has(const QString& id) const;

        /// Current key sequences of `id` in portable text, including the platform spellings Qt needs to match
        /// them (Shift+Tab also as Shift+Backtab); empty (and a warning) for unknown ids. Not reactive: QML
        /// binds to `keys` instead.
        Q_INVOKABLE [[nodiscard]] QStringList sequences(const QString& id) const;

        /// First current key of `id` as shown to the user (native text); "" without keys or for unknown ids.
        /// Not reactive: QML binds to `labels` instead.
        Q_INVOKABLE [[nodiscard]] QString label(const QString& id) const;

        /// Translated description of the command, for a shortcut list.
        Q_INVOKABLE [[nodiscard]] QString title(const QString& id) const;

        /// Group of the command in a shortcut list: "general", "tabs", "history" or "terminal".
        Q_INVOKABLE [[nodiscard]] QString category(const QString& id) const;

        /// Translated name of a category.
        Q_INVOKABLE [[nodiscard]] QString categoryTitle(const QString& category) const;

        /// "window" or the view that handles the shortcut (e.g. "terminal").
        Q_INVOKABLE [[nodiscard]] QString context(const QString& id) const;

        /// True when a key press (KeyEvent.key / KeyEvent.modifiers) is one of the current keys of `id`.
        Q_INVOKABLE [[nodiscard]] bool matches(const QString& id, int key, int modifiers) const;

        /// Id of the shortcut of `context` bound to this key press, "" if none.
        Q_INVOKABLE [[nodiscard]] QString actionFor(const QString& context, int key, int modifiers) const;

        // ---- Customization

        /// Current keys of `id` (portable text, one chord each, no platform duplicates), in the user's order.
        Q_INVOKABLE [[nodiscard]] QStringList editableKeys(const QString& id) const;
        /// Default keys of `id`, same format as editableKeys().
        Q_INVOKABLE [[nodiscard]] QStringList defaultKeys(const QString& id) const;
        /// True when the keys of `id` differ from the defaults.
        Q_INVOKABLE [[nodiscard]] bool isCustomized(const QString& id) const;
        /// True when at least one command is customized.
        Q_INVOKABLE [[nodiscard]] bool hasCustomizations() const;

        /// A portable key text as shown to the user ("Ctrl+Shift+K", "⌘K" on macOS).
        Q_INVOKABLE [[nodiscard]] QString keyLabel(const QString& portableKey) const;

        /// Key recorder: the chord of a key press in portable text ("Ctrl+Shift+K"), "" while only modifiers are
        /// held (or for keys that cannot be recorded). Shift+Backtab is normalized to Shift+Tab.
        Q_INVOKABLE [[nodiscard]] QString keyFromEvent(int key, int modifiers) const;
        /// Key recorder: the modifiers held so far, as shown to the user ("Ctrl+Shift+"), "" for none.
        Q_INVOKABLE [[nodiscard]] QString modifiersLabel(int modifiers) const;

        /// Why `portableKey` cannot be assigned to `id` (translated), "" when it can: not a single chord, no
        /// Ctrl / Alt / Meta (function keys excepted), or reserved for text editing.
        Q_INVOKABLE [[nodiscard]] QString validateKey(const QString& id, const QString& portableKey) const;

        /// Other commands that use `portableKey`: [{id, title, blocking}]. Blocking: same context, the key
        /// cannot be shared. Not blocking: a window command and a view command, the view wins while focused.
        Q_INVOKABLE [[nodiscard]] QVariantList conflicts(const QString& id, const QString& portableKey) const;

        /// Replaces the keys of `id` (an empty list removes every key). Returns "" on success or the translated
        /// reason of the refusal (invalid key, key used by another command of the same context, storage error).
        Q_INVOKABLE QString setKeys(const QString& id, const QStringList& portableKeys);
        /// Puts `portableKey` at `index` of the keys of `id` (index < 0 or past the end: appended). With
        /// `replaceConflicts` the key is first removed from the commands that block it; otherwise they refuse it.
        Q_INVOKABLE QString assignKey(const QString& id, int index, const QString& portableKey, bool replaceConflicts);
        /// Removes the key at `index` of `id`.
        Q_INVOKABLE QString removeKey(const QString& id, int index);
        /// Back to the default keys of `id` / of every command.
        Q_INVOKABLE QString resetKeys(const QString& id);
        Q_INVOKABLE QString resetAll();

        /// Customizations as a JSON document ({"format": "gitflux-shortcuts", "version": 1, "shortcuts": {...}}).
        [[nodiscard]] QByteArray exportJson() const;
        /// Replaces every customization with those of `json` (commands it does not list go back to their
        /// defaults). Unknown commands and invalid keys are skipped; a document that would bind a key twice in
        /// the same context is refused as a whole. Returns {ok: bool, message: string (translated)}.
        QVariantMap importJson(const QByteArray& json);
        /// exportJson() to a file; "" on success or the translated error.
        Q_INVOKABLE QString exportToFile(const QUrl& fileUrl) const;
        /// importJson() from a file.
        Q_INVOKABLE QVariantMap importFromFile(const QUrl& fileUrl);

        /// Default key sequences of `id` (C++ side and tests); empty for unknown ids.
        [[nodiscard]] static QList<QKeySequence> defaultKeySequences(const QString& id);

    signals:
        void bindingsChanged();

    private:
        using KeyMap = QHash<QString, QList<QKeySequence>>; // id -> customized keys

        [[nodiscard]] QList<QKeySequence> currentKeys(const QString& id) const;
        [[nodiscard]] KeyMap keysWith(const QString& id, const QList<QKeySequence>& keys) const;
        [[nodiscard]] QString firstBlockingConflict(const KeyMap& overrides) const;
        QString store(const KeyMap& overrides);
        void reloadFromSettings();
        void apply(KeyMap overrides);

        QQmlPropertyMap* m_keys;
        QQmlPropertyMap* m_labels;
        KeyMap m_overrides;
        QPointer<SettingsViewModel> m_settings;
        int m_revision = 0;
    };
} // namespace gf::desktop
