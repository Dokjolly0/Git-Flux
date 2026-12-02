#pragma once

#include <QColor>
#include <QQuickItem>
#include <QVariantList>

namespace gf::desktop
{
    /// Native Qt Scene Graph renderer for commit graph lane routes and horizontal badge connectors.
    /// Replaces per-row QML Canvas items to avoid per-row Context2D / FBO texture churn on repo switches.
    class CommitGraphRoutesItem : public QQuickItem
    {
        Q_OBJECT

        Q_PROPERTY(QVariantList routes READ routes WRITE setRoutes NOTIFY routesChanged)
        Q_PROPERTY(int commitLane READ commitLane WRITE setCommitLane NOTIFY commitLaneChanged)
        Q_PROPERTY(bool hasDecorations READ hasDecorations WRITE setHasDecorations NOTIFY hasDecorationsChanged)
        Q_PROPERTY(bool isStash READ isStash WRITE setIsStash NOTIFY isStashChanged)
        Q_PROPERTY(QColor connectorColor READ connectorColor WRITE setConnectorColor NOTIFY connectorColorChanged)
        Q_PROPERTY(QColor fallbackColor READ fallbackColor WRITE setFallbackColor NOTIFY fallbackColorChanged)

    public:
        explicit CommitGraphRoutesItem(QQuickItem* parent = nullptr);

        [[nodiscard]] QVariantList routes() const { return m_routes; }
        void setRoutes(const QVariantList& routes);

        [[nodiscard]] int commitLane() const noexcept { return m_commitLane; }
        void setCommitLane(int lane);

        [[nodiscard]] bool hasDecorations() const noexcept { return m_hasDecorations; }
        void setHasDecorations(bool hasDecorations);

        [[nodiscard]] bool isStash() const noexcept { return m_isStash; }
        void setIsStash(bool isStash);

        [[nodiscard]] QColor connectorColor() const noexcept { return m_connectorColor; }
        void setConnectorColor(const QColor& color);

        [[nodiscard]] QColor fallbackColor() const noexcept { return m_fallbackColor; }
        void setFallbackColor(const QColor& color);

    signals:
        void routesChanged();
        void commitLaneChanged();
        void hasDecorationsChanged();
        void isStashChanged();
        void connectorColorChanged();
        void fallbackColorChanged();

    protected:
        QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
        void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

    private:
        QVariantList m_routes;
        int m_commitLane = 0;
        bool m_hasDecorations = false;
        bool m_isStash = false;
        QColor m_connectorColor{QStringLiteral("#06B6D4")};
        QColor m_fallbackColor{QStringLiteral("#06B6D4")};
    };
} // namespace gf::desktop
