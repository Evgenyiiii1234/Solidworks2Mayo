/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "widget_gui_document.h"

#include "../base/math_const.h"
#include "../graphics/graphics_shape_object_driver.h"
#include "../graphics/graphics_utils.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../gui/normal_to_utils.h"
#include "../gui/v3d_view_camera_animation.h"
#include "../qtbackend/qt_animation_backend.h"
#include "../qtcommon/qstring_conv.h"
#include "app_module.h"
#include "assembly_context_menu.h"
#include "button_flat.h"
#include "commands_display.h"
#include "dialog_mass_properties.h"
#include "external_tools.h"
#include "theme.h"
#include "widget_clip_planes.h"
#include "widget_explode_assembly.h"
#include "widget_grid.h"
#include "widget_measure.h"
#include "widget_mouse_gesture.h"
#include "widget_occ_view.h"
#include "widget_occ_view_controller.h"
#include "qtwidgets_utils.h"

#include <QtCore/QSignalBlocker>
#include <QtGui/QPainter>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QBoxLayout>
#include <QtWidgets/QMenu>
#include <QtWidgets/QProxyStyle>
#include <QtWidgets/QWidgetAction>
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Version.hxx>
#include <StdSelect_BRepOwner.hxx>
#include <TopoDS.hxx>
#include <gp_Pln.hxx>
#include <gsl/util>

#include <algorithm>
#include <cmath>

namespace Mayo {

namespace {

// Provides an overlay widget to be used within 3D view
class PanelView3d : public QWidget {
public:
    using QWidget::QWidget; // Inherit QWidget constructors

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        const QRect frame = this->frameGeometry();
        const QRect surface(0, 0, frame.width(), frame.height());
        auto widgetGuiDocument = static_cast<const WidgetGuiDocument*>(this->parentWidget());
        painter.fillRect(surface, widgetGuiDocument->panelBackgroundColor());
    }    
};

// Provides style to redefine icon size of menu items
class MenuIconSizeStyle : public QProxyStyle {
public:
    void setMenuIconSize(int size) {
        m_menuIconSize = size;
    }

