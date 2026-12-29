/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "widget_mouse_gesture.h"

#include "../base/math_const.h"
#include "theme.h"

#include <QtGui/QPaintEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <cmath>

namespace Mayo {

namespace {

QPainterPath buildAnnularWedge(
    const QPointF& center,
    qreal innerR,
    qreal outerR,
    qreal startAngleDeg,
    qreal sweepAngleDeg
)
{
    const QRectF outerRect(center.x() - outerR, center.y() - outerR, outerR * 2.0, outerR * 2.0);
    const QRectF innerRect(center.x() - innerR, center.y() - innerR, innerR * 2.0, innerR * 2.0);
    QPainterPath path;
    path.arcMoveTo(outerRect, startAngleDeg);
    path.arcTo(outerRect, startAngleDeg, sweepAngleDeg);
    path.arcTo(innerRect, startAngleDeg + sweepAngleDeg, -sweepAngleDeg);
    path.closeSubpath();
    return path;
}

} // namespace

WidgetMouseGesture::WidgetMouseGesture(QWidget* parent)
    : QWidget(parent)
{
    this->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    this->setAttribute(Qt::WA_NoSystemBackground, true);
    this->setAttribute(Qt::WA_TranslucentBackground, true);
    this->setAutoFillBackground(false);
    this->setFocusPolicy(Qt::NoFocus);
    this->hide();
}

void WidgetMouseGesture::setSectors(std::vector<Sector> sectors)
{
    m_sectors = std::move(sectors);
    if (m_active) {
        m_activeSectorIndex = this->computeSectorIndex(m_cursorInParent);
        this->update();
    }
}

void WidgetMouseGesture::setActivationRadius(int radiusPx)
{
    m_activationRadius = std::max(1, radiusPx);
    if (m_outerRadius <= m_activationRadius + 24)
        m_outerRadius = m_activationRadius + 24;

    if (m_active) {
        this->updateOverlayGeometry();
        m_activeSectorIndex = this->computeSectorIndex(m_cursorInParent);
        this->update();
    }
}

void WidgetMouseGesture::setOuterRadius(int radiusPx)
{
    m_outerRadius = std::max(m_activationRadius + 24, radiusPx);
    if (m_active) {
        this->updateOverlayGeometry();
        this->update();
    }
}

void WidgetMouseGesture::beginGesture(const QPoint& centerInParent)
{
    m_centerInParent = centerInParent;
    m_cursorInParent = centerInParent;
    m_activeSectorIndex = -1;
    m_active = true;
    this->updateOverlayGeometry();
    this->raise();
    this->show();
    this->update();
}

void WidgetMouseGesture::updateCursor(const QPoint& posInParent)
{
    if (!m_active)
        return;

    m_cursorInParent = posInParent;
    m_activeSectorIndex = this->computeSectorIndex(posInParent);
    this->update();
}

void WidgetMouseGesture::endGesture()
{
    m_active = false;
    m_activeSectorIndex = -1;
    this->hide();
}

QString WidgetMouseGesture::activeCommandId() const
{
    if (m_activeSectorIndex >= 0 && m_activeSectorIndex < static_cast<int>(m_sectors.size()))
        return m_sectors[static_cast<std::size_t>(m_activeSectorIndex)].commandId;

    return {};
}

int WidgetMouseGesture::computeSectorIndex(const QPoint& posInParent) const
{
    const int count = static_cast<int>(m_sectors.size());
    if (count <= 0)
        return -1;

    const double dx = static_cast<double>(posInParent.x() - m_centerInParent.x());
    const double dy = static_cast<double>(posInParent.y() - m_centerInParent.y());
    const double distSq = dx * dx + dy * dy;
    const double threshold = static_cast<double>(m_activationRadius);
    if (distSq < threshold * threshold)
        return -1;

    // Screen coords: +X right, +Y down, -Y up.
    // atan2(dy, dx) gives -90 deg for Up/North and increases clockwise.
    double degClockwiseFromNorth = std::atan2(dy, dx) * (180.0 / MathConst::pi) + 90.0;
    degClockwiseFromNorth = std::fmod(degClockwiseFromNorth + 360.0, 360.0);

    const double sectorSpan = 360.0 / static_cast<double>(count);
    const double shifted = std::fmod(degClockwiseFromNorth + sectorSpan * 0.5, 360.0);
    int index = static_cast<int>(std::floor(shifted / sectorSpan));
    if (index < 0 || index >= count)
        index = 0;

    return index;
}

void WidgetMouseGesture::updateOverlayGeometry()
{
    constexpr int margin = 16;
    const int half = m_outerRadius + margin;
    const int side = half * 2;
    if (this->parentWidget())
        this->setGeometry(m_centerInParent.x() - half, m_centerInParent.y() - half, side, side);
    else
        this->resize(side, side);
}

void WidgetMouseGesture::paintEvent(QPaintEvent*)
{
    if (!m_active || m_sectors.empty())
        return;

    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    const QPointF center(this->width() * 0.5, this->height() * 0.5);
    const qreal innerR = static_cast<qreal>(m_activationRadius);
    const qreal outerR = static_cast<qreal>(m_outerRadius);
    const int count = static_cast<int>(m_sectors.size());
    const qreal sectorSpan = 360.0 / static_cast<qreal>(count);

    QColor accentColor(0x29, 0x79, 0xFF);
    if (Theme* theme = mayoTheme()) {
        const QColor themeChecked = theme->color(Theme::Color::ButtonView3d_Checked);
        if (themeChecked.isValid()) {
            // Blend with crisp Material Blue #2979FF so highlight stays legible on all backgrounds
            accentColor = QColor(
                (accentColor.red() * 3 + themeChecked.red()) / 4,
                (accentColor.green() * 3 + themeChecked.green()) / 4,
                (accentColor.blue() * 3 + themeChecked.blue()) / 4
            );
        }
    }

    // Outer translucent dark annular ring
    {
        QPainterPath ringPath;
        ringPath.setFillRule(Qt::OddEvenFill);
        ringPath.addEllipse(center, outerR, outerR);
        ringPath.addEllipse(center, innerR, innerR);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(24, 28, 36, 204));
        painter.drawPath(ringPath);
    }

