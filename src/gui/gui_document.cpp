/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "gui_document.h"

#include "../base/application.h"
#include "../base/application_item.h"
#include "../base/bnd_utils.h"
#include "../base/caf_utils.h"
#include "../base/cpp_utils.h"
#include "../base/document.h"
#include "../base/math_utils.h"
#include "../base/string_conv.h"
#include "../base/tkernel_utils.h"
#include "../graphics/graphics_utils.h"
#include "../gui/gui_application.h"

#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
#  include <AIS_ViewCube.hxx>
#endif
#include <AIS_ColoredDrawer.hxx>
#include <AIS_ColoredShape.hxx>
#include <AIS_ConnectedInteractive.hxx>
#include <AIS_Trihedron.hxx>
#include <Geom_Axis2Placement.hxx>
#include <Graphic3d_GraphicDriver.hxx>
#include <Graphic3d_TypeOfLightSource.hxx>
#include <Graphic3d_TypeOfShadingModel.hxx>
#include <MeshVS_Drawer.hxx>
#include <MeshVS_DrawerAttribute.hxx>
#include <MeshVS_Mesh.hxx>
#include <Prs3d_ShadingAspect.hxx>
#include <V3d_AmbientLight.hxx>
#include <V3d_DirectionalLight.hxx>
#include <V3d_TypeOfOrientation.hxx>
#include <XCAFPrs_AISObject.hxx>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace Mayo {

namespace Internal {

static OccHandle<AIS_Trihedron> createOriginTrihedron()
{
    auto axis = makeOccHandle<Geom_Axis2Placement>(gp::XOY());
    auto aisTrihedron = makeOccHandle<AIS_Trihedron>(axis);
    aisTrihedron->SetDatumDisplayMode(Prs3d_DM_WireFrame);
    aisTrihedron->SetDrawArrows(false);
    aisTrihedron->Attributes()->DatumAspect()->LineAspect(Prs3d_DP_XAxis)->SetWidth(2.5);
    aisTrihedron->Attributes()->DatumAspect()->LineAspect(Prs3d_DP_YAxis)->SetWidth(2.5);
    aisTrihedron->Attributes()->DatumAspect()->LineAspect(Prs3d_DP_ZAxis)->SetWidth(2.5);
    aisTrihedron->SetDatumPartColor(Prs3d_DP_XAxis, Quantity_NOC_RED2);
    aisTrihedron->SetDatumPartColor(Prs3d_DP_YAxis, Quantity_NOC_GREEN2);
    aisTrihedron->SetDatumPartColor(Prs3d_DP_ZAxis, Quantity_NOC_BLUE2);
    aisTrihedron->SetLabel(Prs3d_DP_XAxis, "");
    aisTrihedron->SetLabel(Prs3d_DP_YAxis, "");
    aisTrihedron->SetLabel(Prs3d_DP_ZAxis, "");
    //aisTrihedron->SetTextColor(Quantity_NOC_GRAY40);
    aisTrihedron->SetSize(60);
    aisTrihedron->SetTransformPersistence(
        new Graphic3d_TransformPers(Graphic3d_TMF_ZoomPers, axis->Ax2().Location())
    );
    aisTrihedron->Attributes()->SetZLayer(Graphic3d_ZLayerId_Topmost);
    aisTrihedron->SetInfiniteState(true);
    return aisTrihedron;
}

static GuiDocument::GradientBackground& defaultGradientBackground()
{
    static GuiDocument::GradientBackground defaultGradientBackground{
        Quantity_NOC_GRAY50, Quantity_NOC_GRAY60, Aspect_GFM_VER
    };
    return defaultGradientBackground;
}

// Find the Up direction closest to current instead of `upStart`
// NOTE: excerpt from OpenCascade/src/AIS/AIS_ViewCube.cpp
static gp_Dir findClosestUpDirection(const OccHandle<Graphic3d_Camera>& camera, const gp_Dir& upStart)
{
    const gp_Dir newDir = camera->Direction();
    const gp_Ax1 newDirAx1(gp::Origin(), newDir);
    const gp_Dir upArray[] = {
        camera->Up(),
        camera->Up().Rotated(newDirAx1, MathConst::pi / 2.),
        camera->Up().Rotated(newDirAx1, MathConst::pi),
        camera->Up().Rotated(newDirAx1, MathConst::pi * 1.5),
    };

    double bestAngle = Precision::Infinite();
    gp_Dir upBest;
    for (const gp_Dir& up : upArray) {
        const double angle = up.Angle(upStart);
        if (bestAngle > angle) {
            bestAngle = angle;
            upBest = up;
        }
    }

    return upBest;
}

static Quantity_Color hsvToOccColor(double h, double s, double v)
{
    h = h - std::floor(h);
    const double h6 = h * 6.0;
    const int sector = static_cast<int>(std::floor(h6)) % 6;
    const double f = h6 - std::floor(h6);
    const double p = v * (1.0 - s);
    const double q = v * (1.0 - f * s);
    const double t = v * (1.0 - (1.0 - f) * s);
    double r = v;
    double g = t;
    double b = p;
    switch (sector) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    case 5: r = v; g = p; b = q; break;
    }
    return Quantity_Color(r, g, b, Quantity_TOC_sRGB);
}

} // namespace Internal

GuiDocument::GuiDocument(const DocumentPtr& doc, GuiApplication* guiApp)
    : m_guiApp(guiApp),
      m_document(doc),
      m_v3dView(m_gfxScene.createV3dView()),
      m_aisOriginTrihedron(Internal::createOriginTrihedron()),
      m_cameraAnimation(new V3dViewCameraAnimation)
{
    Expects(!doc.IsNull());

#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
    this->setViewTrihedronMode(ViewTrihedronMode::AisViewCube);
    this->setViewTrihedronCorner(Aspect_TOTP_LEFT_LOWER);
#else
    this->setViewTrihedronMode(ViewTrihedronMode::V3dViewZBuffer);
    this->setViewTrihedronCorner(Aspect_TOTP_LEFT_LOWER);
#endif

    //m_v3dView->SetShadingModel(Graphic3d_TypeOfShadingModel_Pbr);
    // 3D view - Configure stats
    m_v3dView->ChangeRenderingParams().CollectedStats = Graphic3d_RenderingParams::PerfCounters_Extended;
    m_v3dView->ChangeRenderingParams().StatsPosition = new Graphic3d_TransformPers(
        Graphic3d_TMF_2d, Aspect_TOTP_RIGHT_UPPER, Graphic3d_Vec2i(20, 20)
    );
    // 3D view - Enable anti-aliasing
    // NOTE Graphic3d_RenderingParams::NbMsaaSamples needs to be set just after an OpenGL is active,
    //      generally after binding to window
    //      Can't call Graphic3d_GraphicDriver::InquireLimit(MaxMsaa) here because it needs an
    //      OpenGL context
    m_v3dView->ChangeRenderingParams().IsAntialiasingEnabled = true;

    // 3D view - Set gradient background
    m_v3dView->SetBgGradientColors(
        GuiDocument::defaultGradientBackground().color1,
        GuiDocument::defaultGradientBackground().color2,
        GuiDocument::defaultGradientBackground().fillStyle
    );
    //m_v3dView->SetShadingModel(Graphic3d_TOSM_PBR);

    m_cameraAnimation->setView(m_v3dView);

    for (TreeNodeId nodeId : doc->allEntityNodeIds())
        this->mapEntity(nodeId);

    doc->signalEntityAdded.connectSlot(&GuiDocument::onDocumentEntityAdded, this);
    doc->signalEntityAboutToBeDestroyed.connectSlot(&GuiDocument::onDocumentEntityAboutToBeDestroyed, this);
    m_gfxScene.signalSelectionChanged.connectSlot(&GuiDocument::onGraphicsSelectionChanged, this);
}