    int pixelMetric(QStyle::PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override
    {
        if (metric == QStyle::PM_SmallIconSize && m_menuIconSize > 0)
            return m_menuIconSize;

        return QProxyStyle::pixelMetric(metric, option, widget);
    }

private:
    int m_menuIconSize = -1;
};

// Default margin to be used in widgets
const int Internal_widgetMargin = 4;

} // namespace

WidgetGuiDocument::WidgetGuiDocument(GuiDocument* guiDoc, QWidget* parent)
    : QWidget(parent),
      m_guiDoc(guiDoc),
      m_docId(guiDoc ? guiDoc->documentIdentifier() : -1),
      m_qtOccView(IWidgetOccView::create(guiDoc->v3dView(), this)),
      m_controller(new WidgetOccViewController(m_qtOccView))
{
    {
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(m_qtOccView->widget());
    }

    auto widgetBtnsContents = new QWidget;
    auto layoutBtns = new QHBoxLayout(widgetBtnsContents);
    layoutBtns->setSpacing(0);
    layoutBtns->setContentsMargins(QMargins{0, 0, 0, 0});

    m_btnFitAll = this->createViewBtn(widgetBtnsContents, Theme::Icon::Expand, tr("Fit All"));

    m_btnGrid = this->createViewBtn(widgetBtnsContents, Theme::Icon::Grid, tr("Edit Grid"));
    m_btnGrid->setCheckable(true);

    m_btnEditClipping = this->createViewBtn(widgetBtnsContents, Theme::Icon::ClipPlane, tr("Edit clip planes"));
    m_btnEditClipping->setCheckable(true);

    m_btnExplode = this->createViewBtn(widgetBtnsContents, Theme::Icon::Multiple, tr("Explode assemblies"));
    m_btnExplode->setCheckable(true);

    m_btnMeasure = this->createViewBtn(widgetBtnsContents, Theme::Icon::Measure, tr("Measure shapes"));
    m_btnMeasure->setCheckable(true);

    m_btnAutoColor = this->createViewBtn(widgetBtnsContents, Theme::Icon::AutoColor, tr("Auto color parts"));
    m_btnAutoColor->setCheckable(true);
    m_btnAutoColor->setChecked(m_guiDoc->isAutoPartColoringOn());

    layoutBtns->addWidget(m_btnFitAll);
    this->createMenuViewProjections(widgetBtnsContents);
    this->createMenuItemVisibility(widgetBtnsContents);
    layoutBtns->addWidget(m_btnGrid);
    layoutBtns->addWidget(m_btnEditClipping);
    layoutBtns->addWidget(m_btnExplode);
    layoutBtns->addWidget(m_btnMeasure);
    layoutBtns->addWidget(m_btnAutoColor);
    m_widgetBtns = this->createWidgetPanelContainer(widgetBtnsContents);

    auto gfxScene = m_guiDoc->graphicsScene();
    m_vecSignalConn.push_back(gfxScene->signalRedrawRequested.connectSlot([=](const OccHandle<V3d_View>& view) {
        if (view == m_qtOccView->v3dView())
            m_qtOccView->redraw();
    }));
    QObject::connect(m_btnFitAll, &ButtonFlat::clicked, this, [this]{
        m_controller->clearRotationPivot();
        this->fitAll();
    });
    QObject::connect(m_btnGrid, &ButtonFlat::checked, this, &WidgetGuiDocument::toggleWidgetGrid);
    QObject::connect(m_btnEditClipping, &ButtonFlat::checked, this, &WidgetGuiDocument::toggleWidgetClipPlanes);
    QObject::connect(m_btnExplode, &ButtonFlat::checked, this, &WidgetGuiDocument::toggleWidgetExplode);
    QObject::connect(m_btnMeasure, &ButtonFlat::checked, this, &WidgetGuiDocument::toggleWidgetMeasure);
    QObject::connect(m_btnAutoColor, &ButtonFlat::checked, this, [this](bool on) {
        if (m_guiDoc)
            m_guiDoc->setAutoPartColoring(on);
    });
    m_vecSignalConn.push_back(m_guiDoc->signalAutoPartColoringChanged.connectSlot([this](bool on) {
        if (m_btnAutoColor) {
            [[maybe_unused]] QSignalBlocker sigBlk(m_btnAutoColor);
            m_btnAutoColor->setChecked(on);
        }
    }));
    m_vecSignalConn.push_back(m_controller->signalDynamicActionStarted.connectSlot([=]{
        if (m_guiDoc)
            m_guiDoc->stopViewCameraAnimation();
    }));
    QObject::connect(m_controller, &WidgetOccViewController::dynamicActionActiveChanged, this, [this](bool active) {
        if (m_guiDoc)
            m_guiDoc->setDynamicLodActive(active);
    });

    m_widgetMouseGesture = new WidgetMouseGesture(this);
    m_widgetMouseGesture->setGeometry(this->rect());
    QObject::connect(m_controller, &WidgetOccViewController::rightDragGestureStarted, this, [this](const QPoint& anchorPos) {
        if (!m_widgetMouseGesture)
            return;
        m_widgetMouseGesture->setGeometry(this->rect());
        m_widgetMouseGesture->raise();
        m_widgetMouseGesture->beginGesture(anchorPos);
    });
    QObject::connect(m_controller, &WidgetOccViewController::rightDragGestureMoved, this, [this](const QPoint& curPos) {
        if (m_widgetMouseGesture && m_widgetMouseGesture->isGestureActive())
            m_widgetMouseGesture->updateCursor(curPos);
    });
    QObject::connect(m_controller, &WidgetOccViewController::rightDragGestureCancelled, this, [this] {
        if (m_widgetMouseGesture)
            m_widgetMouseGesture->endGesture();
    });
    QObject::connect(m_controller, &WidgetOccViewController::rightDragGestureFinished, this, [this](const QPoint& endPos) {
        if (!m_widgetMouseGesture)
            return;
        m_widgetMouseGesture->updateCursor(endPos);
        const QString cmdId = m_widgetMouseGesture->activeCommandId();
        m_widgetMouseGesture->endGesture();
        if (!m_guiDoc || cmdId.isEmpty())
            return;

        if (cmdId == QLatin1String("normal-to")) {
            this->normalTo();
        }
        else if (cmdId == QLatin1String("toggle-section")) {
            this->toggleSection();
        }
        else if (cmdId == QLatin1String("view-isometric")) {
            m_guiDoc->setViewCameraOrientation(V3d_XposYnegZpos);
        }
        else if (cmdId == QLatin1String("toggle-measure")) {
            this->toggleMeasure();
        }
        else if (cmdId == QLatin1String("fit-all")) {
            m_controller->clearRotationPivot();
            this->fitAll();
        }
        else if (cmdId == QLatin1String("auto-color")) {
            m_guiDoc->setAutoPartColoring(!m_guiDoc->isAutoPartColoringOn());
        }
        else if (cmdId == QLatin1String("shaded-edges")) {
            CommandChangeDisplayMode::applyShadedWithFaceBoundary(m_guiDoc);
        }
        else if (cmdId == QLatin1String("wireframe")) {
            CommandChangeDisplayMode::applyWireframe(m_guiDoc);
        }
    });
    this->configureMouseGestures(true, false);
    m_vecSignalConn.push_back(m_controller->signalViewScaled.connectSlot([=]{
        if (m_guiDoc)
            m_guiDoc->stopViewCameraAnimation();
    }));
    m_vecSignalConn.push_back(m_controller->signalFitAllRequested.connectSlot([this]{
        m_controller->clearRotationPivot();
        this->fitAll();
    }));
    m_vecSignalConn.push_back(m_controller->signalMouseButtonClickedAt.connectSlot([=](Aspect_VKeyMouse btn, int x, int y) {
        if (!m_guiDoc)
            return;
        if (btn == Aspect_VKeyMouse_LeftButton && !m_guiDoc->processAction(gfxScene->currentHighlightedOwner())) {
            m_inViewportClick = true;
            auto _ = gsl::finally([this] { m_inViewportClick = false; });

            gfxScene->select();
            this->updatePickedFaceFromClick(x, y);
            m_qtOccView->redraw();
        }
        else if (btn == Aspect_VKeyMouse_MiddleButton) {
            this->handleMiddleClickPivot(x, y);
        }
        else if (btn == Aspect_VKeyMouse_RightButton) {
            this->selectNodeForContextMenu(x, y);
            this->showContextMenuAt(this->mapToGlobal(QPoint(x, y)), false);
        }
    }));
    m_vecSignalConn.push_back(m_controller->signalMultiSelectionToggled.connectSlot([=](bool on) {
        if (!m_guiDoc)
            return;
        auto mode = on ? GraphicsScene::SelectionMode::Multi : GraphicsScene::SelectionMode::Single;
        gfxScene->setSelectionMode(mode);
    }));

    if (m_guiDoc && m_guiDoc->guiApplication()) {
        m_vecSignalConn.push_back(m_guiDoc->guiApplication()->signalGuiDocumentErased.connectSlot(
            [this](GuiDocument* erasedGuiDoc) {
                if (erasedGuiDoc == m_guiDoc)
                    this->detachGuiDocument();
            }
        ));
        m_vecSignalConn.push_back(m_guiDoc->guiApplication()->selectionModel()->signalChanged.connectSlot(
            [=](gsl::span<const ApplicationItem>, gsl::span<const ApplicationItem>) {
                if (!m_inViewportClick) {
                    this->clearPickedFace();
                    this->resetNormalToRepeatState();
                }
            }
        ));
    }
    m_vecSignalConn.push_back(m_guiDoc->document()->signalEntityAboutToBeDestroyed.connectSlot(
        [=](TreeNodeId) {
            m_controller->clearRotationPivot();
            this->clearPickedFace();
            this->resetNormalToRepeatState();
        }
    ));

    m_guiDoc->viewCameraAnimation()->setBackend(std::make_unique<QtAnimationBackend>(QEasingCurve::OutExpo));
    m_guiDoc->viewCameraAnimation()->setRenderFunction([=](const OccHandle<V3d_View>& view){
        if (m_guiDoc && m_qtOccView && view == m_qtOccView->v3dView())
            m_qtOccView->redraw();
    });
    m_vecSignalConn.push_back(m_guiDoc->signalViewTrihedronCornerChanged.connectSlot([=](Aspect_TypeOfTriedronPosition) {
        if (!m_guiDoc)
            return;
        this->layoutViewControls();
        this->layoutWidgetPanels();
        m_guiDoc->graphicsView().redraw();
    }));
}

WidgetGuiDocument::~WidgetGuiDocument()
{
    this->detachGuiDocument();
}

void WidgetGuiDocument::detachGuiDocument()
{
    for (SignalConnectionHandle& conn : m_vecSignalConn)
        conn.disconnect();
    m_vecSignalConn.clear();

    if (m_guiDoc) {
        if (m_guiDoc->viewCameraAnimation())
            m_guiDoc->viewCameraAnimation()->setRenderFunction({});
        m_guiDoc = nullptr;
    }
}

Document::Identifier WidgetGuiDocument::documentIdentifier() const
{
    return m_docId;
}

void WidgetGuiDocument::setAppContext(IAppContext* context)
{
    m_appContext = context;
}

QColor WidgetGuiDocument::panelBackgroundColor() const
{
    QColor color = mayoTheme()->color(Theme::Color::Palette_Window);
    if (m_qtOccView->supportsWidgetOpacity())
        color.setAlpha(175);

    return color;
}

void WidgetGuiDocument::fitAll()
{
    if (!m_guiDoc)
        return;

    m_guiDoc->runViewCameraAnimation([this](OccHandle<V3d_View> view) {
        Bnd_Box bndBox = m_guiDoc->graphicsBoundingBox(GuiDocument::OnlyVisibleGraphics);
        if (bndBox.IsVoid())
            bndBox = m_guiDoc->graphicsBoundingBox(GuiDocument::AllGraphics);
        GraphicsUtils::V3dView_fitAll(view, bndBox);
    });
}

void WidgetGuiDocument::zoomToSelected()
{
    if (!m_guiDoc)
        return;

    m_guiDoc->runViewCameraAnimation([this](OccHandle<V3d_View> view) {
        const auto flags = GuiDocument::OnlySelectedGraphics | GuiDocument::OnlyVisibleGraphics;
        GraphicsUtils::V3dView_fitAll(view, m_guiDoc->graphicsBoundingBox(flags));
    });
}

bool WidgetGuiDocument::isClipPlanesOn() const
{
    return m_btnEditClipping && m_btnEditClipping->isChecked();
}

void WidgetGuiDocument::setClipPlanesOn(bool on)
{
    if (m_btnEditClipping && m_btnEditClipping->isChecked() != on)
        m_btnEditClipping->setChecked(on);
}

void WidgetGuiDocument::sectionFromSelectedFace()
{
    if (!m_guiDoc)
        return;

    const std::optional<PickedFace> targetFace = this->resolveTargetFaceForNormalTo();
    if (!targetFace || targetFace->localFace.IsNull()) {
        AppModule::get()->emitInfo(to_stdString(tr("Select a planar face to create a section plane")));
        return;
    }

    const BRepAdaptor_Surface surf(targetFace->localFace);
    if (surf.GetType() != GeomAbs_Plane) {
        AppModule::get()->emitInfo(to_stdString(tr("Selected face is not planar")));
        return;
    }

    const std::optional<gp_Dir> worldNormal =
        NormalToUtils::computeFaceNormal(targetFace->localFace, targetFace->trsf);
    if (!worldNormal)
        return;

    gp_Pnt localOrigin = surf.Plane().Location();
    GProp_GProps surfProps;
    BRepGProp::SurfaceProperties(targetFace->localFace, surfProps);
    if (surfProps.Mass() > Precision::Confusion())
        localOrigin = surfProps.CentreOfMass();

    const gp_Pnt worldOrigin = localOrigin.Transformed(targetFace->trsf);
    this->setClipPlanesOn(true);
    if (m_widgetClipPlanes)
        m_widgetClipPlanes->applyCustomPlane(gp_Pln(worldOrigin, *worldNormal), true);
}

void WidgetGuiDocument::flipSectionDirection()
{
    if (m_widgetClipPlanes)
        m_widgetClipPlanes->flipActivePlanes();
}

void WidgetGuiDocument::toggleSection()
{
    if (m_widgetClipPlanes && m_widgetClipPlanes->isAnyPlaneActive()) {
        m_widgetClipPlanes->setClippingOn(false);
        this->setClipPlanesOn(false);
        return;
    }

    const bool hasChecked = m_widgetClipPlanes && m_widgetClipPlanes->hasAnyPlaneChecked();
    if (!hasChecked && this->hasPlanarFaceSelected()) {
        this->sectionFromSelectedFace();
        return;
    }

    this->setClipPlanesOn(true);
    if (m_widgetClipPlanes && m_widgetClipPlanes->hasAnyPlaneChecked())
        m_widgetClipPlanes->setClippingOn(true);
}

bool WidgetGuiDocument::isMeasureOn() const
{
    return m_btnMeasure && m_btnMeasure->isChecked();
}

void WidgetGuiDocument::setMeasureOn(bool on)
{
    if (m_btnMeasure && m_btnMeasure->isChecked() != on)
        m_btnMeasure->setChecked(on);
}

void WidgetGuiDocument::toggleMeasure()
{
    this->setMeasureOn(!this->isMeasureOn());
}

void WidgetGuiDocument::toggleSelectionVisibility()
{
    if (!m_guiDoc)
        return;

    const std::vector<TreeNodeId> nodeIds = WidgetGuiDocument::selectedDocumentNodeIds(m_guiDoc);
    if (nodeIds.empty())
        return;

    const bool anyVisible = std::any_of(
        nodeIds.cbegin(),
        nodeIds.cend(),
        [this](TreeNodeId id) { return m_guiDoc->nodeVisibleState(id) != CheckState::Off; }
    );
    const bool targetVisible = !anyVisible;
    for (TreeNodeId id : nodeIds)
        m_guiDoc->setNodeVisible(id, targetVisible);

    m_guiDoc->graphicsScene()->redraw();
}

void WidgetGuiDocument::normalTo()
{
    if (!m_guiDoc)
        return;

    const OccHandle<V3d_View>& v3dView = m_guiDoc->v3dView();
    if (v3dView.IsNull())
        return;

    auto* anim = m_guiDoc->viewCameraAnimation();
    const gp_Dir effectiveEyeDir =
        anim && anim->isRunning() ?
            anim->cameraEnd()->Direction().Reversed() :
            v3dView->Camera()->Direction().Reversed();

    const std::optional<PickedFace> targetFace = this->resolveTargetFaceForNormalTo();
    if (targetFace) {
        const std::optional<gp_Dir> normalDir =
            NormalToUtils::computeFaceNormal(targetFace->localFace, targetFace->trsf);
        if (normalDir) {
            constexpr double angleTolRad = 2.0 * MathConst::pi / 180.0;
            const bool isSameFace =
                !m_normalToLastFace.IsNull()
                && targetFace->localFace.IsSame(m_normalToLastFace)
                && targetFace->nodeId == m_normalToLastNodeId;
            const bool isAlignedToLast =
                m_hasNormalToLastEyeDir
                && effectiveEyeDir.Angle(m_normalToLastEyeDir) < angleTolRad;

            if (isSameFace && isAlignedToLast)
                m_normalToFlipped = !m_normalToFlipped;
            else
                m_normalToFlipped = false;

            const gp_Dir targetEyeDir = m_normalToFlipped ? normalDir->Reversed() : *normalDir;
            m_normalToLastFace = targetFace->localFace;
            m_normalToLastNodeId = targetFace->nodeId;
            m_normalToLastEyeDir = targetEyeDir;
            m_hasNormalToLastEyeDir = true;

            const Bnd_Box faceBndBox =
                NormalToUtils::computeFaceBoundingBox(targetFace->localFace, targetFace->trsf);
            const Bnd_Box fallbackBndBox =
                m_guiDoc->graphicsBoundingBox(GuiDocument::OnlySelectedGraphics | GuiDocument::OnlyVisibleGraphics);

            m_guiDoc->runViewCameraAnimation([=](OccHandle<V3d_View> view) {
                const gp_Dir upStart = m_guiDoc->viewCameraAnimation()->cameraStart()->Up();
                NormalToUtils::applyCameraNormalTo(view, targetEyeDir, upStart, faceBndBox, fallbackBndBox);
            });
            return;
        }
    }

    // Fallback: align to nearest orthogonal standard view
    this->resetNormalToRepeatState();
    const V3d_TypeOfOrientation bestOrient = NormalToUtils::nearestStandardOrientation(effectiveEyeDir);
    m_guiDoc->setViewCameraOrientation(
        bestOrient,
        GuiDocument::ViewOrientationFlag_FitAll | GuiDocument::ViewOrientationFlag_FindClosestUp
    );
}

std::vector<TreeNodeId> WidgetGuiDocument::selectedDocumentNodeIds(const GuiDocument* guiDoc)
{
    std::vector<TreeNodeId> nodeIds;
    if (!guiDoc || !guiDoc->guiApplication())
        return nodeIds;

    const GuiApplication* guiApp = guiDoc->guiApplication();
    const DocumentPtr doc = guiDoc->document();
    for (const ApplicationItem& appItem : guiApp->selectionModel()->selectedItems()) {
        if (appItem.isDocumentTreeNode() && appItem.document() == doc)
            nodeIds.push_back(appItem.documentTreeNode().id());
    }
    return nodeIds;
}

void WidgetGuiDocument::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    this->layoutViewControls();
    this->layoutWidgetPanels();
    if (m_widgetMouseGesture)
        m_widgetMouseGesture->setGeometry(this->rect());
}

