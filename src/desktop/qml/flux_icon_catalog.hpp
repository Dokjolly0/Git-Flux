#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace gf::desktop
{
    /// Icon catalog exposed to QML as the `FluxIcons` singleton (`import GitFlux.Native`).
    ///
    /// Views only use app icon names (`close`, `branch`, `stash`, ...): this class maps them to the bundled Lucide
    /// icons, as a glyph of the icon font (single-color icons, see FluxIcon.qml) or as an SVG file (two-color
    /// icons, rendered by FluxIconProvider). To change an icon, or the whole set, edit the table in the .cpp and
    /// regenerate the font subset with tools/icons/update_icon_font.py.
    class FluxIconCatalog final : public QObject
    {
        Q_OBJECT

    public:
        explicit FluxIconCatalog(QObject* parent = nullptr);

        /// True when `name` is in the catalog.
        Q_INVOKABLE [[nodiscard]] bool has(const QString& name) const;

        /// Text of the glyph of `name` in the "lucide" icon font; "" (and a warning) for unknown names.
        Q_INVOKABLE [[nodiscard]] QString glyph(const QString& name) const;

        /// URL of the SVG of `name` (used for two-color icons); empty (and a warning) for unknown names.
        Q_INVOKABLE [[nodiscard]] QUrl url(const QString& name) const;

        /// Lucide file name (without extension) of `name`; "" for unknown names.
        Q_INVOKABLE [[nodiscard]] QString fileFor(const QString& name) const;

        /// Every app icon name, in catalog order.
        Q_INVOKABLE [[nodiscard]] QStringList names() const;

        /// Directory URL of the bundled SVGs, ending with '/'. Defaults to the app resources; tests and benchmarks
        /// that load the QML from the source tree point it there.
        static void setIconBaseUrl(const QUrl& directoryUrl);
        [[nodiscard]] static QUrl iconBaseUrl();
    };
} // namespace gf::desktop
