#include "desktop/qml/commit_graph_routes_item.hpp"

#include <QPointF>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace gf::desktop
{
    namespace
    {
        constexpr float kLaneWidth = 22.0f;
        constexpr float kLeftOffset = 14.0f;
        constexpr float kHalfLineWidth = 1.25f; // lineWidth = 2.5
        constexpr float kFeather = 0.75f;
        constexpr int kBezierSteps = 12;

        struct PremulColor
        {
            unsigned char r = 0;
            unsigned char g = 0;
            unsigned char b = 0;
            unsigned char a = 0;
        };

        [[nodiscard]] PremulColor toPremul(const QColor& c) noexcept
        {
            const float a = static_cast<float>(c.alphaF());
            return PremulColor{
                .r = static_cast<unsigned char>(std::lround(c.redF() * a * 255.0)),
                .g = static_cast<unsigned char>(std::lround(c.greenF() * a * 255.0)),
                .b = static_cast<unsigned char>(std::lround(c.blueF() * a * 255.0)),
                .a = static_cast<unsigned char>(std::lround(a * 255.0))
            };
        }

        [[nodiscard]] QSGGeometry::ColoredPoint2D makeVertex(const float x, const float y, const PremulColor c) noexcept
        {
            QSGGeometry::ColoredPoint2D v;
            v.set(x, y, c.r, c.g, c.b, c.a);
            return v;
        }

        void appendQuad(std::vector<QSGGeometry::ColoredPoint2D>& verts,
                        const QPointF& a, const PremulColor ca,
                        const QPointF& b, const PremulColor cb,
                        const QPointF& c, const PremulColor cc,
                        const QPointF& d, const PremulColor cd)
        {
            verts.push_back(makeVertex(static_cast<float>(a.x()), static_cast<float>(a.y()), ca));
            verts.push_back(makeVertex(static_cast<float>(b.x()), static_cast<float>(b.y()), cb));
            verts.push_back(makeVertex(static_cast<float>(c.x()), static_cast<float>(c.y()), cc));
            verts.push_back(makeVertex(static_cast<float>(a.x()), static_cast<float>(a.y()), ca));
            verts.push_back(makeVertex(static_cast<float>(c.x()), static_cast<float>(c.y()), cc));
            verts.push_back(makeVertex(static_cast<float>(d.x()), static_cast<float>(d.y()), cd));
        }

        void appendSegment(std::vector<QSGGeometry::ColoredPoint2D>& verts,
                           const QPointF& p0,
                           const QPointF& p1,
                           const PremulColor solid)
        {
            const double dx = p1.x() - p0.x();
            const double dy = p1.y() - p0.y();
            const double len = std::hypot(dx, dy);
            if (len < 1e-4) return;

            const double nx = -dy / len;
            const double ny = dx / len;

            const float coreHalf = std::max(0.25f, kHalfLineWidth - kFeather * 0.5f);
            const float outerHalf = kHalfLineWidth + kFeather * 0.5f;

            const QPointF nCore(nx * coreHalf, ny * coreHalf);
            const QPointF nOuter(nx * outerHalf, ny * outerHalf);
            constexpr PremulColor kZero{0, 0, 0, 0};

            // Core opaque strip
            appendQuad(verts, p0 - nCore, solid, p0 + nCore, solid, p1 + nCore, solid, p1 - nCore, solid);
            // Smooth AA feathers on both sides
            appendQuad(verts, p0 - nOuter, kZero, p0 - nCore, solid, p1 - nCore, solid, p1 - nOuter, kZero);
            appendQuad(verts, p0 + nCore, solid, p0 + nOuter, kZero, p1 + nOuter, kZero, p1 + nCore, solid);
        }

        void appendPolyline(std::vector<QSGGeometry::ColoredPoint2D>& verts,
                            const std::vector<QPointF>& pts,
                            const bool dashed,
                            const double dashLen,
                            const double gapLen,
                            const PremulColor color)
        {
            if (pts.size() < 2) return;

            if (!dashed)
            {
                for (std::size_t i = 0; i + 1 < pts.size(); ++i)
                {
                    appendSegment(verts, pts[i], pts[i + 1], color);
                }
                return;
            }

            const double period = dashLen + gapLen;
            if (period <= 1e-4) return;

            double dist = 0.0;
            for (std::size_t i = 0; i + 1 < pts.size(); ++i)
            {
                const QPointF& a = pts[i];
                const QPointF& b = pts[i + 1];
                const double segLen = std::hypot(b.x() - a.x(), b.y() - a.y());
                if (segLen < 1e-4) continue;

                double localPos = 0.0;
                while (localPos < segLen - 1e-4)
                {
                    const double phase = std::fmod(dist + localPos, period);
                    const bool drawing = phase < dashLen;
                    const double remPhase = drawing ? (dashLen - phase) : (period - phase);
                    const double step = std::min(remPhase, segLen - localPos);
                    if (drawing && step > 1e-4)
                    {
                        const double t0 = localPos / segLen;
                        const double t1 = (localPos + step) / segLen;
                        const QPointF s0(a.x() + (b.x() - a.x()) * t0, a.y() + (b.y() - a.y()) * t0);
                        const QPointF s1(a.x() + (b.x() - a.x()) * t1, a.y() + (b.y() - a.y()) * t1);
                        appendSegment(verts, s0, s1, color);
                    }
                    localPos += step;
                }
                dist += segLen;
            }
        }

        [[nodiscard]] std::vector<QPointF> sampleCubicBezier(const QPointF& p0,
                                                             const QPointF& c1,
                                                             const QPointF& c2,
                                                             const QPointF& p3)
        {
            std::vector<QPointF> pts;
            pts.reserve(kBezierSteps + 1);
            for (int i = 0; i <= kBezierSteps; ++i)
            {
                const double t = static_cast<double>(i) / static_cast<double>(kBezierSteps);
                const double u = 1.0 - t;
                const double b0 = u * u * u;
                const double b1 = 3.0 * u * u * t;
                const double b2 = 3.0 * u * t * t;
                const double b3 = t * t * t;
                pts.emplace_back(
                    b0 * p0.x() + b1 * c1.x() + b2 * c2.x() + b3 * p3.x(),
                    b0 * p0.y() + b1 * c1.y() + b2 * c2.y() + b3 * p3.y());
            }
            return pts;
        }
    } // namespace

    CommitGraphRoutesItem::CommitGraphRoutesItem(QQuickItem* parent)
        : QQuickItem(parent)
    {
        setFlag(ItemHasContents, true);
    }

    void CommitGraphRoutesItem::setRoutes(const QVariantList& routes)
    {
        if (m_routes == routes) return;
        m_routes = routes;
        emit routesChanged();
        update();
    }

    void CommitGraphRoutesItem::setCommitLane(const int lane)
    {
        if (m_commitLane == lane) return;
        m_commitLane = lane;
        emit commitLaneChanged();
        update();
    }

    void CommitGraphRoutesItem::setHasDecorations(const bool hasDecorations)
    {
        if (m_hasDecorations == hasDecorations) return;
        m_hasDecorations = hasDecorations;
        emit hasDecorationsChanged();
        update();
    }

    void CommitGraphRoutesItem::setIsStash(const bool isStash)
    {
        if (m_isStash == isStash) return;
        m_isStash = isStash;
        emit isStashChanged();
        update();
    }

    void CommitGraphRoutesItem::setConnectorColor(const QColor& color)
    {
        if (m_connectorColor == color) return;
        m_connectorColor = color;
        emit connectorColorChanged();
        update();
    }

    void CommitGraphRoutesItem::setFallbackColor(const QColor& color)
    {
        if (m_fallbackColor == color) return;
        m_fallbackColor = color;
        emit fallbackColorChanged();
        update();
    }

    void CommitGraphRoutesItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
    {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        if (newGeometry.size() != oldGeometry.size())
        {
            update();
        }
    }

    QSGNode* CommitGraphRoutesItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
    {
        auto* node = static_cast<QSGGeometryNode*>(oldNode);
        if (!node)
        {
            node = new QSGGeometryNode();
            auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
            geometry->setDrawingMode(QSGGeometry::DrawTriangles);
            node->setGeometry(geometry);
            node->setFlag(QSGNode::OwnsGeometry);

            auto* material = new QSGVertexColorMaterial();
            node->setMaterial(material);
            node->setFlag(QSGNode::OwnsMaterial);
        }

        const double h = height();
        const double centerY = h * 0.5;
        auto laneX = [](const int lane) -> double { return kLeftOffset + lane * kLaneWidth; };

        std::vector<QSGGeometry::ColoredPoint2D> verts;
        verts.reserve(static_cast<std::size_t>(m_routes.size() + 1) * 64);

        if (h > 0.0 && width() > 0.0)
        {
            if (m_hasDecorations)
            {
                const QColor connCol = m_connectorColor.isValid() ? m_connectorColor : m_fallbackColor;
                appendPolyline(verts,
                               {QPointF(0.0, centerY), QPointF(laneX(m_commitLane), centerY)},
                               m_isStash, 3.0, 3.0, toPremul(connCol));
            }

            for (const QVariant& rv : m_routes)
            {
                const QVariantMap r = rv.toMap();
                const int fromLane = r.value(QStringLiteral("fromLane")).toInt();
                const int toLane = r.value(QStringLiteral("toLane")).toInt();
                const int type = r.value(QStringLiteral("type")).toInt();
                const bool dashed = r.value(QStringLiteral("dashed")).toBool();
                const QString colorStr = r.value(QStringLiteral("color")).toString();
                QColor col(colorStr);
                if (!col.isValid()) col = m_fallbackColor;
                const PremulColor premul = toPremul(col);

                const double x1 = laneX(fromLane);
                const double x2 = laneX(toLane);

                if (type == 0)
                {
                    appendPolyline(verts, {QPointF(x1, 0.0), QPointF(x2, h)}, dashed, 4.0, 3.0, premul);
                }
                else if (type == 2)
                {
                    if (fromLane == toLane)
                    {
                        appendPolyline(verts, {QPointF(x1, 0.0), QPointF(x1, centerY)}, dashed, 4.0, 3.0, premul);
                    }
                    else
                    {
                        const auto pts = sampleCubicBezier(
                            QPointF(x1, 0.0), QPointF(x1, centerY * 0.5),
                            QPointF(x2, centerY * 0.5), QPointF(x2, centerY));
                        appendPolyline(verts, pts, dashed, 4.0, 3.0, premul);
                    }
                }
                else if (type == 1)
                {
                    if (fromLane == toLane)
                    {
                        appendPolyline(verts, {QPointF(x1, centerY), QPointF(x1, h)}, dashed, 4.0, 3.0, premul);
                    }
                    else
                    {
                        const auto pts = sampleCubicBezier(
                            QPointF(x1, centerY), QPointF(x1, centerY + (h - centerY) * 0.5),
                            QPointF(x2, centerY + (h - centerY) * 0.5), QPointF(x2, h));
                        appendPolyline(verts, pts, dashed, 4.0, 3.0, premul);
                    }
                }
            }
        }

        auto* geometry = node->geometry();
        geometry->allocate(static_cast<int>(verts.size()));
        if (!verts.empty())
        {
            std::memcpy(geometry->vertexDataAsColoredPoint2D(),
                        verts.data(),
                        verts.size() * sizeof(QSGGeometry::ColoredPoint2D));
        }
        node->markDirty(QSGNode::DirtyGeometry);
        return node;
    }
} // namespace gf::desktop