void WidgetGuiDocument::configureMouseGestures(bool enabled, bool eightDirections)
{
    if (m_controller)
        m_controller->setMouseGesturesEnabled(enabled);

    if (!m_widgetMouseGesture)
        return;

    if (!enabled)
        m_widgetMouseGesture->endGesture();

    if (eightDirections) {
        m_widgetMouseGesture->setSectors({
            { tr("Normal To"),    QStringLiteral("normal-to") },
            { tr("Auto Color"),   QStringLiteral("auto-color") },
            { tr("Section"),      QStringLiteral("toggle-section") },
            { tr("Wireframe"),    QStringLiteral("wireframe") },
            { tr("Isometric"),    QStringLiteral("view-isometric") },
            { tr("Shaded+Edges"), QStringLiteral("shaded-edges") },
            { tr("Measure"),      QStringLiteral("toggle-measure") },
            { tr("Fit All"),      QStringLiteral("fit-all") }
        });
    }
    else {
        m_widgetMouseGesture->setSectors({
            { tr("Normal To"), QStringLiteral("normal-to") },
            { tr("Section"),   QStringLiteral("toggle-section") },
            { tr("Isometric"), QStringLiteral("view-isometric") },
            { tr("Measure"),   QStringLiteral("toggle-measure") }
        });
    }
}

