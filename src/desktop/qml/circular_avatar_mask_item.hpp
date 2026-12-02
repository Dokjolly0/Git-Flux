#pragma once

#include <QColor>
#include <QQuickItem>

namespace gf::desktop
{
    /// Native Qt Scene Graph circular mask and ring overlay for FluxAvatarBadge.
    /// Replaces the per-avatar QML Canvas to eliminate Context2D / FBO texture allocations.
    class CircularAvatarMaskItem : public QQuickItem
    {
        Q_OBJECT

        Q_PROPERTY(QColor maskColor READ maskColor WRITE setMaskColor NOTIFY maskColorChanged)
        Q_PROPERTY(QColor ringColor READ ringColor WRITE setRingColor NOTIFY ringColorChanged)
        Q_PROPERTY(qreal ringWidth READ ringWidth WRITE setRingWidth NOTIFY ringWidthChanged)

    public:
        explicit CircularAvatarMaskItem(QQuickItem* parent = nullptr);

        [[nodiscard]] QColor maskColor() const noexcept { return m_maskColor; }
        void setMaskColor(const QColor& color);

        [[nodiscard]] QColor ringColor() const noexcept { return m_ringColor; }
        void setRingColor(const QColor& color);

        [[nodiscard]] qreal ringWidth() const noexcept { return m_ringWidth; }
        void setRingWidth(qreal width);

    signals:
        void maskColorChanged();
        void ringColorChanged();
        void ringWidthChanged();

    protected:
        QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
        void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

    private:
        QColor m_maskColor{Qt::black};
        QColor m_ringColor{Qt::transparent};
        qreal m_ringWidth = 0.0;
    };
} // namespace gf::desktop
