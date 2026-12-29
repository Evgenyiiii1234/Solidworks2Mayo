/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/document.h"
#include "../base/document_tree_node.h"
#include "../base/signal.h"
#include "../graphics/graphics_object_ptr.h"
#include "theme.h"
#include "widget_occ_view_controller.h"

#include <QtWidgets/QWidget>
#include <TopoDS_Face.hxx>
#include <V3d_TypeOfOrientation.hxx>
#include <gp_Dir.hxx>
#include <gp_Trsf.hxx>

#include <optional>
#include <vector>

class QMenu;

namespace Mayo {

class ButtonFlat;
class GuiDocument;
class IAppContext;
class IWidgetOccView;
class WidgetClipPlanes;
class WidgetExplodeAssembly;
class WidgetGrid;
class WidgetMeasure;
class WidgetMouseGesture;

// QWidget providing user-interaction with a GuiDocument object
class WidgetGuiDocument : public QWidget {
    Q_OBJECT
public:
    WidgetGuiDocument(GuiDocument* guiDoc, QWidget* parent = nullptr);
    ~WidgetGuiDocument();

    GuiDocument* guiDocument() const { return m_guiDoc; }
    WidgetOccViewController* controller() const { return m_controller; }
    IWidgetOccView* view() const { return m_qtOccView; }

    Document::Identifier documentIdentifier() const;
    void setAppContext(IAppContext* context);

    QColor panelBackgroundColor() const;

    void fitAll();
    void zoomToSelected();

    bool isClipPlanesOn() const;
    void setClipPlanesOn(bool on);
    void sectionFromSelectedFace();
    void flipSectionDirection();
    void toggleSection();

    bool isMeasureOn() const;
    void setMeasureOn(bool on);
    void toggleMeasure();

    void toggleSelectionVisibility();
    void normalTo();
    void showContextMenuAt(const QPoint& globalPos, bool fromModelTree = false);
    void configureMouseGestures(bool enabled, bool eightDirections);
    void focusAndZoomToNode(TreeNodeId nodeId);

    static std::vector<TreeNodeId> selectedDocumentNodeIds(const GuiDocument* guiDoc);

signals:
    void locateInModelTreeRequested(const Mayo::DocumentTreeNode& node);
    void openOptionsRequested();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    QWidget* createWidgetPanelContainer(QWidget* widgetContents);
    void updageWidgetPanelControls(QWidget* panelWidget, ButtonFlat* btnPanel);

    void toggleWidgetGrid(bool on);
    void toggleWidgetClipPlanes(bool on);
    void toggleWidgetExplode(bool on);
    void toggleWidgetMeasure(bool on);
    void exclusiveButtonCheck(const ButtonFlat* btn);

    void createMenuViewProjections(QWidget* container);
    void createMenuItemVisibility(QWidget* container);
    QRect viewControlsRect() const;
    void layoutViewControls();
    void layoutWidgetPanel(QWidget* panel);
    void layoutWidgetPanels();

    ButtonFlat* createViewBtn(QWidget* parent, Theme::Icon icon, const QString& tooltip) const;
    QMenu* createViewMenu(QWidget* parent) const;
    static void popupViewMenu(QMenu* menu, const ButtonFlat* btnMenu, const QWidget* container);

    struct PickedFace {
        TopoDS_Face localFace;
        gp_Trsf trsf;
        TreeNodeId nodeId = 0;
        GraphicsObjectPtr gfxObject;
    };

    void updatePickedFaceFromClick(int x, int y);
    std::optional<PickedFace> resolveTargetFaceForNormalTo() const;
    bool hasPlanarFaceSelected() const;
    void handleMiddleClickPivot(int x, int y);
    void selectNodeForContextMenu(int x, int y);
    void clearPickedFace();
    void resetNormalToRepeatState();
    void detachGuiDocument();

    GuiDocument* m_guiDoc = nullptr;
    Document::Identifier m_docId = -1;
    IAppContext* m_appContext = nullptr;
    IWidgetOccView* m_qtOccView = nullptr;
    QWidget* m_widgetBtns = nullptr;
    WidgetOccViewController* m_controller = nullptr;
    WidgetClipPlanes* m_widgetClipPlanes = nullptr;
    WidgetExplodeAssembly* m_widgetExplodeAsm = nullptr;
    WidgetGrid* m_widgetGrid = nullptr;
    WidgetMeasure* m_widgetMeasure = nullptr;
    WidgetMouseGesture* m_widgetMouseGesture = nullptr;
    QRect m_rectControls;

    ButtonFlat* m_btnFitAll = nullptr;
    ButtonFlat* m_btnGrid = nullptr;
    ButtonFlat* m_btnEditClipping = nullptr;
    ButtonFlat* m_btnExplode = nullptr;
    ButtonFlat* m_btnMeasure = nullptr;
    ButtonFlat* m_btnAutoColor = nullptr;

    PickedFace m_lastPickedFace;
    TopoDS_Face m_normalToLastFace;
    TreeNodeId m_normalToLastNodeId = 0;
    gp_Dir m_normalToLastEyeDir;
    bool m_hasNormalToLastEyeDir = false;
    bool m_normalToFlipped = false;
    bool m_inViewportClick = false;
    std::vector<SignalConnectionHandle> m_vecSignalConn;
};

} // namespace Mayo