void WidgetGuiDocument::focusAndZoomToNode(TreeNodeId nodeId)
{
    if (!m_guiDoc || nodeId == 0)
        return;

    const DocumentPtr doc = m_guiDoc->document();
    if (!doc || doc->modelTreeNodeLabel(nodeId).IsNull())
        return;

    const DocumentTreeNode docTreeNode(doc, nodeId);
    if (m_guiDoc->guiApplication() && m_guiDoc->guiApplication()->selectionModel()) {
        auto* selModel = m_guiDoc->guiApplication()->selectionModel();
        selModel->clear();
        const ApplicationItem appItem(docTreeNode);
        selModel->add(appItem);
    }
    emit this->locateInModelTreeRequested(docTreeNode);
    this->zoomToSelected();
}

QWidget* WidgetGuiDocument::createWidgetPanelContainer(QWidget* widgetContents)
{
    auto panel = new PanelView3d(this);
    QtWidgetsUtils::addContentsWidget(panel, widgetContents);
    panel->show();
    panel->adjustSize();
    return panel;
}

void WidgetGuiDocument::updageWidgetPanelControls(QWidget* panelWidget, ButtonFlat* btnPanel)
{
    this->exclusiveButtonCheck(btnPanel);
    if (panelWidget) {
        panelWidget->parentWidget()->setVisible(btnPanel->isChecked());
        this->layoutWidgetPanel(panelWidget);
    }
}

void adjustWidgetSize(QWidget* widget)
{
    widget->updateGeometry();
    if (static_cast<const PanelView3d*>(widget->parentWidget()))
        widget->parentWidget()->adjustSize();
}

void WidgetGuiDocument::toggleWidgetGrid(bool on)
{
    if (!m_widgetGrid && on && m_guiDoc) {
        m_widgetGrid = new WidgetGrid(m_guiDoc->graphicsView());
        auto container = this->createWidgetPanelContainer(m_widgetGrid);
        QObject::connect(
            m_widgetGrid, &WidgetGrid::sizeAdjustmentRequested,
            container, [=]{ adjustWidgetSize(m_widgetGrid); },
            Qt::QueuedConnection
        );
    }

    this->updageWidgetPanelControls(m_widgetGrid, m_btnGrid);
}

void WidgetGuiDocument::toggleWidgetClipPlanes(bool on)
{
    if (!m_widgetClipPlanes && on && m_guiDoc) {
        m_widgetClipPlanes = new WidgetClipPlanes(m_guiDoc->graphicsView());
        this->createWidgetPanelContainer(m_widgetClipPlanes);
        m_vecSignalConn.push_back(
            m_guiDoc->signalGraphicsBoundingBoxChanged.connectSlot(&WidgetClipPlanes::setRanges, m_widgetClipPlanes)
        );
        m_widgetClipPlanes->setRanges(m_guiDoc->graphicsBoundingBox());
        QObject::connect(
            m_widgetClipPlanes, &WidgetClipPlanes::sectionFromFaceRequested,
            this, &WidgetGuiDocument::sectionFromSelectedFace
        );
    }

    this->updageWidgetPanelControls(m_widgetClipPlanes, m_btnEditClipping);
}