Bnd_Box GuiDocument::graphicsBoundingBox(GraphicsBoundingBoxFlags flags) const
{
    if (flags == GraphicsBoundingBoxFlag::AllGraphics)
        return m_gfxBoundingBox;

    Bnd_Box bndBox;

    auto fnIsVisibleTreeNode = [=](TreeNodeId nodeId) {
        return (flags & OnlyVisibleGraphics) == 0 || this->nodeVisibleState(nodeId) == CheckState::On;
    };

    // Retrieve the application items being selected and visible
    auto appSelectionModel = this->guiApplication()->selectionModel();
    std::vector<ApplicationItem> appItems;
    if (flags & OnlySelectedGraphics) {
        for (const ApplicationItem& item : appSelectionModel->selectedItems()) {
            if (item.document() == this->document()
                && (!item.isDocumentTreeNode() || fnIsVisibleTreeNode(item.documentTreeNode().id())))
            {
                appItems.push_back(item);
            }
        }
    }

    // If no application items selected(and visible), then take the whole document
    if (appItems.empty())
        appItems = { ApplicationItem{this->document()} };

    // Helper function to extend main bounding box with each visible graphics object inside tree node
    auto fnAddTreeNodeBndBox = [&](TreeNodeId nodeId) {
        if (fnIsVisibleTreeNode(nodeId)) {
            this->foreachGraphicsObject(nodeId, [&](GraphicsObjectPtr gfxObject) {
                BndUtils::add(&bndBox, GraphicsUtils::AisObject_boundingBox(gfxObject));
            });
        }
    };

    // Iterate over application items to compute main bounding box
    for (const ApplicationItem& item : appItems) {
        const Tree<TDF_Label>& modelTree = item.document()->modelTree();
        if (item.isDocument())
            traverseTree(modelTree, fnAddTreeNodeBndBox);
        else
            traverseTree(item.documentTreeNode().id(), modelTree, fnAddTreeNodeBndBox);
    }

    return bndBox;
}

void GuiDocument::setDevicePixelRatio(double ratio)
{
    if (MathUtils::fuzzyEqual(m_devicePixelRatio, ratio))
        return;

    m_devicePixelRatio = ratio;
    switch (m_viewTrihedronMode) {
    case ViewTrihedronMode::None: {
        break;
    }
    case ViewTrihedronMode::V3dViewZBuffer: {
        this->v3dViewTrihedronDisplay(m_viewTrihedronCorner);
        break;
    }
    case ViewTrihedronMode::AisViewCube: {
        this->configureViewCubeSizes();
        if (m_aisViewCube)
            m_gfxScene.recomputeObjectPresentation(m_aisViewCube);
        break;
    }
    } // endswitch
}

GuiDocument::~GuiDocument()
{
    delete m_cameraAnimation;
    // IMPORTANT
    //    Calling V3d_View::Remove() here avoids TKOpenGl error "wglMakeCurrent() has failed"
    m_v3dView->Remove();
}

Document::Identifier GuiDocument::documentIdentifier() const
{
    return m_document ? m_document->identifier() : -1;
}

Document::Identifier GuiDocument::documentIdentifier(const GuiDocument* guiDoc)
{
    return guiDoc ? guiDoc->documentIdentifier() : -1;
}

void GuiDocument::foreachGraphicsObject(
        TreeNodeId nodeId, const std::function<void (GraphicsObjectPtr)>& fn
    ) const
{
    if (!fn)
        return;

    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    const GraphicsEntity* ptrItem = this->findGraphicsEntity(docModelTree.nodeRoot(nodeId));
    if (!ptrItem)
        return;

    traverseTree(nodeId, docModelTree, [&](TreeNodeId id) {
        GraphicsObjectPtr gfxObject = CppUtils::findValue(id, ptrItem->mapTreeNodeGfxObject);
        if (gfxObject)
            fn(gfxObject);
    });
}

TreeNodeId GuiDocument::nodeFromGraphicsObject(const GraphicsObjectPtr& gfxObject) const
{
    if (!gfxObject)
        return 0;

    for (const GraphicsEntity& gfxEntity: m_vecGraphicsEntity) {
        auto it = gfxEntity.mapGfxObjectTreeNode.find(gfxObject);
        if (it != gfxEntity.mapGfxObjectTreeNode.cend())
            return it->second;
    }

    return 0;
}

void GuiDocument::toggleNodeSelected(TreeNodeId nodeId)
{
    this->foreachGraphicsObject(nodeId, [=](GraphicsObjectPtr gfxObject) {
        m_gfxScene.toggleOwnerSelected(gfxObject->GlobalSelOwner());
    });
}

void GuiDocument::setNodeSelected(TreeNodeId nodeId, bool on)
{
    this->foreachGraphicsObject(nodeId, [=](GraphicsObjectPtr gfxObject) {
        m_gfxScene.setOwnerSelected(gfxObject->GlobalSelOwner(), on);
    });
}

int GuiDocument::activeDisplayMode(const GraphicsObjectDriverPtr& driver) const
{
    if (!driver)
        return -1;

    auto itDriver = m_mapGfxDriverDisplayMode.find(driver);
    if (itDriver != m_mapGfxDriverDisplayMode.cend())
        return itDriver->second;
    else
        return driver->defaultDisplayMode();
}

void GuiDocument::setActiveDisplayMode(const GraphicsObjectDriverPtr& driver, int mode)
{
    if (!driver)
        return;

    if (this->activeDisplayMode(driver) == mode)
        return;

    m_mapGfxDriverDisplayMode.insert_or_assign(driver, mode);
    for (const TreeNodeId entityNodeId : m_document->modelTree().roots()) {
        this->foreachGraphicsObject(entityNodeId, [&](GraphicsObjectPtr object) {
            if (GraphicsObjectDriver::get(object) == driver)
                driver->applyDisplayMode(object, mode);
        });
    }
}

CheckState GuiDocument::nodeVisibleState(TreeNodeId nodeId) const
{
    auto itFound = m_mapTreeNodeCheckState.find(nodeId);
    return itFound != m_mapTreeNodeCheckState.cend() ? itFound->second : CheckState::Off;
}

void GuiDocument::setNodeVisible(TreeNodeId nodeId, bool on)
{
    auto itNode = m_mapTreeNodeCheckState.find(nodeId);
    if (itNode == m_mapTreeNodeCheckState.end())
        return; // Error: unknown tree node

    const CheckState nodeVisibleState = on ? CheckState::On : CheckState::Off;
    if (itNode->second == nodeVisibleState)
        return; // Same visible state

    // Helper data/function to keep track of all the nodes whose visibility state is altered
    std::unordered_map<TreeNodeId, CheckState> mapNodeIdVisibleState;
    auto fnSetNodeVisibleState = [&](TreeNodeId id, CheckState state) {
        auto it = m_mapTreeNodeCheckState.find(id);
        if (it == m_mapTreeNodeCheckState.cend()) {
            m_mapTreeNodeCheckState[id] = state;
            mapNodeIdVisibleState[id] = state;
        }
        else if (it->second != state) {
            it->second = state;
            mapNodeIdVisibleState[id] = state;
        }
    };

    // Recursive show/hide of the input node graphics
    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    traverseTree(nodeId, docModelTree , [=](TreeNodeId id) {
        fnSetNodeVisibleState(id, nodeVisibleState);
    });
    this->foreachGraphicsObject(nodeId, [=](GraphicsObjectPtr gfxObject) {
        GraphicsUtils::AisObject_setVisible(gfxObject, on);
    });

    // Keep selection state of the input node: in case the node graphics are "shown" back again then
    // AIS object selection status is lost
    const ApplicationItem appItem({ m_document, nodeId });
    bool isAppItemSelected = m_guiApp->selectionModel()->isSelected(appItem);
    if (!isAppItemSelected) { // Check if a parent is selected
        TreeNodeId parentId = docModelTree.nodeParent(nodeId);
        while (parentId != 0 && !isAppItemSelected) {
            const ApplicationItem parentAppItem({ m_document, parentId });
            isAppItemSelected = m_guiApp->selectionModel()->isSelected(parentAppItem);
            parentId = docModelTree.nodeParent(parentId);
        }
    }

    if (on && isAppItemSelected)
        this->setNodeSelected(nodeId, true);

    // Keep selection state of input node children
    traverseTree(nodeId, docModelTree, [=](TreeNodeId childNodeId) {
        if (childNodeId != nodeId) {
            const ApplicationItem childAppItem({ m_document, childNodeId });
            const bool isChildNodeSelected = m_guiApp->selectionModel()->isSelected(childAppItem);
            if (on && isChildNodeSelected)
                this->setNodeSelected(childNodeId, true);
        }
    });

    // Parent nodes check state
    TreeNodeId parentId = docModelTree.nodeParent(nodeId);
    while (parentId != 0) {
        int childCount = 0;
        int checkedCount = 0;
        int uncheckedCount = 0;
        visitDirectChildren(parentId, docModelTree, [&](TreeNodeId id) {
            ++childCount;
            const CheckState childState = this->nodeVisibleState(id);
            if (childState == CheckState::On)
                ++checkedCount;
            else if (childState == CheckState::Off)
                ++uncheckedCount;
        });
        CheckState parentVisibleState = CheckState::Partially;
        if (checkedCount == childCount)
            parentVisibleState = CheckState::On;
        else if (uncheckedCount == childCount)
            parentVisibleState = CheckState::Off;

        fnSetNodeVisibleState(parentId, parentVisibleState);
        parentId = docModelTree.nodeParent(parentId);
    }

    // Notify all node visibility changes
    if (!mapNodeIdVisibleState.empty())
        this->signalNodesVisibilityChanged.send(mapNodeIdVisibleState);
}

