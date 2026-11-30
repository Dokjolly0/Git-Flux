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
    /// Renders the bundled Lucide SVG icons with more than one color (`image://fluxicon/...`).
    ///
    /// Single-color icons do not go through here: FluxIcon tints them with IconImage, which is cheaper.
    /// This provider is only used when an icon gets an accent color different from its main color:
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

        /// Registers a provider on `engine` (no-op if one is already installed).
        static void install(QQmlEngine& engine);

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