void WidgetGuiDocument::toggleWidgetExplode(bool on)
{
    if (!m_widgetExplodeAsm && on && m_guiDoc) {
        m_widgetExplodeAsm = new WidgetExplodeAssembly(m_guiDoc);
        this->createWidgetPanelContainer(m_widgetExplodeAsm);
    }

    this->updageWidgetPanelControls(m_widgetExplodeAsm, m_btnExplode);
}

void WidgetGuiDocument::toggleWidgetMeasure(bool on)
{
    this->clearPickedFace();
    this->resetNormalToRepeatState();

    if (!m_widgetMeasure && on && m_guiDoc) {
        m_widgetMeasure = new WidgetMeasure(m_guiDoc);
        auto container = this->createWidgetPanelContainer(m_widgetMeasure);
        QObject::connect(
            m_widgetMeasure, &WidgetMeasure::sizeAdjustmentRequested,
            container, [=]{ adjustWidgetSize(m_widgetMeasure); },
            Qt::QueuedConnection
        );
    }

    if (m_widgetMeasure)
        m_widgetMeasure->setMeasureOn(on);

    this->updageWidgetPanelControls(m_widgetMeasure, m_btnMeasure);
}

void WidgetGuiDocument::exclusiveButtonCheck(const ButtonFlat* btnCheck)
{
    if (!btnCheck || !btnCheck->isChecked())
        return;

    ButtonFlat* arrayToggleBtn[] = { m_btnGrid, m_btnEditClipping, m_btnExplode, m_btnMeasure };
    for (ButtonFlat* btn : arrayToggleBtn) {
        assert(btn->isCheckable());
        if (btn != btnCheck)
            btn->setChecked(false);
    }
}

void WidgetGuiDocument::layoutWidgetPanel(QWidget* panel)
{
    QWidget* widget = panel ? panel->parentWidget() : nullptr;
    if (widget) {
        const QRect ctrlRect = this->viewControlsRect();
        const int margin = panel->devicePixelRatio() * Internal_widgetMargin;
        widget->move(ctrlRect.left(), ctrlRect.bottom() + margin);
    }
}

void WidgetGuiDocument::layoutWidgetPanels()
{
    QWidget* widgetPanels[] = {
        m_widgetGrid, m_widgetClipPlanes, m_widgetExplodeAsm, m_widgetMeasure
    };
    for (QWidget* panel : widgetPanels)
        this->layoutWidgetPanel(panel);
}

ButtonFlat* WidgetGuiDocument::createViewBtn(QWidget* parent, Theme::Icon icon, const QString& tooltip) const
{
    const QColor bkgndColor =
        m_qtOccView->supportsWidgetOpacity() ?
            Qt::transparent :
            mayoTheme()->color(Theme::Color::ButtonView3d_Background)
    ;

    auto btn = new ButtonFlat(parent);
    const double pxRatio = btn->devicePixelRatio();
    btn->setBackgroundBrush(bkgndColor);
    btn->setCheckedBrush(mayoTheme()->color(Theme::Color::ButtonView3d_Checked));
    btn->setHoverBrush(mayoTheme()->color(Theme::Color::ButtonView3d_Hover));
    btn->setIcon(mayoTheme()->icon(icon));
    btn->setIconSize(pxRatio * QSize{24, 24});
    btn->setFixedSize(pxRatio * QSize{40, 40});
    btn->setToolTip(tooltip);
    return btn;
}

QMenu* WidgetGuiDocument::createViewMenu(QWidget* parent) const
{
    static MenuIconSizeStyle* menuStyle = nullptr;
    if (!menuStyle) {
        menuStyle = new MenuIconSizeStyle;
        menuStyle->setMenuIconSize(m_btnFitAll->iconSize().width());
    }

    auto menu = new QMenu(parent);
    menu->setStyle(menuStyle);
    const QString strPanelBkgndColor = this->panelBackgroundColor().name(QColor::HexArgb);
    menu->setStyleSheet(QString("QMenu { background:%1; border: 0px }").arg(strPanelBkgndColor));
    menu->setWindowFlags(menu->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    if (m_qtOccView->supportsWidgetOpacity())
        menu->setAttribute(Qt::WA_TranslucentBackground);

    return menu;
}

void WidgetGuiDocument::popupViewMenu(QMenu* menu, const ButtonFlat* menuBtn, const QWidget* container)
{
    menu->popup(menuBtn->mapToGlobal(QPoint{0, container->height()}));
}

void WidgetGuiDocument::createMenuViewProjections(QWidget* container)
{
    struct ButtonCreationData {
        V3d_TypeOfOrientation proj;
        Theme::Icon icon;
        QString text;
    };
    const ButtonCreationData btnCreationData[] = {
        { V3d_XposYnegZpos, Theme::Icon::View3dIso, tr("Isometric") },
        { V3d_Ypos, Theme::Icon::View3dBack,   tr("Back")},
        { V3d_Yneg, Theme::Icon::View3dFront,  tr("Front") },
        { V3d_Xneg, Theme::Icon::View3dLeft,   tr("Left") },
        { V3d_Xpos, Theme::Icon::View3dRight,  tr("Right") },
        { V3d_Zpos, Theme::Icon::View3dTop,    tr("Top") },
        { V3d_Zneg, Theme::Icon::View3dBottom, tr("Bottom") }
    };

    const QString strTemplateTooltip =
        tr("<b>Left-click</b>: popup menu of pre-defined views\n"
           "<b>CTRL+Left-click</b>: apply '%1' view");
    auto menuBtn = this->createViewBtn(container, Theme::Icon::View3dIso, QString{});
    container->layout()->addWidget(menuBtn);
    menuBtn->setToolTip(strTemplateTooltip.arg(btnCreationData[0].text));
    menuBtn->setData(static_cast<int>(btnCreationData[0].proj));
    auto menu = this->createViewMenu(menuBtn);

    for (const ButtonCreationData& btnData : btnCreationData) {
        auto action = menu->addAction(mayoTheme()->icon(btnData.icon), btnData.text);
        QObject::connect(action, &QAction::triggered, this, [=]{
            if (!m_guiDoc)
                return;
            m_guiDoc->setViewCameraOrientation(btnData.proj, GuiDocument::ViewOrientationFlag_FitAll);
            menuBtn->setIcon(action->icon());
            menuBtn->setToolTip(strTemplateTooltip.arg(btnData.text));
            menuBtn->setData(int(btnData.proj));
            menuBtn->update();
        });
    }

    //QStyle::PE_IndicatorArrowDown
    QObject::connect(menuBtn, &ButtonFlat::clicked, this, [=]{
        if (!m_guiDoc)
            return;
        if (!QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ControlModifier)) {
            WidgetGuiDocument::popupViewMenu(menu, menuBtn, container);
        }
        else {
            auto orientation = V3d_TypeOfOrientation(menuBtn->data().toInt());
            m_guiDoc->setViewCameraOrientation(orientation, GuiDocument::ViewOrientationFlag_FitAll);
        }
    });
}