void GuiDocument::isolateNodes(gsl::span<const TreeNodeId> nodeIds)
{
    if (nodeIds.empty() || !m_document)
        return;

    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    bool hasValidNode = false;
    for (TreeNodeId id : nodeIds) {
        if (m_mapTreeNodeCheckState.find(id) != m_mapTreeNodeCheckState.cend()) {
            hasValidNode = true;
            break;
        }
    }
    if (!hasValidNode)
        return;

    if (!m_isIsolateActive) {
        m_isolateSavedVisibility.clear();
        traverseTree(docModelTree, [&](TreeNodeId id) {
            if (docModelTree.nodeIsLeaf(id))
                m_isolateSavedVisibility.emplace(id, this->nodeVisibleState(id));
        });
        m_isIsolateActive = true;
    }

    for (TreeNodeId rootId : docModelTree.roots())
        this->setNodeVisible(rootId, false);

    for (TreeNodeId id : nodeIds) {
        if (m_mapTreeNodeCheckState.find(id) != m_mapTreeNodeCheckState.cend())
            this->setNodeVisible(id, true);
    }

    m_gfxScene.redraw();
}

void GuiDocument::exitIsolate()
{
    if (!m_isIsolateActive)
        return;

    for (const auto& [nodeId, state] : m_isolateSavedVisibility) {
        if (m_mapTreeNodeCheckState.find(nodeId) != m_mapTreeNodeCheckState.cend())
            this->setNodeVisible(nodeId, state == CheckState::On);
    }

    m_isolateSavedVisibility.clear();
    m_isIsolateActive = false;
    m_gfxScene.redraw();
}

void GuiDocument::showAllNodes()
{
    if (m_document) {
        for (TreeNodeId rootId : m_document->modelTree().roots())
            this->setNodeVisible(rootId, true);
    }

    m_isolateSavedVisibility.clear();
    m_isIsolateActive = false;
    m_gfxScene.redraw();
}

GraphicsObjectPtr GuiDocument::materializeUniqueGraphicsObject(TreeNodeId nodeId)
{
    if (!m_document)
        return {};

    const TreeNodeId mappedNodeId = this->resolveMappedGraphicsNodeId(nodeId);
    if (mappedNodeId == 0)
        return {};

    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    GraphicsEntity* entity = this->findGraphicsEntity(docModelTree.nodeRoot(mappedNodeId));
    if (!entity)
        return {};

    auto itMap = entity->mapTreeNodeGfxObject.find(mappedNodeId);
    if (itMap == entity->mapTreeNodeGfxObject.end())
        return {};

    const GraphicsObjectPtr oldObj = itMap->second;
    auto aisConn = OccHandle<AIS_ConnectedInteractive>::DownCast(oldObj);
    if (!aisConn)
        return oldObj;

    const TDF_Label nodeLabel = docModelTree.nodeData(mappedNodeId);
    TopLoc_Location loc;
    if (XCaf::isShapeReference(nodeLabel)) {
        const TreeNodeId grandParentNodeId = docModelTree.nodeParent(mappedNodeId);
        loc = XCaf::shapeAbsoluteLocation(docModelTree, grandParentNodeId);
    }
    else if (!docModelTree.nodeIsRoot(mappedNodeId)) {
        loc = XCaf::shapeAbsoluteLocation(docModelTree, mappedNodeId);
    }

    GraphicsObjectPtr newObj = m_guiApp->createGraphicsObject(nodeLabel);
    if (!newObj)
        return oldObj;

    newObj->SetLocalTransformation(loc);
    newObj->SetDisplayMode(oldObj->DisplayMode());
    newObj->Attributes()->SetFaceBoundaryDraw(oldObj->Attributes()->FaceBoundaryDraw());
    newObj->SetOwner(oldObj->GetOwner());

    const bool wasVisible = m_gfxScene.isObjectVisible(oldObj);
    const bool wasSelected = oldObj->GlobalSelOwner() && oldObj->GlobalSelOwner()->IsSelected();

    m_gfxScene.eraseObject(oldObj);
    m_gfxScene.addObject(newObj);
    if (auto driver = GraphicsObjectDriver::get(newObj))
        driver->applyDisplayMode(newObj, this->activeDisplayMode(driver));

    for (GraphicsEntity::Object& objEntry : entity->vecObject) {
        if (objEntry.ptr == oldObj) {
            objEntry.ptr = newObj;
            objEntry.trsfOriginal = m_gfxScene.objectTransformation(newObj);
            objEntry.bndBox = GraphicsUtils::AisObject_boundingBox(newObj);
            if (!MathUtils::fuzzyIsNull(m_explodingFactor))
                this->applyExplodingFactor(*entity, objEntry, m_explodingFactor);
            break;
        }
    }

    itMap->second = newObj;
    entity->mapGfxObjectTreeNode.erase(oldObj);
    entity->mapGfxObjectTreeNode.emplace(newObj, mappedNodeId);

    if (!wasVisible)
        m_gfxScene.setObjectVisible(newObj, false);

    if (wasSelected && newObj->GlobalSelOwner())
        m_gfxScene.setOwnerSelected(newObj->GlobalSelOwner(), true);

    return newObj;
}

void GuiDocument::setNodeTransparency(TreeNodeId nodeId, double transparency)
{
    if (!m_document)
        return;

    const double value = std::clamp(transparency, 0.0, 1.0);
    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    std::vector<TreeNodeId> targetNodes;
    std::unordered_set<TreeNodeId> seen;

    traverseTree(nodeId, docModelTree, [&](TreeNodeId id) {
        const TreeNodeId mappedId = this->resolveMappedGraphicsNodeId(id);
        if (mappedId != 0 && seen.insert(mappedId).second)
            targetNodes.push_back(mappedId);
    });

    if (targetNodes.empty()) {
        const TreeNodeId mappedId = this->resolveMappedGraphicsNodeId(nodeId);
        if (mappedId != 0)
            targetNodes.push_back(mappedId);
    }

    if (targetNodes.empty())
        return;

    for (TreeNodeId targetId : targetNodes) {
        GraphicsObjectPtr obj;
        if (value > 0.001)
            obj = this->materializeUniqueGraphicsObject(targetId);
        else
            obj = this->findMappedGraphicsObject(targetId);

        if (!obj)
            continue;

        const bool wasVisible = m_gfxScene.isObjectVisible(obj);
        if (value > 0.001) {
            m_gfxScene.setObjectTransparency(obj, value);
            if (auto coloredShape = OccHandle<AIS_ColoredShape>::DownCast(obj)) {
                if (auto xcafObj = OccHandle<XCAFPrs_AISObject>::DownCast(obj))
                    xcafObj->DispatchStyles(false);

                for (AIS_DataMapOfShapeDrawer::Iterator it(coloredShape->CustomAspectsMap()); it.More(); it.Next()) {
                    if (const OccHandle<AIS_ColoredDrawer>& drw = it.Value()) {
                        drw->SetOwnTransparency(value);
                        if (drw->HasOwnShadingAspect() || drw->SetupOwnShadingAspect(coloredShape->Attributes()))
                            drw->ShadingAspect()->SetTransparency(value);
                    }
                }
                coloredShape->SetToUpdate();
                m_gfxScene.recomputeObjectPresentation(obj);
            }
            m_mapNodeTransparency[targetId] = value;
        }
        else {
            m_gfxScene.unsetObjectTransparency(obj);
            if (auto coloredShape = OccHandle<AIS_ColoredShape>::DownCast(obj)) {
                for (AIS_DataMapOfShapeDrawer::Iterator it(coloredShape->CustomAspectsMap()); it.More(); it.Next()) {
                    if (const OccHandle<AIS_ColoredDrawer>& drw = it.Value()) {
                        drw->UnsetOwnTransparency();
                        if (drw->HasOwnShadingAspect())
                            drw->ShadingAspect()->SetTransparency(0.0);
                    }
                }
                coloredShape->SetToUpdate();
                m_gfxScene.recomputeObjectPresentation(obj);
            }
            m_mapNodeTransparency.erase(targetId);
        }

        if (!wasVisible)
            m_gfxScene.setObjectVisible(obj, false);
    }

    m_gfxScene.redraw();
}

