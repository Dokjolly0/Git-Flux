#pragma once

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>

class QQmlEngine;

namespace gf::desktop
{
    /// Icon support for QML: the Lucide icon font and the two-color renderer (`image://fluxicon/...`).
    ///
    /// Single-color icons are glyphs of the bundled Lucide font subset (family "lucide"): FluxIcon is a Text, so an
    /// icon costs like plain text. The font is registered once per process by install().
    /// The image provider is only used when an icon gets an accent color different from its main color:
    ///  - `currentColor` (the stroke inherited by every element) becomes the primary color;
    ///  - elements marked `data-layer="accent"` in the SVG get the accent color.
    ///
    /// Image id: `<percent-encoded SVG url>?p=<primary>&a=<accent>` (colors as `#rrggbb` / `#aarrggbb`).
    /// The rendered images are cached by the QML pixmap cache (per URL and size); the provider itself only
    /// keeps the SVG sources in memory, so each file is read once.
    class FluxIconProvider final : public QQuickImageProvider
    {
    public:
        static constexpr const char* kProviderId = "fluxicon";

        FluxIconProvider();

        QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

        static constexpr const char* kIconFontFamily = "lucide";
        static constexpr const char* kIconFontResource = ":/qt/qml/GitFlux/Desktop/src/desktop/ui/qml/icons/lucide-icons.ttf";

        /// Registers the image provider on `engine` (once) and the icon font in the process (once).
        /// `iconFontPath` overrides the font location (tests and benchmarks load the QML from the source tree).
        static void install(QQmlEngine& engine, const QString& iconFontPath = {});

        /// Registers the icon font from `path` if no font of family "lucide" is registered yet.
        /// Returns true when the family is available.
        static bool registerIconFont(const QString& path);

        /// SVG source with the colors applied (exposed for tests and benchmarks).
        [[nodiscard]] static QByteArray recolor(const QByteArray& svg, const QColor& primary, const QColor& accent);

        /// Renders `svg` at `size` pixels (transparent background).
        [[nodiscard]] static QImage render(const QByteArray& svg, const QSize& size);

    private:
        [[nodiscard]] QByteArray loadSource(const QString& url);

        QMutex m_mutex;                       // requestImage may run on the QML image loader thread
        QHash<QString, QByteArray> m_sources; // svg url -> file contents
    };
} // namespace gf::desktop