void WidgetGuiDocument::createMenuItemVisibility(QWidget* container)
{
    auto menuBtn = this->createViewBtn(container, Theme::Icon::VisibilityMenu, QString{});
    container->layout()->addWidget(menuBtn);
    menuBtn->setToolTip(tr("Show/hide items"));
    auto menu = this->createViewMenu(menuBtn);

    // Helper function to make addition of QMenu actions more straightforward
    auto fnAddAction = [=](Theme::Icon icon, const QString& text) {
        return menu->addAction(mayoTheme()->icon(icon), text);
    };
    // Create menu actions
    auto actionShowAll = fnAddAction(Theme::Icon::VisibilityShowAll, tr("Show all"));
    auto actionShowSel = fnAddAction(Theme::Icon::VisibilityShowSelection, tr("Show selection"));
    auto actionHideSel = fnAddAction(Theme::Icon::VisibilityHideSelection, tr("Hide selection"));
    auto actionShowSelOnly = fnAddAction(Theme::Icon::VisibilityShowSelectionOnly, tr("Show only selection"));

    const DocumentPtr doc = m_guiDoc->document();
    // Helper function to get the selected tree nodes(ids) in the document
    auto fnGetDocSelectedNodeIds = [=]() -> std::vector<TreeNodeId> {
        return WidgetGuiDocument::selectedDocumentNodeIds(m_guiDoc);
    };

    // "Show all" action
    QObject::connect(actionShowAll, &QAction::triggered, this, [=]{
        if (!m_guiDoc)
            return;
        for (TreeNodeId nodeId : doc->allEntityNodeIds())
            m_guiDoc->setNodeVisible(nodeId, true);
        m_guiDoc->graphicsScene()->redraw();
    });

    // "Show selection" action
    QObject::connect(actionShowSel, &QAction::triggered, this, [=]{
        if (!m_guiDoc)
            return;
        for (TreeNodeId nodeId : fnGetDocSelectedNodeIds())
            m_guiDoc->setNodeVisible(nodeId, true);
        m_guiDoc->graphicsScene()->redraw();
    });

    // "Hide selection" action
    QObject::connect(actionHideSel, &QAction::triggered, this, [=]{
        if (!m_guiDoc)
            return;
        for (TreeNodeId nodeId : fnGetDocSelectedNodeIds())
            m_guiDoc->setNodeVisible(nodeId, false);
        m_guiDoc->graphicsScene()->redraw();
    });

    // "Show selection only" action
    QObject::connect(actionShowSelOnly, &QAction::triggered, this, [=]{
        if (!m_guiDoc)
            return;
        // Hide all entities(root nodes)
        for (TreeNodeId nodeId : doc->allEntityNodeIds())
            m_guiDoc->setNodeVisible(nodeId, false);

        // Show selected document nodes
        for (TreeNodeId nodeId : fnGetDocSelectedNodeIds())
            m_guiDoc->setNodeVisible(nodeId, true);

        m_guiDoc->graphicsScene()->redraw();
    });

    // Popup menu
    QObject::connect(menuBtn, &ButtonFlat::clicked, this, [=]{
        if (!m_guiDoc)
            return;
        const bool allEntityVisible = std::all_of(
            doc->allEntityNodeIds().begin(), doc->allEntityNodeIds().end(),
            [=](TreeNodeId nodeId) { return m_guiDoc->nodeVisibleState(nodeId) == CheckState::On; }
        );
        const auto vecSelectedNodeId = fnGetDocSelectedNodeIds();
        const bool allSelectedItemVisible = std::all_of(
            vecSelectedNodeId.cbegin(), vecSelectedNodeId.cend(),
            [=](TreeNodeId nodeId) { return m_guiDoc->nodeVisibleState(nodeId) == CheckState::On; }
        );
        const bool allSelectedItemHidden = std::all_of(
            vecSelectedNodeId.cbegin(), vecSelectedNodeId.cend(),
            [=](TreeNodeId nodeId) { return m_guiDoc->nodeVisibleState(nodeId) == CheckState::Off; }
        );

        actionShowAll->setEnabled(!allEntityVisible);
        actionShowSel->setEnabled(!allSelectedItemVisible);
        actionHideSel->setEnabled(!allSelectedItemHidden);
        actionShowSelOnly->setEnabled(!vecSelectedNodeId.empty());
        WidgetGuiDocument::popupViewMenu(menu, menuBtn, container);
    });
}

QRect WidgetGuiDocument::viewControlsRect() const
{
    return m_widgetBtns->frameGeometry();
}

void WidgetGuiDocument::layoutViewControls()
{
    if (!m_guiDoc)
        return;

    const int margin = this->devicePixelRatio() * 2 * Internal_widgetMargin;
    auto fnGetViewControlsPos = [=]() -> QPoint {
        if (m_guiDoc->viewTrihedronMode() == GuiDocument::ViewTrihedronMode::AisViewCube) {
            const int viewCubeBndSize = m_guiDoc->aisViewCubeBoundingSize() / m_guiDoc->devicePixelRatio();
            if (m_guiDoc->viewTrihedronCorner() == Aspect_TOTP_LEFT_UPPER)
                return { margin, viewCubeBndSize + margin };
        }

        return { margin, margin };
    };

    m_widgetBtns->move(fnGetViewControlsPos());
}

