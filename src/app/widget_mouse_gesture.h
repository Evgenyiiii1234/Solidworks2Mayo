/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include <QtCore/QPoint>
#include <QtCore/QString>
#include <QtWidgets/QWidget>

#include <vector>

namespace Mayo {

// SolidWorks-style translucent radial mouse gesture wheel overlay for the 3D viewport
class WidgetMouseGesture : public QWidget {
    Q_OBJECT
public:
    struct Sector {
        QString label;
        QString commandId;
    };

    explicit WidgetMouseGesture(QWidget* parent = nullptr);

    void setSectors(std::vector<Sector> sectors);
    const std::vector<Sector>& sectors() const { return m_sectors; }

    int activationRadius() const { return m_activationRadius; }
    void setActivationRadius(int radiusPx);

    int outerRadius() const { return m_outerRadius; }
    void setOuterRadius(int radiusPx);

    void beginGesture(const QPoint& centerInParent);
    void updateCursor(const QPoint& posInParent);
    void endGesture();

    bool isGestureActive() const { return m_active; }
    int activeSectorIndex() const { return m_activeSectorIndex; }
    QString activeCommandId() const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    int computeSectorIndex(const QPoint& posInParent) const;
    void updateOverlayGeometry();

    std::vector<Sector> m_sectors;
    QPoint m_centerInParent;
    QPoint m_cursorInParent;
    int m_activationRadius = 28;
    int m_outerRadius = 116;
    int m_activeSectorIndex = -1;
    bool m_active = false;
};

} // namespace Mayo