double GuiDocument::nodeTransparency(TreeNodeId nodeId) const
{
    auto itDirect = m_mapNodeTransparency.find(nodeId);
    if (itDirect != m_mapNodeTransparency.cend())
        return itDirect->second;

    const TreeNodeId mappedId = this->resolveMappedGraphicsNodeId(nodeId);
    if (mappedId != 0) {
        auto itMapped = m_mapNodeTransparency.find(mappedId);
        if (itMapped != m_mapNodeTransparency.cend())
            return itMapped->second;
    }

    if (m_document) {
        double found = 0.0;
        traverseTree(nodeId, m_document->modelTree(), [&](TreeNodeId id) {
            if (found > 0.0)
                return;
            const TreeNodeId childMapped = this->resolveMappedGraphicsNodeId(id);
            if (childMapped != 0) {
                auto it = m_mapNodeTransparency.find(childMapped);
                if (it != m_mapNodeTransparency.cend())
                    found = it->second;
            }
        });
        if (found > 0.0)
            return found;
    }

    return 0.0;
}

void GuiDocument::setAutoPartColoring(bool on)
{
    if (on == m_isAutoPartColoringOn)
        return;

    auto fnApplyNodeTransparency = [&](TreeNodeId targetId, const GraphicsObjectPtr& obj) {
        auto itTransp = m_mapNodeTransparency.find(targetId);
        if (itTransp == m_mapNodeTransparency.cend() || itTransp->second <= 0.001)
            return;

        const double transp = itTransp->second;
        m_gfxScene.setObjectTransparency(obj, transp);
        if (auto coloredShape = OccHandle<AIS_ColoredShape>::DownCast(obj)) {
            for (AIS_DataMapOfShapeDrawer::Iterator it(coloredShape->CustomAspectsMap()); it.More(); it.Next()) {
                if (const OccHandle<AIS_ColoredDrawer>& drw = it.Value()) {
                    drw->SetOwnTransparency(transp);
                    if (drw->HasOwnShadingAspect() || drw->SetupOwnShadingAspect(coloredShape->Attributes()))
                        drw->ShadingAspect()->SetTransparency(transp);
                }
            }
        }
    };

    if (on) {
        m_mapAutoColorSnapshot.clear();
        std::vector<TreeNodeId> vecTargetIds;
        if (m_document) {
            traverseTree(m_document->modelTree(), [&](TreeNodeId id) {
                const GraphicsEntity* entity = this->findGraphicsEntity(m_document->modelTree().nodeRoot(id));
                if (entity && entity->mapTreeNodeGfxObject.find(id) != entity->mapTreeNodeGfxObject.cend())
                    vecTargetIds.push_back(id);
            });
        }

        for (TreeNodeId id : vecTargetIds)
            this->materializeUniqueGraphicsObject(id);

        for (size_t idx = 0; idx < vecTargetIds.size(); ++idx) {
            const TreeNodeId id = vecTargetIds[idx];
            GraphicsObjectPtr obj = this->findMappedGraphicsObject(id);
            if (!obj)
                continue;

            const bool wasVisible = m_gfxScene.isObjectVisible(obj);
            if (auto xcafObj = OccHandle<XCAFPrs_AISObject>::DownCast(obj))
                xcafObj->DispatchStyles(false);

            AutoColorSnapshot snap;
            if (auto coloredShape = OccHandle<AIS_ColoredShape>::DownCast(obj)) {
                snap.isColoredShape = true;
                snap.hasGlobalColor = coloredShape->HasColor();
                if (snap.hasGlobalColor)
                    coloredShape->Color(snap.globalColor);

                for (AIS_DataMapOfShapeDrawer::Iterator it(coloredShape->CustomAspectsMap()); it.More(); it.Next()) {
                    AutoColorCustomAspect aspect;
                    aspect.subShape = it.Key();
                    if (const OccHandle<AIS_ColoredDrawer>& drw = it.Value()) {
                        aspect.isHidden = drw->IsHidden();
                        aspect.hasOwnColor = drw->HasOwnColor();
                        if (aspect.hasOwnColor && drw->ShadingAspect())
                            aspect.color = drw->ShadingAspect()->Color();
                        aspect.hasOwnTransparency = drw->HasOwnTransparency();
                        if (aspect.hasOwnTransparency && drw->ShadingAspect())
                            aspect.transparency = drw->ShadingAspect()->Transparency();
                    }
                    snap.customAspects.push_back(std::move(aspect));
                }
            }
            else if (auto meshVisu = OccHandle<MeshVS_Mesh>::DownCast(obj)) {
                snap.isMesh = true;
                if (meshVisu->GetDrawer())
                    meshVisu->GetDrawer()->GetColor(MeshVS_DA_InteriorColor, snap.meshInteriorColor);
            }
            else {
                snap.hasGlobalColor = obj->HasColor();
                if (snap.hasGlobalColor)
                    obj->Color(snap.globalColor);
            }
            m_mapAutoColorSnapshot.emplace(id, std::move(snap));

            const double hue = std::fmod(static_cast<double>(idx) * 0.618033988749895, 1.0);
            const Quantity_Color partColor = Internal::hsvToOccColor(hue, 0.68, 0.85);
            if (auto coloredShape = OccHandle<AIS_ColoredShape>::DownCast(obj)) {
                coloredShape->SetColor(partColor);
                for (AIS_DataMapOfShapeDrawer::Iterator it(coloredShape->CustomAspectsMap()); it.More(); it.Next()) {
                    if (const OccHandle<AIS_ColoredDrawer>& drw = it.Value()) {
                        drw->SetOwnColor(partColor);
                        if (drw->HasOwnShadingAspect() || drw->SetupOwnShadingAspect(coloredShape->Attributes()))
                            drw->ShadingAspect()->SetColor(partColor);
                    }
                }
                fnApplyNodeTransparency(id, obj);
                coloredShape->SetToUpdate();
                m_gfxScene.recomputeObjectPresentation(obj);
            }
            else if (auto meshVisu = OccHandle<MeshVS_Mesh>::DownCast(obj)) {
                if (meshVisu->GetDrawer())
                    meshVisu->GetDrawer()->SetColor(MeshVS_DA_InteriorColor, partColor);
                fnApplyNodeTransparency(id, obj);
                m_gfxScene.recomputeObjectPresentation(obj);
            }
            else {
                obj->SetColor(partColor);
                fnApplyNodeTransparency(id, obj);
                m_gfxScene.recomputeObjectPresentation(obj);
            }

            if (!wasVisible)
                m_gfxScene.setObjectVisible(obj, false);
        }

        m_isAutoPartColoringOn = true;
    }
    else {
        for (const auto& [id, snap] : m_mapAutoColorSnapshot) {
            GraphicsObjectPtr obj = this->findMappedGraphicsObject(id);
            if (!obj)
                continue;

            const bool wasVisible = m_gfxScene.isObjectVisible(obj);
            if (snap.isColoredShape) {
                if (auto coloredShape = OccHandle<AIS_ColoredShape>::DownCast(obj)) {
                    if (snap.hasGlobalColor)
                        coloredShape->SetColor(snap.globalColor);
                    else
                        coloredShape->UnsetColor();

                    if (snap.customAspects.empty()) {
                        coloredShape->ClearCustomAspects();
                    }
                    else {
                        for (const AutoColorCustomAspect& aspect : snap.customAspects) {
                            const OccHandle<AIS_ColoredDrawer>& drw = coloredShape->CustomAspects(aspect.subShape);
                            if (drw) {
                                drw->SetHidden(aspect.isHidden);
                                if (aspect.hasOwnColor) {
                                    drw->SetOwnColor(aspect.color);
                                    if (drw->HasOwnShadingAspect() || drw->SetupOwnShadingAspect(coloredShape->Attributes()))
                                        drw->ShadingAspect()->SetColor(aspect.color);
                                }
                                else {
                                    drw->UnsetOwnColor();
                                }
                                if (aspect.hasOwnTransparency) {
                                    drw->SetOwnTransparency(aspect.transparency);
                                    if (drw->HasOwnShadingAspect() || drw->SetupOwnShadingAspect(coloredShape->Attributes()))
                                        drw->ShadingAspect()->SetTransparency(aspect.transparency);
                                }
                                else {
                                    drw->UnsetOwnTransparency();
                                }
                            }
                        }
                    }

                    fnApplyNodeTransparency(id, obj);
                    if (this->nodeTransparency(id) <= 0.001) {
                        m_gfxScene.unsetObjectTransparency(obj);
                        for (AIS_DataMapOfShapeDrawer::Iterator it(coloredShape->CustomAspectsMap()); it.More(); it.Next()) {
                            if (const OccHandle<AIS_ColoredDrawer>& drw = it.Value()) {
                                drw->UnsetOwnTransparency();
                                if (drw->HasOwnShadingAspect())
                                    drw->ShadingAspect()->SetTransparency(0.0);
                            }
                        }
                    }
                    coloredShape->SetToUpdate();
                    m_gfxScene.recomputeObjectPresentation(obj);
                }
            }
            else if (snap.isMesh) {
                if (auto meshVisu = OccHandle<MeshVS_Mesh>::DownCast(obj)) {
                    if (meshVisu->GetDrawer())
                        meshVisu->GetDrawer()->SetColor(MeshVS_DA_InteriorColor, snap.meshInteriorColor);
                    fnApplyNodeTransparency(id, obj);
                    if (this->nodeTransparency(id) <= 0.001)
                        m_gfxScene.unsetObjectTransparency(obj);
                    m_gfxScene.recomputeObjectPresentation(obj);
                }
            }
            else {
                if (snap.hasGlobalColor)
                    obj->SetColor(snap.globalColor);
                else
                    obj->UnsetColor();
                fnApplyNodeTransparency(id, obj);
                if (this->nodeTransparency(id) <= 0.001)
                    m_gfxScene.unsetObjectTransparency(obj);
                m_gfxScene.recomputeObjectPresentation(obj);
            }

            if (!wasVisible)
                m_gfxScene.setObjectVisible(obj, false);
        }

        m_mapAutoColorSnapshot.clear();
        m_isAutoPartColoringOn = false;
    }

    m_gfxScene.redraw();
    this->signalAutoPartColoringChanged.send(m_isAutoPartColoringOn);
}