void WidgetGuiDocument::updatePickedFaceFromClick(int x, int y)
{
    this->clearPickedFace();

    if (!m_guiDoc)
        return;

    auto gfxScene = m_guiDoc->graphicsScene();
    if (gfxScene->selectedCount() != 1) {
        this->resetNormalToRepeatState();
        return;
    }

    const GraphicsOwnerPtr owner = gfxScene->firstSelectedOwner();
    if (!owner) {
        this->resetNormalToRepeatState();
        return;
    }

    if (auto brepOwner = OccHandle<StdSelect_BRepOwner>::DownCast(owner)) {
        if (brepOwner->HasShape()) {
            const TopAbs_ShapeEnum shapeType = brepOwner->Shape().ShapeType();
            if (shapeType == TopAbs_FACE)
                return; // Resolved directly via Path A on Normal To

            if (shapeType == TopAbs_VERTEX || shapeType == TopAbs_EDGE || shapeType == TopAbs_WIRE) {
                this->resetNormalToRepeatState();
                return;
            }
        }
    }

    auto gfxObject = GraphicsObjectPtr::DownCast(owner->Selectable());
    if (!gfxObject || GuiDocument::isAisViewCubeObject(gfxObject)) {
        this->resetNormalToRepeatState();
        return;
    }

    const GraphicsObjectDriverPtr gfxDriver = GraphicsObjectDriver::get(gfxObject);
    if (!gfxDriver || GraphicsShapeObjectDriverPtr::DownCast(gfxDriver).IsNull()) {
        this->resetNormalToRepeatState();
        return;
    }

    const TreeNodeId nodeId = m_guiDoc->nodeFromGraphicsObject(gfxObject);
    if (nodeId == 0) {
        this->resetNormalToRepeatState();
        return;
    }

    const TopoDS_Shape localShape = NormalToUtils::extractLocalShape(gfxObject);
    if (localShape.IsNull()) {
        this->resetNormalToRepeatState();
        return;
    }

    const OccHandle<V3d_View>& v3dView = m_guiDoc->v3dView();
    if (v3dView.IsNull() || !v3dView->IfWindow()) {
        this->resetNormalToRepeatState();
        return;
    }

    const double dpr = this->devicePixelRatioF();
    const int px = std::lround(x * dpr);
    const int py = std::lround(y * dpr);
    double rx = 0.;
    double ry = 0.;
    double rz = 0.;
    double dx = 0.;
    double dy = 0.;
    double dz = 0.;
    v3dView->ConvertWithProj(px, py, rx, ry, rz, dx, dy, dz);
    const gp_Vec dirVec(dx, dy, dz);
    if (dirVec.SquareMagnitude() <= gp::Resolution()) {
        this->resetNormalToRepeatState();
        return;
    }

    const gp_Lin worldRay(gp_Pnt(rx, ry, rz), gp_Dir(dirVec));
    const gp_Trsf trsf = gfxScene->objectTransformation(gfxObject);
    const std::optional<NormalToUtils::FacePickResult> picked =
        NormalToUtils::pickFaceAlongRay(localShape, trsf, worldRay);
    if (picked) {
        m_lastPickedFace.localFace = picked->localFace;
        m_lastPickedFace.trsf = picked->trsf;
        m_lastPickedFace.nodeId = nodeId;
        m_lastPickedFace.gfxObject = gfxObject;
    }
    else {
        this->resetNormalToRepeatState();
    }
}

std::optional<WidgetGuiDocument::PickedFace> WidgetGuiDocument::resolveTargetFaceForNormalTo() const
{
    if (!m_guiDoc)
        return std::nullopt;

    auto gfxScene = m_guiDoc->graphicsScene();

    // Path A: explicit face selection owner (e.g. Measure mode or single-face shape)
    std::optional<PickedFace> explicitFace;
    bool explicitNonFace = false;
    gfxScene->foreachSelectedOwner([&](const GraphicsOwnerPtr& owner) {
        auto brepOwner = OccHandle<StdSelect_BRepOwner>::DownCast(owner);
        if (!brepOwner || !brepOwner->HasShape())
            return;

        const TopAbs_ShapeEnum shapeType = brepOwner->Shape().ShapeType();
        if (shapeType == TopAbs_FACE) {
            if (explicitFace)
                return;

            auto gfxObj = GraphicsObjectPtr::DownCast(brepOwner->Selectable());
            const TreeNodeId nodeId = gfxObj ? m_guiDoc->nodeFromGraphicsObject(gfxObj) : 0;
            if (nodeId != 0 && m_guiDoc->nodeVisibleState(nodeId) == CheckState::Off)
                return;
            if (gfxObj && !gfxScene->isObjectVisible(gfxObj))
                return;

            PickedFace face;
            face.localFace = TopoDS::Face(brepOwner->Shape());
            face.trsf = gfxObj ? gfxScene->objectTransformation(gfxObj) : brepOwner->Location().Transformation();
            face.nodeId = nodeId;
            face.gfxObject = gfxObj;
            explicitFace = std::move(face);
        }
        else if (shapeType == TopAbs_VERTEX || shapeType == TopAbs_EDGE || shapeType == TopAbs_WIRE) {
            explicitNonFace = true;
        }
    });

    if (explicitNonFace)
        return std::nullopt;

    if (explicitFace)
        return explicitFace;

    // Path B: ray-picked face from last 3D viewport click in normal selection mode 0
    if (gfxScene->selectedCount() == 1
        && !m_lastPickedFace.localFace.IsNull()
        && m_lastPickedFace.nodeId != 0
        && !m_lastPickedFace.gfxObject.IsNull()
        && m_guiDoc->nodeVisibleState(m_lastPickedFace.nodeId) != CheckState::Off
        && gfxScene->isObjectVisible(m_lastPickedFace.gfxObject))
    {
        const GraphicsOwnerPtr firstOwner = gfxScene->firstSelectedOwner();
        if (firstOwner && firstOwner->Selectable() == m_lastPickedFace.gfxObject) {
            PickedFace result = m_lastPickedFace;
            result.trsf = gfxScene->objectTransformation(m_lastPickedFace.gfxObject);
            return result;
        }
    }

    return std::nullopt;
}

void WidgetGuiDocument::clearPickedFace()
{
    m_lastPickedFace.localFace.Nullify();
    m_lastPickedFace.trsf = gp_Trsf{};
    m_lastPickedFace.nodeId = 0;
    m_lastPickedFace.gfxObject.Nullify();
}

void WidgetGuiDocument::resetNormalToRepeatState()
{
    m_normalToLastFace.Nullify();
    m_normalToLastNodeId = 0;
    m_hasNormalToLastEyeDir = false;
    m_normalToFlipped = false;
}

bool WidgetGuiDocument::hasPlanarFaceSelected() const
{
    const std::optional<PickedFace> targetFace = this->resolveTargetFaceForNormalTo();
    return targetFace
        && !targetFace->localFace.IsNull()
        && BRepAdaptor_Surface(targetFace->localFace).GetType() == GeomAbs_Plane;
}

