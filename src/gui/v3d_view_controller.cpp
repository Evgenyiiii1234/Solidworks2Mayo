/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "v3d_view_controller.h"
#include "../base/math_const.h"
#include "../base/unit_system.h"

#include <Aspect_Window.hxx>
#include <V3d_View.hxx>
#include <gp_Ax1.hxx>
#include <gp_Trsf.hxx>
#include <algorithm>
#include <cmath>

namespace Mayo {

V3dViewController::V3dViewController(const OccHandle<V3d_View>& view)
    : m_view(view)
{
}

void V3dViewController::zoomIn()
{
    if (m_view.IsNull())
        return;

    m_view->SetScale(m_view->Scale() * 1.1); // +10%
    this->redrawView();
    this->signalViewScaled.send();
}

void V3dViewController::zoomOut()
{
    if (m_view.IsNull())
        return;

    m_view->SetScale(m_view->Scale() / 1.1); // -10%
    this->redrawView();
    this->signalViewScaled.send();
}

void V3dViewController::zoomInAt(const Position& physPos)
{
    if (!m_zoomToCursor || m_view.IsNull() || !m_view->IfWindow()) {
        this->zoomIn();
        return;
    }

    constexpr int dX = 24;
    m_view->StartZoomAtPoint(physPos.x, physPos.y);
    m_view->ZoomAtPoint(physPos.x, physPos.y, physPos.x + dX, physPos.y);
    this->redrawView();
    this->signalViewScaled.send();
}

void V3dViewController::zoomOutAt(const Position& physPos)
{
    if (!m_zoomToCursor || m_view.IsNull() || !m_view->IfWindow()) {
        this->zoomOut();
        return;
    }

    constexpr int dX = -24;
    m_view->StartZoomAtPoint(physPos.x, physPos.y);
    m_view->ZoomAtPoint(physPos.x, physPos.y, physPos.x + dX, physPos.y);
    this->redrawView();
    this->signalViewScaled.send();
}

void V3dViewController::turn(V3d_TypeOfAxe axis, QuantityAngle angle)
{
    m_view->Turn(axis, UnitSystem::radians(angle), true/*start*/);
    this->redrawView();
}

void V3dViewController::setRotationPivot(const gp_Pnt& pivot)
{
    m_rotationPivot = pivot;
}

void V3dViewController::clearRotationPivot()
{
    m_rotationPivot.reset();
}

void V3dViewController::applyRotationDelta(double dx, double dy)
{
    if (m_view.IsNull() || !m_view->IfWindow())
        return;

    const OccHandle<Graphic3d_Camera>& cam = m_view->Camera();
    if (cam.IsNull())
        return;

    const gp_Pnt pivot = m_rotationPivot ? *m_rotationPivot : cam->Center();
    this->orbitAroundPoint(pivot, dx, dy);
    this->redrawView();
}

void V3dViewController::setRotationDamping(double damping)
{
    if (std::isnan(damping)) {
        m_rotationDamping = 0.0;
        return;
    }

    m_rotationDamping = std::clamp(damping, 0.0, 0.95);
}

void V3dViewController::startDynamicAction(DynamicAction dynAction)
{
    if (dynAction == DynamicAction::None)
        return;

    if (m_dynamicAction != DynamicAction::None)
        return;

    m_dynamicAction = dynAction;
    this->signalDynamicActionStarted.send(dynAction);
}

void V3dViewController::stopDynamicAction()
{
    if (m_dynamicAction != DynamicAction::None) {
        this->signalDynamicActionEnded.send(m_dynamicAction);
        m_dynamicAction = DynamicAction::None;
    }
}

bool V3dViewController::isRotationStarted() const
{
    return m_dynamicAction == DynamicAction::Rotation;
}

bool V3dViewController::isPanningStarted() const
{
    return m_dynamicAction == DynamicAction::Panning;
}

bool V3dViewController::isZoomStarted() const
{
    return m_dynamicAction == DynamicAction::Zoom;
}

bool V3dViewController::isWindowZoomingStarted() const
{
    return m_dynamicAction == DynamicAction::WindowZoom;
}

void V3dViewController::rotation(const Position& currPos)
{
    if (m_view.IsNull() || !m_view->IfWindow())
        return;

    if (this->currentDynamicAction() != DynamicAction::Rotation)
        this->stopDynamicAction();

    if (!this->isRotationStarted()) {
        this->startDynamicAction(DynamicAction::Rotation);
        if (m_rotationPivot)
            m_prevRotationPos = currPos;
        else
            m_view->StartRotation(currPos.x, currPos.y);
    }
    else {
        if (m_rotationPivot) {
            const double dx = static_cast<double>(currPos.x - m_prevRotationPos.x);
            const double dy = static_cast<double>(currPos.y - m_prevRotationPos.y);
            m_prevRotationPos = currPos;
            this->orbitAroundPoint(*m_rotationPivot, dx, dy);
        }
        else {
            m_view->Rotation(currPos.x, currPos.y);
        }
        this->redrawView();
    }
}

void V3dViewController::pan(const Position& prevPos, const Position& currPos)
{
    if (this->currentDynamicAction() != DynamicAction::Panning)
        this->stopDynamicAction();

    if (!this->isPanningStarted())
        this->startDynamicAction(DynamicAction::Panning);

    m_view->Pan(currPos.x - prevPos.x, prevPos.y - currPos.y);
    this->redrawView();
}

void V3dViewController::zoom(const Position& prevPos, const Position& currPos)
{
    if (this->currentDynamicAction() != DynamicAction::Zoom)
        this->stopDynamicAction();

    if (!this->isZoomStarted()) {
        this->startDynamicAction(DynamicAction::Zoom);
        m_view->StartZoomAtPoint(currPos.x, currPos.y);
    }
    else {
        m_view->Zoom(-prevPos.y, 0, -currPos.y, 0); // Zoom by vertical movement
        this->redrawView();
    }
}

void V3dViewController::windowFitAll(const Position& posMin, const Position& posMax)
{
    if (std::abs(posMin.x - posMax.x) > 1 || std::abs(posMin.y - posMax.y) > 1)
        m_view->WindowFitAll(posMin.x, posMin.y, posMax.x, posMax.y);
}

void V3dViewController::windowZoomRubberBand(const Position& currPos)
{
    if (!this->isWindowZoomingStarted()) {
        this->startDynamicAction(DynamicAction::WindowZoom);
        m_posRubberBandStart = currPos;
    }

    this->drawRubberBand(m_posRubberBandStart, currPos);
}

void V3dViewController::windowZoom(const Position& currPos)
{
    this->windowFitAll(m_posRubberBandStart, currPos);
    this->hideRubberBand();
}

void V3dViewController::startInstantZoom(const Position& currPos)
{
    this->startDynamicAction(DynamicAction::InstantZoom);
    this->backupCamera();
    const int dX = std::lround(m_instantZoomFactor * 100);
    m_view->StartZoomAtPoint(currPos.x, currPos.y);
    m_view->ZoomAtPoint(currPos.x, currPos.y, currPos.x + dX, currPos.y);
    this->redrawView();
}

void V3dViewController::stopInstantZoom()
{
    this->stopDynamicAction();
    this->restoreCamera();
    this->redrawView();
}

void V3dViewController::drawRubberBand(const Position& posMin, const Position& posMax)
{
    if (!m_rubberBand)
        m_rubberBand = this->createRubberBand();

    const int xRect = std::min(posMin.x, posMax.x);
    const int yRect = std::min(posMin.y, posMax.y);
    const int width = std::abs(posMax.x - posMin.x);
    const int height = std::abs(posMax.y - posMin.y);
    m_rubberBand->updateGeometry(xRect, yRect, width, height);
    m_rubberBand->setVisible(true);
}

void V3dViewController::hideRubberBand()
{
    if (m_rubberBand)
        m_rubberBand->setVisible(false);
}

void V3dViewController::backupCamera()
{
    if (!m_cameraBackup)
        m_cameraBackup = new Graphic3d_Camera;

    m_cameraBackup->Copy(m_view->Camera());
}

void V3dViewController::restoreCamera()
{
    if (m_cameraBackup)
        m_view->Camera()->Copy(m_cameraBackup);
}

void V3dViewController::redrawView()
{
    m_view->Redraw();
}

void V3dViewController::orbitAroundPoint(const gp_Pnt& pivot, double dx, double dy)
{
    if (dx == 0. && dy == 0.)
        return;

    if (m_view.IsNull() || !m_view->IfWindow())
        return;

    const OccHandle<Graphic3d_Camera>& cam = m_view->Camera();
    if (cam.IsNull())
        return;

    int viewW = 800;
    int viewH = 600;
    if (!m_view->Window().IsNull())
        m_view->Window()->Size(viewW, viewH);

    const double w = viewW > 0 ? static_cast<double>(viewW) : 800.0;
    const double h = viewH > 0 ? static_cast<double>(viewH) : 600.0;

    const gp_Dir up = cam->OrthogonalizedUp();
    const gp_Dir dir = cam->Direction();
    const gp_Vec rightVec = gp_Vec(dir).Crossed(gp_Vec(up));
    if (rightVec.SquareMagnitude() <= gp::Resolution())
        return;

    const gp_Dir screenRight(rightVec);
    const double ayYaw = -dx * (2.0 * MathConst::pi / w);
    const double axPitch = -dy * (2.0 * MathConst::pi / h);

    gp_Trsf trsfYaw;
    trsfYaw.SetRotation(gp_Ax1(pivot, up), ayYaw);
    gp_Trsf trsfPitch;
    trsfPitch.SetRotation(gp_Ax1(pivot, screenRight), axPitch);
    const gp_Trsf trsf = trsfYaw * trsfPitch;

    const gp_Pnt newEye = cam->Eye().Transformed(trsf);
    const gp_Pnt newCenter = cam->Center().Transformed(trsf);
    const gp_Dir newUp = up.Transformed(trsf);
    cam->SetEyeAndCenter(newEye, newCenter);
    cam->SetUp(newUp);
    cam->OrthogonalizeUp();
}

V3dViewController::DynamicAction V3dViewController::currentDynamicAction() const
{
    return m_dynamicAction;
}

bool V3dViewController::hasCurrentDynamicAction() const
{
    return m_dynamicAction != DynamicAction::None;
}

} // namespace Mayo