void GuiDocument::setPbrShadingOn(bool on)
{
    if (m_v3dView.IsNull() || on == m_isPbrShadingOn)
        return;

#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
    const Graphic3d_TypeOfShadingModel shadingModel =
        on ? Graphic3d_TypeOfShadingModel_Pbr : Graphic3d_TypeOfShadingModel_Phong;
    m_v3dView->SetShadingModel(shadingModel);
#endif

    const OccHandle<V3d_Viewer>& viewer = m_gfxScene.v3dViewer();
    if (!viewer.IsNull()) {
        if (on) {
            if (m_pbrSavedLightIntensities.empty()) {
                for (const OccHandle<Graphic3d_CLight>& light : viewer->DefinedLights()) {
                    if (!light.IsNull() && light != m_pbrFillLight)
                        m_pbrSavedLightIntensities.emplace_back(light, light->Intensity());
                }
            }

            bool hasAmbient = false;
            bool hasDirectional = false;
            for (const OccHandle<Graphic3d_CLight>& light : viewer->DefinedLights()) {
                if (light.IsNull() || light == m_pbrFillLight)
                    continue;

                if (light->Type() == Graphic3d_TypeOfLightSource_Ambient) {
                    hasAmbient = true;
                    light->SetIntensity(1.2f);
                    light->SetEnabled(Standard_True);
                }
                else if (light->Type() == Graphic3d_TypeOfLightSource_Directional) {
                    hasDirectional = true;
                    light->SetIntensity(3.0f);
                    light->SetHeadlight(Standard_True);
                    light->SetEnabled(Standard_True);
                }
            }

            if (!hasAmbient) {
                auto ambLight = makeOccHandle<V3d_AmbientLight>(Quantity_NOC_WHITE);
                ambLight->SetIntensity(1.2f);
                viewer->AddLight(ambLight);
                viewer->SetLightOn(ambLight);
            }
            if (!hasDirectional) {
                auto headLight = makeOccHandle<V3d_DirectionalLight>(
                    gp_Dir(0.0, 0.0, -1.0), Quantity_NOC_WHITE, Standard_True
                );
                headLight->SetIntensity(3.0f);
                viewer->AddLight(headLight);
                viewer->SetLightOn(headLight);
            }

            if (m_pbrFillLight.IsNull()) {
                auto fillLight = makeOccHandle<V3d_DirectionalLight>(
                    gp_Dir(-0.45, 0.45, -0.77), Quantity_NOC_WHITE, Standard_True
                );
                fillLight->SetIntensity(1.4f);
                m_pbrFillLight = fillLight;
                viewer->AddLight(m_pbrFillLight);
            }
            m_pbrFillLight->SetEnabled(Standard_True);
            viewer->SetLightOn(m_pbrFillLight);
            viewer->UpdateLights();
            m_v3dView->UpdateLights();
        }
        else {
            for (const auto& [light, origIntensity] : m_pbrSavedLightIntensities) {
                if (!light.IsNull())
                    light->SetIntensity(origIntensity);
            }
            m_pbrSavedLightIntensities.clear();

            if (!m_pbrFillLight.IsNull()) {
                m_pbrFillLight->SetEnabled(Standard_False);
                viewer->SetLightOff(m_pbrFillLight);
            }
            viewer->UpdateLights();
            m_v3dView->UpdateLights();
        }
    }

    m_isPbrShadingOn = on;
    m_v3dView->Invalidate();
    m_gfxScene.redraw(m_v3dView);
    this->signalPbrShadingChanged.send(m_isPbrShadingOn);
}

void GuiDocument::setDynamicLodEnabled(bool on)
{
    if (m_dynamicLodEnabled == on)
        return;

    m_dynamicLodEnabled = on;
    if (!on && m_isDynamicLodActive)
        this->setDynamicLodActive(false);
}

void GuiDocument::setDynamicLodActive(bool active)
{
    if (m_v3dView.IsNull())
        return;

    if (active) {
        if (!m_dynamicLodEnabled || m_isDynamicLodActive)
            return;

        if (this->graphicsObjectCount() < m_dynamicLodObjectThreshold)
            return;

        Graphic3d_RenderingParams& params = m_v3dView->ChangeRenderingParams();
        m_lodSavedMsaaSamples = params.NbMsaaSamples;
        m_lodSavedAntialiasing = params.IsAntialiasingEnabled != Standard_False;
        m_lodSavedDepthPrepass = params.ToEnableDepthPrepass != Standard_False;
        m_lodSavedFrustumCulling = params.FrustumCullingState;

        params.NbMsaaSamples = 0;
        params.IsAntialiasingEnabled = Standard_False;
        params.ToEnableDepthPrepass = Standard_True;
        params.FrustumCullingState = Graphic3d_RenderingParams::FrustumCulling_On;
        m_isDynamicLodActive = true;
    }
    else {
        if (!m_isDynamicLodActive)
            return;

        Graphic3d_RenderingParams& params = m_v3dView->ChangeRenderingParams();
        params.NbMsaaSamples = m_lodSavedMsaaSamples;
        params.IsAntialiasingEnabled = m_lodSavedAntialiasing ? Standard_True : Standard_False;
        params.ToEnableDepthPrepass = m_lodSavedDepthPrepass ? Standard_True : Standard_False;
        params.FrustumCullingState = m_lodSavedFrustumCulling;
        m_isDynamicLodActive = false;

        m_v3dView->Invalidate();
        m_gfxScene.redraw(m_v3dView);
    }
}