void WidgetGuiDocument::handleMiddleClickPivot(int x, int y)
{
    if (!m_guiDoc || !m_controller)
        return;

    const OccHandle<V3d_View>& v3dView = m_guiDoc->v3dView();
    if (v3dView.IsNull() || !v3dView->IfWindow())
        return;

    const double dpr = this->devicePixelRatioF();
    const int px = std::lround(x * dpr);
    const int py = std::lround(y * dpr);
    auto selector = m_guiDoc->graphicsScene()->mainSelector();
    selector->Pick(px, py, v3dView);

    bool pivotSet = false;
    if (selector->NbPicked() > 0) {
        const GraphicsOwnerPtr pickedOwner = selector->Picked(1);
        auto pickedObj = pickedOwner
            ? GraphicsObjectPtr::DownCast(pickedOwner->Selectable())
            : GraphicsObjectPtr{};
        if (!GuiDocument::isAisViewCubeObject(pickedObj)) {
            m_controller->setRotationPivot(selector->PickedPoint(1));
            pivotSet = true;
        }
    }

    if (!pivotSet)
        m_controller->clearRotationPivot();
}

void WidgetGuiDocument::selectNodeForContextMenu(int x, int y)
{
    if (!m_guiDoc)
        return;

    auto gfxScene = m_guiDoc->graphicsScene();
    const double dpr = this->devicePixelRatioF();
    gfxScene->highlightAt(std::lround(x * dpr), std::lround(y * dpr), m_guiDoc->v3dView());
    const GraphicsOwnerPtr highlighted = gfxScene->currentHighlightedOwner();
    if (!highlighted)
        return;

    auto gfxObj = GraphicsObjectPtr::DownCast(highlighted->Selectable());
    if (!gfxObj || GuiDocument::isAisViewCubeObject(gfxObj))
        return;

    const TreeNodeId hitNodeId = m_guiDoc->nodeFromGraphicsObject(gfxObj);
    if (hitNodeId == 0)
        return;

    const std::vector<TreeNodeId> currSelected = WidgetGuiDocument::selectedDocumentNodeIds(m_guiDoc);
    const bool alreadySelected =
        std::find(currSelected.cbegin(), currSelected.cend(), hitNodeId) != currSelected.cend();
    if (!alreadySelected) {
        m_inViewportClick = true;
        auto _ = gsl::finally([this] { m_inViewportClick = false; });

        const GraphicsScene::SelectionMode prevMode = gfxScene->selectionMode();
        if (prevMode != GraphicsScene::SelectionMode::Single)
            gfxScene->setSelectionMode(GraphicsScene::SelectionMode::Single);

        gfxScene->select();

        if (prevMode != GraphicsScene::SelectionMode::Single)
            gfxScene->setSelectionMode(prevMode);

        this->updatePickedFaceFromClick(x, y);
        m_qtOccView->redraw();
    }
    else if (currSelected.size() == 1 && m_lastPickedFace.localFace.IsNull()) {
        this->updatePickedFaceFromClick(x, y);
    }
}

void WidgetGuiDocument::showContextMenuAt(const QPoint& globalPos, bool fromModelTree)
{
    if (!m_guiDoc || m_guiDoc->document().IsNull())
        return;

    const DocumentPtr doc = m_guiDoc->document();
    const std::vector<TreeNodeId> selectedNodes = WidgetGuiDocument::selectedDocumentNodeIds(m_guiDoc);

    AssemblyContextMenuActions actions;
    actions.hasSelection = !selectedNodes.empty();
    actions.anySelectedVisible = std::any_of(
        selectedNodes.cbegin(),
        selectedNodes.cend(),
        [this](TreeNodeId id) { return m_guiDoc->nodeVisibleState(id) != CheckState::Off; }
    );
    actions.allSelectedVisible = !selectedNodes.empty() && std::all_of(
        selectedNodes.cbegin(),
        selectedNodes.cend(),
        [this](TreeNodeId id) { return m_guiDoc->nodeVisibleState(id) == CheckState::On; }
    );
    const auto entityIds = doc->allEntityNodeIds();
    actions.allDocumentVisible = std::all_of(
        entityIds.begin(),
        entityIds.end(),
        [this](TreeNodeId id) { return m_guiDoc->nodeVisibleState(id) == CheckState::On; }
    );
    actions.isIsolateActive = m_guiDoc->isIsolateActive();
    actions.isAutoPartColoringOn = m_guiDoc->isAutoPartColoringOn();
    actions.hasPlanarFaceSelected = !fromModelTree && this->hasPlanarFaceSelected();

    actions.toggleVisibility = [this] { this->toggleSelectionVisibility(); };
    actions.isolateSelection = [this] {
        const std::vector<TreeNodeId> ids = WidgetGuiDocument::selectedDocumentNodeIds(m_guiDoc);
        if (!ids.empty())
            m_guiDoc->isolateNodes(ids);
    };
    actions.exitIsolate = [this] { m_guiDoc->exitIsolate(); };
    actions.setTransparency = [this](double alpha) {
        for (TreeNodeId id : WidgetGuiDocument::selectedDocumentNodeIds(m_guiDoc))
            m_guiDoc->setNodeTransparency(id, alpha);
    };
    actions.zoomToSelected = [this] { this->zoomToSelected(); };
    if (!selectedNodes.empty()) {
        const TreeNodeId firstNodeId = selectedNodes.front();
        actions.locateInModelTree = [this, doc, firstNodeId] {
            emit this->locateInModelTreeRequested(DocumentTreeNode{ doc, firstNodeId });
        };
    }
    actions.showAllHidden = [this] { m_guiDoc->showAllNodes(); };
    actions.setAutoPartColoring = [this](bool on) { m_guiDoc->setAutoPartColoring(on); };
    actions.sectionFromSelectedFace = [this] { this->sectionFromSelectedFace(); };
    actions.openMassProperties = [this] {
        auto* dlg = new DialogMassProperties(m_guiDoc, this->window());
        QtWidgetsUtils::asyncDialogExec(dlg);
    };
    actions.openInSolidWorks = [this] {
        ExternalTools::openInSolidWorks(
            m_appContext,
            m_guiDoc,
            AppModule::get()->properties()->solidWorksExePath,
            [this] { emit this->openOptionsRequested(); }
        );
    };
    actions.exportPartStep = [this] {
        ExternalTools::exportSelectedPartsStep(m_appContext, m_guiDoc);
    };
    actions.exportPartStl = [this] {
        ExternalTools::exportSelectedPartsHighPrecisionStl(m_appContext, m_guiDoc);
    };
    actions.sendToBambuStudio = [this] {
        ExternalTools::sendToBambuStudio(
            m_appContext,
            m_guiDoc,
            AppModule::get()->properties()->bambuStudioExePath,
            [this] { emit this->openOptionsRequested(); }
        );
    };

    QMenu* menu = createAssemblyContextMenu(actions, this);
    if (menu) {
        QObject::connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
        menu->popup(globalPos);
    }
}

} // namespace Mayo
