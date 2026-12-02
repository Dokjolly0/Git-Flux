#include "desktop/theme/flux_icon_provider.hpp"

#include <QFile>
#include <QFontDatabase>
#include <QMutexLocker>
#include <QPainter>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QUrl>
#include <QUrlQuery>

namespace gf::desktop
{
    namespace
    {
        constexpr int kDefaultSize = 16;

        /// `#rrggbb` for opaque colors, `#aarrggbb` otherwise (SVG renderers accept both through QColor).
        [[nodiscard]] QByteArray svgColor(const QColor& color)
        {
            return color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb).toLatin1();
        }

        /// qrc:/... -> :/..., file:///... -> local path, anything else unchanged.
        [[nodiscard]] QString toFilePath(const QString& url)
        {
            const QUrl parsed(url);
            if (parsed.scheme() == QLatin1String("qrc"))
            {
                return QLatin1Char(':') + parsed.path();
            }
            if (parsed.isLocalFile())
            {
                return parsed.toLocalFile();
            }
            return url;
        }
    } // namespace

    FluxIconProvider::FluxIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Image)
    {
    }

    void FluxIconProvider::install(QQmlEngine& engine, const QString& iconFontPath)
    {
        if (engine.imageProvider(QString::fromLatin1(kProviderId)) == nullptr)
        {
            engine.addImageProvider(QString::fromLatin1(kProviderId), new FluxIconProvider());
        }
        registerIconFont(iconFontPath.isEmpty() ? QString::fromLatin1(kIconFontResource) : iconFontPath);
    }

    bool FluxIconProvider::registerIconFont(const QString& path)
    {
        static bool registered = false; // process-wide: QFontDatabase is shared by every engine
        if (!registered)
        {
            const int id = QFontDatabase::addApplicationFont(path);
            registered = id >= 0
                && QFontDatabase::applicationFontFamilies(id).contains(QString::fromLatin1(kIconFontFamily));
            if (!registered)
            {
                qWarning("FluxIconProvider: icon font not available at %s", qUtf8Printable(path));
            }
        }
        return registered;
    }

    QByteArray FluxIconProvider::recolor(const QByteArray& svg, const QColor& primary, const QColor& accent)
    {
        // Elements of the accent layer get their own stroke (it overrides the one inherited from the root)
        static const QRegularExpression accentElement(
            QStringLiteral(R"((<[a-zA-Z]+\b[^>]*?\sdata-layer="accent")([^>]*?)\s*(/?>))"));
        static const QRegularExpression strokeAttr(QStringLiteral(R"(\sstroke="[^"]*")"));

        const QString text = QString::fromUtf8(svg);
        const QString accentStroke = QStringLiteral(" stroke=\"%1\" ").arg(QString::fromLatin1(svgColor(accent)));
        QString result;
        result.reserve(text.size() + 64);
        qsizetype last = 0;
        auto it = accentElement.globalMatch(text);
        while (it.hasNext())
        {
            const auto m = it.next();
            QString element = m.captured(1) + m.captured(2);
            element.remove(strokeAttr);
            result += text.mid(last, m.capturedStart() - last);
            result += element + accentStroke + m.captured(3);
            last = m.capturedEnd();
        }
        result += text.mid(last);

        // Everything else inherits currentColor from the root element
        QByteArray out = result.toUtf8();
        out.replace("currentColor", svgColor(primary));
        return out;
    }

    QImage FluxIconProvider::render(const QByteArray& svg, const QSize& size)
    {
        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QSvgRenderer renderer(svg);
        if (!renderer.isValid())
        {
            return {};
        }
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(size)));
        return image;
    }

    QByteArray FluxIconProvider::loadSource(const QString& url)
    {
        QMutexLocker lock(&m_mutex);
        if (const auto it = m_sources.constFind(url); it != m_sources.constEnd())
        {
            return *it;
        }
        QFile file(toFilePath(url));
        QByteArray data;
        if (file.open(QIODevice::ReadOnly))
        {
            data = file.readAll();
        }
        m_sources.insert(url, data);
        return data;
    }

    QImage FluxIconProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
    {
        const qsizetype queryStart = id.indexOf(QLatin1Char('?'));
        const QString encodedUrl = queryStart < 0 ? id : id.left(queryStart);
        const QUrlQuery query(queryStart < 0 ? QString() : id.mid(queryStart + 1));

        const QColor primary(query.queryItemValue(QStringLiteral("p"), QUrl::FullyDecoded));
        QColor accent(query.queryItemValue(QStringLiteral("a"), QUrl::FullyDecoded));
        if (!accent.isValid())
        {
            accent = primary;
        }

        const QByteArray source = loadSource(QUrl::fromPercentEncoding(encodedUrl.toUtf8()));
        const QSize target(requestedSize.width() > 0 ? requestedSize.width() : kDefaultSize,
                           requestedSize.height() > 0 ? requestedSize.height() : kDefaultSize);
        if (size)
        {
            *size = target;
        }
        if (source.isEmpty() || !primary.isValid())
        {
            return {};
        }
        return render(recolor(source, primary, accent), target);
    }
} // namespace gf::desktop