size_t GuiDocument::graphicsObjectCount() const
{
    size_t count = 0;
    for (const GraphicsEntity& entity : m_vecGraphicsEntity)
        count += entity.vecObject.size();

    return count;
}

GuiDocument::CameraState GuiDocument::captureCameraState() const
{
    if (m_v3dView.IsNull() || m_v3dView->Camera().IsNull())
        return {};

    const OccHandle<Graphic3d_Camera>& cam = m_v3dView->Camera();
    CameraState state;
    state.isValid = true;
    state.eye = cam->Eye();
    state.center = cam->Center();
    state.up = cam->Up();
    state.scale = cam->Scale();
    state.fovy = cam->FOVy();
    state.projectionType = cam->ProjectionType();
    return state;
}

void GuiDocument::restoreCameraState(const CameraState& state)
{
    if (!state.isValid || m_v3dView.IsNull() || m_v3dView->Camera().IsNull())
        return;

    this->stopViewCameraAnimation();
    const OccHandle<Graphic3d_Camera>& cam = m_v3dView->Camera();
    cam->SetProjectionType(state.projectionType);
    cam->SetEyeAndCenter(state.eye, state.center);
    cam->SetUp(state.up);
    cam->OrthogonalizeUp();
    cam->SetFOVy(state.fovy);
    cam->SetScale(state.scale);
    m_v3dView->SetCamera(cam);
    m_v3dView->ZFitAll();
    m_gfxScene.redraw(m_v3dView);
}

GuiDocument::VisibilitySnapshot GuiDocument::captureVisibilitySnapshot() const
{
    VisibilitySnapshot snapshot;
    if (!m_document)
        return snapshot;

    const std::unordered_map<TreeNodeId, std::string> nodePaths = this->buildCanonicalNodePaths();
    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    traverseTree(docModelTree, [&](TreeNodeId id) {
        if (docModelTree.nodeIsLeaf(id)) {
            auto itPath = nodePaths.find(id);
            if (itPath != nodePaths.cend())
                snapshot.nodeVisibility.emplace(itPath->second, this->nodeVisibleState(id));
        }
    });

    snapshot.isIsolateActive = m_isIsolateActive;
    for (const auto& [id, state] : m_isolateSavedVisibility) {
        auto itPath = nodePaths.find(id);
        if (itPath != nodePaths.cend())
            snapshot.isolateSavedVisibility.emplace(itPath->second, state);
    }

    snapshot.isAutoPartColoringOn = m_isAutoPartColoringOn;
    for (const auto& [id, alpha] : m_mapNodeTransparency) {
        auto itPath = nodePaths.find(id);
        if (itPath != nodePaths.cend())
            snapshot.nodeTransparency.emplace(itPath->second, alpha);
    }

    return snapshot;
}

void GuiDocument::restoreVisibilitySnapshot(const VisibilitySnapshot& snapshot)
{
    if (!m_document)
        return;

    if (m_isAutoPartColoringOn)
        this->setAutoPartColoring(false);

    m_isolateSavedVisibility.clear();
    m_isIsolateActive = false;

    const std::unordered_map<TreeNodeId, std::string> nodePaths = this->buildCanonicalNodePaths();
    std::unordered_map<std::string, TreeNodeId> pathToNode;
    pathToNode.reserve(nodePaths.size());
    for (const auto& [id, path] : nodePaths)
        pathToNode.emplace(path, id);

    for (const auto& [path, state] : snapshot.nodeVisibility) {
        auto itNode = pathToNode.find(path);
        if (itNode != pathToNode.cend())
            this->setNodeVisible(itNode->second, state == CheckState::On);
    }

    if (snapshot.isIsolateActive) {
        m_isIsolateActive = true;
        for (const auto& [path, state] : snapshot.isolateSavedVisibility) {
            auto itNode = pathToNode.find(path);
            if (itNode != pathToNode.cend())
                m_isolateSavedVisibility.emplace(itNode->second, state);
        }
    }

    for (const auto& [path, alpha] : snapshot.nodeTransparency) {
        auto itNode = pathToNode.find(path);
        if (itNode != pathToNode.cend())
            this->setNodeTransparency(itNode->second, alpha);
    }

    if (snapshot.isAutoPartColoringOn)
        this->setAutoPartColoring(true);

    m_gfxScene.redraw();
}

void GuiDocument::setExplodingFactor(double t)
{
    m_explodingFactor = t;
    for (const GraphicsEntity& entity : m_vecGraphicsEntity)
        applyExplodingFactor(entity, t);

    m_gfxScene.redraw();
}

bool GuiDocument::isOriginTrihedronVisible() const
{
    return m_gfxScene.isObjectVisible(m_aisOriginTrihedron);
}

void GuiDocument::toggleOriginTrihedronVisibility()
{
    const bool visible = !this->isOriginTrihedronVisible();
    m_gfxScene.setObjectVisible(m_aisOriginTrihedron, visible);
    this->signalOriginTrihedronVisibilityToggled.send(visible);
}

bool GuiDocument::processAction(const GraphicsOwnerPtr& gfxOwner)
{
    if (!gfxOwner)
        return false;

#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
    auto viewCubeOwner = OccHandle<AIS_ViewCubeOwner>::DownCast(gfxOwner);
    if (viewCubeOwner) {
        this->setViewCameraOrientation(viewCubeOwner->MainOrientation(), ViewOrientationFlag_All);
        return true;
    }
#endif

    return false;
}

void GuiDocument::setViewCameraOrientation(V3d_TypeOfOrientation projection, ViewOrientationFlags flags)
{
    this->runViewCameraAnimation([=](OccHandle<V3d_View> view) {
        view->SetProj(projection);
        if (flags & ViewOrientationFlag_FindClosestUp) {
            const gp_Dir& upStart = m_cameraAnimation->cameraStart()->Up();
            view->Camera()->SetUp(Internal::findClosestUpDirection(view->Camera(), upStart));
        }

        if (flags & ViewOrientationFlag_FitAll) {
            GraphicsUtils::V3dView_fitAll(
                view, this->graphicsBoundingBox(OnlySelectedGraphics | OnlyVisibleGraphics)
            );
        }
    });
}

void GuiDocument::runViewCameraAnimation(const V3dViewCameraAnimation::ViewFunction& fnViewChange)
{
    m_cameraAnimation->configureCameraChange(fnViewChange);
    m_cameraAnimation->start();
}

void GuiDocument::stopViewCameraAnimation()
{
    m_cameraAnimation->stop();
}

void GuiDocument::setViewTrihedronMode(ViewTrihedronMode mode)
{
    if (mode == m_viewTrihedronMode)
        return;

    auto fnViewCubeSetVisible = [&](bool on) {
        m_gfxScene.setObjectVisible(m_aisViewCube, on);
    };

    switch (mode) {
    case ViewTrihedronMode::None: {
        m_v3dView->TriedronErase();
        fnViewCubeSetVisible(false);
        break;
    }
    case ViewTrihedronMode::V3dViewZBuffer: {
        this->v3dViewTrihedronDisplay(m_viewTrihedronCorner);
        fnViewCubeSetVisible(false);
        break;
    }
    case ViewTrihedronMode::AisViewCube: {
        if (m_aisViewCube.IsNull()) {
#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
            auto aisViewCube = new AIS_ViewCube;
            m_aisViewCube = aisViewCube;
            aisViewCube->SetBoxColor(Quantity_NOC_GRAY75);
            //aisViewCube->SetFixedAnimationLoop(false);
            aisViewCube->SetAxesLabels("", "", "");
            this->configureViewCubeSizes();
            m_gfxScene.addObject(aisViewCube);
            //aisViewCube->Attributes()->DatumAspect()->LineAspect(Prs3d_DP_XAxis)->SetColor(Quantity_NOC_RED2);
            const OccHandle<Prs3d_DatumAspect>& datumAspect = aisViewCube->Attributes()->DatumAspect();
            datumAspect->ShadingAspect(Prs3d_DP_XAxis)->SetColor(Quantity_NOC_RED2);
            datumAspect->ShadingAspect(Prs3d_DP_YAxis)->SetColor(Quantity_NOC_GREEN2);
            datumAspect->ShadingAspect(Prs3d_DP_ZAxis)->SetColor(Quantity_NOC_BLUE2);
#endif
        }

        m_v3dView->TriedronErase();
        fnViewCubeSetVisible(true);
        break;
    }
    } // endswitch

    m_viewTrihedronMode = mode;
    this->signalViewTrihedronModeChanged.send(mode);
}