    // Subtle inner deadzone fill
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(18, 22, 28, 130));
        painter.drawEllipse(center, innerR, innerR);
    }

    // Highlight active sector wedge
    if (m_activeSectorIndex >= 0 && m_activeSectorIndex < count) {
        // Qt angles: 0 deg = East (3 o'clock), +90 deg = North (12 o'clock), CCW positive.
        const qreal centerQtDeg = 90.0 - m_activeSectorIndex * sectorSpan;
        const qreal startQtDeg = centerQtDeg - sectorSpan * 0.5;
        const QPainterPath activePath = buildAnnularWedge(center, innerR, outerR, startQtDeg, sectorSpan);

        QColor fillColor = accentColor;
        fillColor.setAlpha(212);
        painter.setBrush(fillColor);
        QColor borderColor = accentColor.lighter(135);
        borderColor.setAlpha(240);
        painter.setPen(QPen(borderColor, 1.5));
        painter.drawPath(activePath);
    }

    // Sector separator spokes
    {
        painter.setPen(QPen(QColor(255, 255, 255, 52), 1.0));
        for (int i = 0; i < count; ++i) {
            const double boundaryDegFromNorth = i * sectorSpan - sectorSpan * 0.5;
            const double theta = (boundaryDegFromNorth - 90.0) * (MathConst::pi / 180.0);
            const qreal c = std::cos(theta);
            const qreal s = std::sin(theta);
            painter.drawLine(
                QPointF(center.x() + innerR * c, center.y() + innerR * s),
                QPointF(center.x() + outerR * c, center.y() + outerR * s)
            );
        }
    }

    // Outer & inner crisp ring borders
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 72), 1.5));
    painter.drawEllipse(center, outerR, outerR);
    painter.setPen(QPen(QColor(255, 255, 255, 86), 1.2));
    painter.drawEllipse(center, innerR, innerR);

    // Sector directional labels
    {
        const qreal labelR = innerR + (outerR - innerR) * 0.54;
        const qreal boxW = count <= 4 ? 86.0 : 68.0;
        const qreal boxH = 34.0;

        QFont baseFont = this->font();
        baseFont.setPointSizeF(count <= 4 ? 9.5 : 8.25);

        for (int i = 0; i < count; ++i) {
            const bool isActive = (i == m_activeSectorIndex);
            QFont font = baseFont;
            font.setBold(isActive);
            painter.setFont(font);
            painter.setPen(isActive ? QColor(255, 255, 255) : QColor(232, 238, 246, 235));

            const double theta = (i * sectorSpan - 90.0) * (MathConst::pi / 180.0);
            const QPointF labelCenter(
                center.x() + labelR * std::cos(theta),
                center.y() + labelR * std::sin(theta)
            );
            const QRectF textRect(
                labelCenter.x() - boxW * 0.5,
                labelCenter.y() - boxH * 0.5,
                boxW,
                boxH
            );
            painter.drawText(
                textRect,
                Qt::AlignCenter | Qt::TextWordWrap,
                m_sectors[static_cast<std::size_t>(i)].label
            );
        }
    }

    // Cursor vector indicator line & tip
    {
        const QPointF delta(m_cursorInParent - m_centerInParent);
        const qreal dist = std::hypot(delta.x(), delta.y());
        if (dist > 1.0) {
            const qreal clampedLen = std::min(dist, outerR + 4.0);
            const QPointF tip(
                center.x() + delta.x() * (clampedLen / dist),
                center.y() + delta.y() * (clampedLen / dist)
            );
            QColor lineColor = m_activeSectorIndex >= 0 ? accentColor.lighter(145) : QColor(224, 232, 242, 195);
            lineColor.setAlpha(235);
            painter.setPen(QPen(lineColor, 2.0, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(center, tip);

            painter.setPen(Qt::NoPen);
            painter.setBrush(lineColor);
            painter.drawEllipse(tip, 3.5, 3.5);
        }
    }

    // Center deadzone anchor dot
    {
        painter.setPen(QPen(QColor(24, 28, 36, 220), 1.5));
        painter.setBrush(QColor(245, 248, 255, 245));
        painter.drawEllipse(center, 4.0, 4.0);
    }
}

} // namespace Mayo
