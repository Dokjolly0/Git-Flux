#include "desktop/qml/circular_avatar_mask_item.hpp"

#include <QPointF>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace gf::desktop
{
    namespace
    {
        constexpr int kSegments = 32;
        constexpr double kTwoPi = 6.28318530717958647692;
        constexpr double kFeather = 0.85;

        struct PremulColor
        {
            unsigned char r = 0;
            unsigned char g = 0;
            unsigned char b = 0;
            unsigned char a = 0;
        };

        [[nodiscard]] PremulColor toPremul(const QColor& c) noexcept
        {
            const double a = c.alphaF();
            return PremulColor{
                .r = static_cast<unsigned char>(std::lround(c.redF() * a * 255.0)),
                .g = static_cast<unsigned char>(std::lround(c.greenF() * a * 255.0)),
                .b = static_cast<unsigned char>(std::lround(c.blueF() * a * 255.0)),
                .a = static_cast<unsigned char>(std::lround(a * 255.0))
            };
        }

        [[nodiscard]] QSGGeometry::ColoredPoint2D makeVertex(const double x, const double y, const PremulColor c) noexcept
        {
            QSGGeometry::ColoredPoint2D v;
            v.set(static_cast<float>(x), static_cast<float>(y), c.r, c.g, c.b, c.a);
            return v;
        }

        void appendQuad(std::vector<QSGGeometry::ColoredPoint2D>& verts,
                        const QPointF& a, const PremulColor ca,
                        const QPointF& b, const PremulColor cb,
                        const QPointF& c, const PremulColor cc,
                        const QPointF& d, const PremulColor cd)
        {
            verts.push_back(makeVertex(a.x(), a.y(), ca));
            verts.push_back(makeVertex(b.x(), b.y(), cb));
            verts.push_back(makeVertex(c.x(), c.y(), cc));
            verts.push_back(makeVertex(a.x(), a.y(), ca));
            verts.push_back(makeVertex(c.x(), c.y(), cc));
            verts.push_back(makeVertex(d.x(), d.y(), cd));
        }

        [[nodiscard]] QPointF rayToBox(const double cx, const double cy,
                                       const double halfW, const double halfH,
                                       const double cosA, const double sinA) noexcept
        {
            const double tx = (std::abs(cosA) > 1e-6) ? (halfW / std::abs(cosA)) : 1e9;
            const double ty = (std::abs(sinA) > 1e-6) ? (halfH / std::abs(sinA)) : 1e9;
            const double t = std::min(tx, ty);
            return QPointF(cx + cosA * t, cy + sinA * t);
        }
    } // namespace

    CircularAvatarMaskItem::CircularAvatarMaskItem(QQuickItem* parent)
        : QQuickItem(parent)
    {
        setFlag(ItemHasContents, true);
    }

    void CircularAvatarMaskItem::setMaskColor(const QColor& color)
    {
        if (m_maskColor == color) return;
        m_maskColor = color;
        emit maskColorChanged();
        update();
    }

    void CircularAvatarMaskItem::setRingColor(const QColor& color)
    {
        if (m_ringColor == color) return;
        m_ringColor = color;
        emit ringColorChanged();
        update();
    }

    void CircularAvatarMaskItem::setRingWidth(const qreal width)
    {
        if (qFuzzyCompare(m_ringWidth, width)) return;
        m_ringWidth = width;
        emit ringWidthChanged();
        update();
    }

    void CircularAvatarMaskItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
    {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        if (newGeometry.size() != oldGeometry.size())
        {
            update();
        }
    }

    QSGNode* CircularAvatarMaskItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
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

        const double w = width();
        const double h = height();
        const double cx = w * 0.5;
        const double cy = h * 0.5;
        const double r = std::min(w, h) * 0.5 - 0.5;

        std::vector<QSGGeometry::ColoredPoint2D> verts;

        if (r > 0.0 && w > 0.0 && h > 0.0)
        {
            constexpr PremulColor kZero{0, 0, 0, 0};
            const PremulColor maskCol = toPremul(m_maskColor);
            const bool drawRing = m_ringWidth > 0.0 && m_ringColor.alpha() > 0;
            const PremulColor ringCol = drawRing ? toPremul(m_ringColor) : kZero;

            verts.reserve(static_cast<std::size_t>(kSegments) * (drawRing ? 30 : 12));

            // 1) Corner mask outside the circle (opaque outside r, smooth AA feather from r - kFeather to r)
            const double rInnerMask = std::max(0.0, r - kFeather);
            for (int i = 0; i < kSegments; ++i)
            {
                const double a0 = (kTwoPi * i) / kSegments;
                const double a1 = (kTwoPi * (i + 1)) / kSegments;
                const double c0 = std::cos(a0), s0 = std::sin(a0);
                const double c1 = std::cos(a1), s1 = std::sin(a1);

                const QPointF pIn0(cx + rInnerMask * c0, cy + rInnerMask * s0);
                const QPointF pIn1(cx + rInnerMask * c1, cy + rInnerMask * s1);
                const QPointF pOut0(cx + r * c0, cy + r * s0);
                const QPointF pOut1(cx + r * c1, cy + r * s1);
                const QPointF box0 = rayToBox(cx, cy, cx + 0.5, cy + 0.5, c0, s0);
                const QPointF box1 = rayToBox(cx, cy, cx + 0.5, cy + 0.5, c1, s1);

                appendQuad(verts, pOut0, maskCol, box0, maskCol, box1, maskCol, pOut1, maskCol);
                appendQuad(verts, pIn0, kZero, pOut0, maskCol, pOut1, maskCol, pIn1, kZero);
            }

            // 2) Optional circular ring around the avatar perimeter
            if (drawRing)
            {
                const double rCenter = std::max(0.5, r - m_ringWidth * 0.5 + 0.5);
                const double coreHalf = std::max(0.2, m_ringWidth * 0.5 - kFeather * 0.4);
                const double outerHalf = m_ringWidth * 0.5 + kFeather * 0.4;

                const double r0 = std::max(0.0, rCenter - outerHalf);
                const double r1 = std::max(0.0, rCenter - coreHalf);
                const double r2 = rCenter + coreHalf;
                const double r3 = rCenter + outerHalf;

                for (int i = 0; i < kSegments; ++i)
                {
                    const double a0 = (kTwoPi * i) / kSegments;
                    const double a1 = (kTwoPi * (i + 1)) / kSegments;
                    const double c0 = std::cos(a0), s0 = std::sin(a0);
                    const double c1 = std::cos(a1), s1 = std::sin(a1);

                    const QPointF q00(cx + r0 * c0, cy + r0 * s0), q01(cx + r0 * c1, cy + r0 * s1);
                    const QPointF q10(cx + r1 * c0, cy + r1 * s0), q11(cx + r1 * c1, cy + r1 * s1);
                    const QPointF q20(cx + r2 * c0, cy + r2 * s0), q21(cx + r2 * c1, cy + r2 * s1);
                    const QPointF q30(cx + r3 * c0, cy + r3 * s0), q31(cx + r3 * c1, cy + r3 * s1);

                    appendQuad(verts, q00, kZero, q10, ringCol, q11, ringCol, q01, kZero);
                    appendQuad(verts, q10, ringCol, q20, ringCol, q21, ringCol, q11, ringCol);
                    appendQuad(verts, q20, ringCol, q30, kZero, q31, kZero, q21, ringCol);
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