void GuiDocument::setViewTrihedronCorner(Aspect_TypeOfTriedronPosition corner)
{
    if (corner == m_viewTrihedronCorner)
        return;

    switch (m_viewTrihedronMode) {
    case ViewTrihedronMode::None: {
        break; // Nothing to do
    }
    case ViewTrihedronMode::V3dViewZBuffer: {
        this->v3dViewTrihedronDisplay(corner);
        break;
    }
    case ViewTrihedronMode::AisViewCube: {
        if (m_aisViewCube)
            m_aisViewCube->TransformPersistence()->SetCorner2d(corner);

        break;
    }
    } // endswitch

    m_viewTrihedronCorner = corner;
    this->signalViewTrihedronCornerChanged.send(corner);
}

int GuiDocument::aisViewCubeBoundingSize() const
{
    if (!m_aisViewCube)
        return 0;

#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
    auto hnd = OccHandle<AIS_ViewCube>::DownCast(m_aisViewCube);
    auto size =
        2 * (hnd->Size()
             + hnd->BoxFacetExtension()
             + hnd->BoxEdgeGap()
             + hnd->BoxEdgeMinSize()
             + hnd->BoxCornerMinSize()
             + hnd->RoundRadius()
            )
        + hnd->AxesPadding()
        + hnd->FontHeight()
    ;
    return std::lround(size);
#else
    return 0;
#endif
}

bool GuiDocument::isAisViewCubeObject([[maybe_unused]] const GraphicsObjectPtr& gfxObject)
{
#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
    return !OccHandle<AIS_ViewCube>::DownCast(gfxObject).IsNull();
#else
    return false;
#endif
}

const GuiDocument::GradientBackground& GuiDocument::defaultGradientBackground()
{
    return Internal::defaultGradientBackground();
}

void GuiDocument::setDefaultGradientBackground(const GradientBackground& gradientBkgnd)
{
    Internal::defaultGradientBackground() = gradientBkgnd;
}

void GuiDocument::onDocumentEntityAdded(TreeNodeId entityTreeNodeId)
{
    this->mapEntity(entityTreeNodeId);
    BndUtils::add(&m_gfxBoundingBox, m_vecGraphicsEntity.back().bndBox);
    if (!m_skipFitAllOnEntityAdded)
        GraphicsUtils::V3dView_fitAll(m_v3dView, this->graphicsBoundingBox(OnlySelectedGraphics | OnlyVisibleGraphics));

    this->signalGraphicsBoundingBoxChanged.send(m_gfxBoundingBox);
}

void GuiDocument::onDocumentEntityAboutToBeDestroyed(TreeNodeId entityTreeNodeId)
{
    this->unmapEntity(entityTreeNodeId);
    // Recompute bounding box
    m_gfxBoundingBox.SetVoid();
    for (const GraphicsEntity& gfxEntity : m_vecGraphicsEntity)
        BndUtils::add(&m_gfxBoundingBox, gfxEntity.bndBox);

    this->signalGraphicsBoundingBoxChanged.send(m_gfxBoundingBox);
}

void GuiDocument::onGraphicsSelectionChanged()
{
    m_guiApp->connectApplicationItemSelectionChanged(false);
    auto _ = gsl::finally([=]{ m_guiApp->connectApplicationItemSelectionChanged(true); });

    ApplicationItemSelectionModel* appSelectionModel = m_guiApp->selectionModel();
    if (m_gfxScene.selectedCount() == 0) {
        appSelectionModel->clear();
        return;
    }

    std::vector<ApplicationItem> vecSelected;
    m_gfxScene.foreachSelectedOwner([&](const GraphicsOwnerPtr& gfxOwner) {
        auto gfxObject = GraphicsObjectPtr::DownCast(
            gfxOwner ? gfxOwner->Selectable() : OccHandle<SelectMgr_SelectableObject>()
        );
        const TreeNodeId nodeId = this->nodeFromGraphicsObject(gfxObject);
        if (nodeId != 0) {
            const ApplicationItem appItem({ m_document, nodeId });
            vecSelected.push_back(std::move(appItem));
        }
    });

    std::vector<ApplicationItem> vecRemoved;
    for (const ApplicationItem& appItem : appSelectionModel->selectedItems()) {
        if (appItem.document() != m_document)
            continue;

        auto it = std::find(vecSelected.cbegin(), vecSelected.cend(), appItem);
        if (it == vecSelected.cend())
            vecRemoved.push_back(appItem);
    }

    if (!vecSelected.empty())
        appSelectionModel->add(vecSelected);

    if (!vecRemoved.empty())
        appSelectionModel->remove(vecRemoved);
}

void GuiDocument::mapEntity(TreeNodeId entityTreeNodeId)
{
    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    GraphicsEntity gfxEntity;
    gfxEntity.treeNodeId = entityTreeNodeId;
    std::unordered_map<TDF_Label, GraphicsObjectPtr> mapLabelGfxProduct;

    traverseTree(entityTreeNodeId, docModelTree, [&](TreeNodeId id) {
        const TDF_Label nodeLabel = docModelTree.nodeData(id);
        if (docModelTree.nodeIsLeaf(id)) {
            GraphicsObjectPtr gfxProduct = CppUtils::findValue(nodeLabel, mapLabelGfxProduct);
            if (!gfxProduct) {
                gfxProduct = m_guiApp->createGraphicsObject(nodeLabel);
                if (!gfxProduct)
                    return;

                mapLabelGfxProduct.insert({ nodeLabel, gfxProduct });
            }

            if (!docModelTree.nodeIsRoot(id)) {
                const TreeNodeId parentNodeId = docModelTree.nodeParent(id);
                const TDF_Label parentNodeLabel = docModelTree.nodeData(parentNodeId);
                if (XCaf::isShapeReference(parentNodeLabel) && m_document->xcaf().hasShapeColor(parentNodeLabel)) {
                    // Parent node is a reference and it redefines color attribute, so the graphics
                    // can't be shared with the product
                    auto gfxObject = m_guiApp->createGraphicsObject(parentNodeLabel);
                    const TreeNodeId grandParentNodeId = docModelTree.nodeParent(parentNodeId);
                    const TopLoc_Location locGrandParentShape = XCaf::shapeAbsoluteLocation(docModelTree, grandParentNodeId);
                    gfxObject->SetLocalTransformation(locGrandParentShape);
                    gfxEntity.vecObject.emplace_back(gfxObject);
                }
                else {
                    auto gfxInstance = makeOccHandle<AIS_ConnectedInteractive>();
                    gfxInstance->Connect(gfxProduct, XCaf::shapeAbsoluteLocation(docModelTree, id));
                    gfxInstance->SetDisplayMode(gfxProduct->DisplayMode());
                    gfxInstance->Attributes()->SetFaceBoundaryDraw(gfxProduct->Attributes()->FaceBoundaryDraw());
                    gfxInstance->SetOwner(gfxProduct->GetOwner());
                    gfxEntity.vecObject.emplace_back(gfxInstance);
                }

                if (XCaf::isShapeReference(parentNodeLabel))
                    id = docModelTree.nodeParent(id);
            }
            else {
                gfxEntity.vecObject.emplace_back(gfxProduct);
            }

            const GraphicsEntity::Object& lastGfxObject = gfxEntity.vecObject.back();
            gfxEntity.mapTreeNodeGfxObject.insert({ id, lastGfxObject.ptr });
            gfxEntity.mapGfxObjectTreeNode.insert({ lastGfxObject.ptr, id });
        }
    });

    for (const GraphicsEntity::Object& object : gfxEntity.vecObject) {
        m_gfxScene.addObject(object.ptr);
        auto driver = GraphicsObjectDriver::get(object.ptr);
        if (driver)
            driver->applyDisplayMode(object.ptr, this->activeDisplayMode(driver));
    }

    for (GraphicsEntity::Object& object : gfxEntity.vecObject) {
        object.bndBox = GraphicsUtils::AisObject_boundingBox(object.ptr);
        object.trsfOriginal = m_gfxScene.objectTransformation(object.ptr);
        BndUtils::add(&gfxEntity.bndBox, object.bndBox);
    }

    if (!MathUtils::fuzzyIsNull(m_explodingFactor))
        this->applyExplodingFactor(gfxEntity, m_explodingFactor);

    m_gfxScene.redraw();

    traverseTree(entityTreeNodeId, docModelTree, [=](TreeNodeId id) {
        m_mapTreeNodeCheckState.insert({ id, CheckState::On });
    });

    m_vecGraphicsEntity.push_back(std::move(gfxEntity));
}

void GuiDocument::unmapEntity(TreeNodeId entityTreeNodeId)
{
    {   // Delete entity graphics
        const GraphicsEntity* ptrItem = this->findGraphicsEntity(entityTreeNodeId);
        if (!ptrItem)
            return;

        for (const GraphicsEntity::Object& object : ptrItem->vecObject)
            m_gfxScene.eraseObject(object.ptr);

        const auto indexItem = ptrItem - &m_vecGraphicsEntity.front();
        m_vecGraphicsEntity.erase(m_vecGraphicsEntity.begin() + indexItem);
        m_gfxScene.redraw();
    }

    traverseTree(entityTreeNodeId, m_document->modelTree(), [=](TreeNodeId id) {
        m_mapTreeNodeCheckState.erase(id);
        m_isolateSavedVisibility.erase(id);
        m_mapNodeTransparency.erase(id);
        m_mapAutoColorSnapshot.erase(id);
    });

    if (m_vecGraphicsEntity.empty()) {
        m_isIsolateActive = false;
        if (m_isAutoPartColoringOn) {
            m_isAutoPartColoringOn = false;
            this->signalAutoPartColoringChanged.send(false);
        }
    }
}

const GuiDocument::GraphicsEntity* GuiDocument::findGraphicsEntity(TreeNodeId entityTreeNodeId) const
{
    auto itFound = std::find_if(
        m_vecGraphicsEntity.cbegin(),
        m_vecGraphicsEntity.cend(),
        [=](const GraphicsEntity& item) { return item.treeNodeId == entityTreeNodeId; }
    );
    return itFound != m_vecGraphicsEntity.cend() ? &(*itFound) : nullptr;
}

GuiDocument::GraphicsEntity* GuiDocument::findGraphicsEntity(TreeNodeId entityTreeNodeId)
{
    auto itFound = std::find_if(
        m_vecGraphicsEntity.begin(),
        m_vecGraphicsEntity.end(),
        [=](const GraphicsEntity& item) { return item.treeNodeId == entityTreeNodeId; }
    );
    return itFound != m_vecGraphicsEntity.end() ? &(*itFound) : nullptr;
}

TreeNodeId GuiDocument::resolveMappedGraphicsNodeId(TreeNodeId nodeId) const
{
    if (!m_document || nodeId == 0)
        return 0;

    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    const GraphicsEntity* entity = this->findGraphicsEntity(docModelTree.nodeRoot(nodeId));
    if (!entity)
        return 0;

    if (entity->mapTreeNodeGfxObject.find(nodeId) != entity->mapTreeNodeGfxObject.cend())
        return nodeId;

    if (docModelTree.nodeIsLeaf(nodeId) && !docModelTree.nodeIsRoot(nodeId)) {
        const TreeNodeId parentId = docModelTree.nodeParent(nodeId);
        if (XCaf::isShapeReference(docModelTree.nodeData(parentId))
            && entity->mapTreeNodeGfxObject.find(parentId) != entity->mapTreeNodeGfxObject.cend())
        {
            return parentId;
        }
    }

    return 0;
}

GraphicsObjectPtr GuiDocument::findMappedGraphicsObject(TreeNodeId mappedNodeId) const
{
    if (!m_document || mappedNodeId == 0)
        return {};

    const GraphicsEntity* entity = this->findGraphicsEntity(m_document->modelTree().nodeRoot(mappedNodeId));
    if (!entity)
        return {};

    return CppUtils::findValue(mappedNodeId, entity->mapTreeNodeGfxObject);
}

std::unordered_map<TreeNodeId, std::string> GuiDocument::buildCanonicalNodePaths() const
{
    std::unordered_map<TreeNodeId, std::string> result;
    if (!m_document)
        return result;

    const Tree<TDF_Label>& docModelTree = m_document->modelTree();
    auto fnVisit = [&](auto& self, TreeNodeId id, const std::string& parentPath, std::unordered_map<std::string, int>& siblingCounts) -> void {
        std::string name = to_stdString(CafUtils::labelAttrStdName(docModelTree.nodeData(id)));
        if (name.empty() && XCaf::isShapeReference(docModelTree.nodeData(id)))
            name = to_stdString(CafUtils::labelAttrStdName(XCaf::shapeReferred(docModelTree.nodeData(id))));
        if (name.empty())
            name = "Node";

        std::replace(name.begin(), name.end(), '/', '_');
        const int occIdx = siblingCounts[name]++;
        const std::string segment = name + "[" + std::to_string(occIdx) + "]";
        const std::string fullPath = parentPath.empty() ? segment : (parentPath + "/" + segment);
        result.emplace(id, fullPath);

        std::unordered_map<std::string, int> childCounts;
        visitDirectChildren(id, docModelTree, [&](TreeNodeId childId) {
            self(self, childId, fullPath, childCounts);
        });
    };

    std::unordered_map<std::string, int> rootCounts;
    for (TreeNodeId rootId : docModelTree.roots())
        fnVisit(fnVisit, rootId, {}, rootCounts);

    return result;
}

void GuiDocument::applyExplodingFactor(const GraphicsEntity& entity, double t)
{
    for (const GraphicsEntity::Object& object : entity.vecObject)
        this->applyExplodingFactor(entity, object, t);
}

void GuiDocument::applyExplodingFactor(const GraphicsEntity& entity, const GraphicsEntity::Object& object, double t)
{
    const gp_Pnt entityCenter = BndBoxCoords::get(entity.bndBox).center();
    const gp_Vec vecDirection(entityCenter, BndBoxCoords::get(object.bndBox).center());
    gp_Trsf trsfMove;
    trsfMove.SetTranslation(2 * t * vecDirection);
    m_gfxScene.setObjectTransformation(object.ptr, trsfMove * object.trsfOriginal);
}

void GuiDocument::v3dViewTrihedronDisplay(Aspect_TypeOfTriedronPosition corner)
{
    const double scale = 0.075 * m_devicePixelRatio;
    m_v3dView->TriedronDisplay(corner, Quantity_NOC_GRAY50, scale, V3d_ZBUFFER);
}

void GuiDocument::configureViewCubeSizes()
{
    const int viewCubePxSize = 64;
    const int viewCubePxFontHeight = 12;
    const int viewCubePxOffsetXY = 90;

#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 4, 0)
    auto viewCube = OccHandle<AIS_ViewCube>::DownCast(m_aisViewCube);
    if (viewCube) {
        viewCube->SetSize(viewCubePxSize * m_devicePixelRatio, true/*adaptOtherParams*/);
        viewCube->SetFontHeight(viewCubePxFontHeight * m_devicePixelRatio);
        const int offsetXY = std::lround(viewCubePxOffsetXY * m_devicePixelRatio);
        viewCube->SetTransformPersistence(
            new Graphic3d_TransformPers(
                Graphic3d_TMF_TriedronPers,
                m_viewTrihedronCorner,
                Graphic3d_Vec2i{offsetXY, offsetXY}
            )
        );
    }
#endif
}

} // namespace Mayo
