/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "commands_display.h"

#include "../base/application.h"
#include "../base/cpp_utils.h"
#include "../graphics/graphics_mesh_object_driver.h"
#include "../graphics/graphics_shape_object_driver.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../gui/v3d_view_controller.h"
#include "../qtcommon/qstring_conv.h"
#include "app_module.h"
#include "theme.h"
#include "widget_gui_document.h"
#include "widget_main_control.h"

#include <V3d_View.hxx>
#include <QtCore/QSignalBlocker>
#include <QActionGroup> // WARNING Qt5 <QtWidgets/...> / Qt6 <QtGui/...>
#include <QtWidgets/QMenu>

namespace Mayo {

BaseCommandDisplay::BaseCommandDisplay(IAppContext* context)
    : Command(context)
{
}

bool BaseCommandDisplay::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents
        ;
}

CommandChangeProjection::CommandChangeProjection(IAppContext* context)
    : BaseCommandDisplay(context)
{
    m_actionOrtho = new QAction(Command::tr("Orthographic"), this);
    m_actionPersp = new QAction(Command::tr("Perspective"), this);
    m_actionOrtho->setCheckable(true);
    m_actionPersp->setCheckable(true);

    auto menu = new QMenu(this->widgetMain());
    menu->addAction(m_actionOrtho);
    menu->addAction(m_actionPersp);

    auto group = new QActionGroup(menu);
    group->setExclusive(true);
    group->addAction(m_actionOrtho);
    group->addAction(m_actionPersp);

    auto menuAction = this->createAction();
    menuAction->setText(Command::tr("Projection"));
    menuAction->setMenu(menu);

    QObject::connect(group, &QActionGroup::triggered, this, [this](const QAction* action) {
        GuiDocument* guiDoc = this->currentGuiDocument();
        if (guiDoc) {
            guiDoc->v3dView()->Camera()->SetProjectionType(
                action == m_actionOrtho ?
                    Graphic3d_Camera::Projection_Orthographic :
                    Graphic3d_Camera::Projection_Perspective
            );
            guiDoc->graphicsView().redraw();
        }
    });

    QObject::connect(
        context, &IAppContext::currentDocumentChanged,
        this, &CommandChangeProjection::onCurrentDocumentChanged
    );
}

void CommandChangeProjection::execute()
{
    // Intentionally left empty because this command is UI-driven
    // execute() is unused but required by the Command interface
}

void CommandChangeProjection::onCurrentDocumentChanged()
{
    const GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    // Sync menu with current projection type
    const auto viewProjType = guiDoc->v3dView()->Camera()->ProjectionType();
    Q_ASSERT(
        viewProjType == Graphic3d_Camera::Projection_Perspective
        || viewProjType == Graphic3d_Camera::Projection_Orthographic
    );
    QAction* actionProj = viewProjType == Graphic3d_Camera::Projection_Perspective ? m_actionPersp : m_actionOrtho;
    [[maybe_unused]] QSignalBlocker sigBlk(this->action());
    actionProj->setChecked(true);
}

CommandChangeDisplayMode::CommandChangeDisplayMode(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Mode"));
}

CommandChangeDisplayMode::CommandChangeDisplayMode(IAppContext* context, const QMenu* containerMenu)
    : CommandChangeDisplayMode(context)
{
    QObject::connect(
        containerMenu, &QMenu::aboutToShow,
        this, &CommandChangeDisplayMode::recreateMenuDisplayMode
    );
}

void CommandChangeDisplayMode::execute()
{
    // Intentionally left empty because this command is UI-driven
    // execute() is unused but required by the Command interface
}

namespace {

void applyDisplayModes(GuiDocument* guiDoc, int shapeMode, int meshMode)
{
    if (!guiDoc || !guiDoc->guiApplication())
        return;

    const auto spanDrivers = guiDoc->guiApplication()->graphicsObjectDrivers();
    for (const GraphicsObjectDriverPtr& driver : spanDrivers) {
        if (!GraphicsShapeObjectDriverPtr::DownCast(driver).IsNull())
            guiDoc->setActiveDisplayMode(driver, shapeMode);
        else if (!GraphicsMeshObjectDriverPtr::DownCast(driver).IsNull())
            guiDoc->setActiveDisplayMode(driver, meshMode);
    }

    guiDoc->graphicsView().redraw();
}

WidgetGuiDocument* findCurrentWidgetGuiDocument(const IAppContext* context)
{
    if (!context)
        return nullptr;

    auto* pageDocs = qobject_cast<WidgetMainControl*>(context->widgetPage(IAppContext::Page::Documents));
    return pageDocs ? pageDocs->currentWidgetGuiDocument() : nullptr;
}

} // namespace

void CommandChangeDisplayMode::applyShadedWithFaceBoundary(GuiDocument* guiDoc)
{
    applyDisplayModes(
        guiDoc,
        GraphicsShapeObjectDriver::DisplayMode_ShadedWithFaceBoundary,
        GraphicsMeshObjectDriver::DisplayMode_Shaded
    );
}

void CommandChangeDisplayMode::applyWireframe(GuiDocument* guiDoc)
{
    applyDisplayModes(
        guiDoc,
        GraphicsShapeObjectDriver::DisplayMode_Wireframe,
        GraphicsMeshObjectDriver::DisplayMode_Wireframe
    );
}

void CommandChangeDisplayMode::recreateMenuDisplayMode()
{
    QMenu* menu = this->action()->menu();
    if (!menu) {
        menu = new QMenu(this->widgetMain());
        this->action()->setMenu(menu);
    }

    menu->clear();

    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    const auto spanDrivers = this->guiApp()->graphicsObjectDrivers();
    for (const GraphicsObjectDriverPtr& driver : spanDrivers) {
        if (driver->displayModes().empty())
            continue; // Skip

        if (driver != spanDrivers.front())
            menu->addSeparator();

        const std::string driverTypeName = driver->DynamicType()->Name();
        const std::string trDriverTypeName{GraphicsObjectDriverI18N::textIdTr(driverTypeName)};

        auto group = new QActionGroup(menu);
        group->setExclusive(true);
        for (const Enumeration::Item& displayMode : driver->displayModes().items()) {
            const QString actionText =
                Command::tr("[%1] %2")
                    .arg(to_QString(trDriverTypeName))
                    .arg(to_QString(displayMode.name.tr()))
                ;
            auto action = new QAction(actionText, menu);
            action->setCheckable(true);
            action->setData(displayMode.value);
            menu->addAction(action);
            group->addAction(action);
            if (displayMode.value == guiDoc->activeDisplayMode(driver))
                action->setChecked(true);
        }

        QObject::connect(group, &QActionGroup::triggered, this, [=](const QAction* action) {
            guiDoc->setActiveDisplayMode(driver, action->data().toInt());
            guiDoc->graphicsView().redraw();
        });
    }
}

CommandToggleOriginTrihedron::CommandToggleOriginTrihedron(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Show Origin Trihedron"));
    action->setToolTip(Command::tr("Show/Hide Origin Trihedron"));
    action->setCheckable(true);
    action->setChecked(false);

    QObject::connect(
        context, &IAppContext::currentDocumentChanged,
        this, &CommandToggleOriginTrihedron::onCurrentDocumentChanged
    );
    if (context && context->guiApp()) {
        m_connOriginTrihedronToggled = context->guiApp()->signalGuiDocumentOriginTrihedronVisibilityToggled.connectSlot(
            [=](const GuiDocument* guiDoc, bool on) {
                if (guiDoc && guiDoc->documentIdentifier() == context->currentDocument())
                    action->setChecked(on);
            }
        );
    }
}

CommandToggleOriginTrihedron::~CommandToggleOriginTrihedron()
{
    m_connOriginTrihedronToggled.disconnect();
}

void CommandToggleOriginTrihedron::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (guiDoc) {
        guiDoc->toggleOriginTrihedronVisibility();
        guiDoc->graphicsScene()->redraw();
    }
}

void CommandToggleOriginTrihedron::onCurrentDocumentChanged()
{
    const GuiDocument* guiDoc = this->currentGuiDocument();
    if (guiDoc) {
        // Sync action with current visibility status of origin trihedron
        [[maybe_unused]] QSignalBlocker sigBlk(this->action());
        this->action()->setChecked(guiDoc->isOriginTrihedronVisible());
    }
    else {
        this->action()->setChecked(false);
    }
}

CommandTogglePerformanceStats::CommandTogglePerformanceStats(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Show Performance Stats"));
    action->setToolTip(Command::tr("Show/Hide rendering performance statistics"));
    action->setCheckable(true);
    action->setChecked(false);

    QObject::connect(
        context, &IAppContext::currentDocumentChanged,
        this, &CommandTogglePerformanceStats::onCurrentDocumentChanged
    );
}

void CommandTogglePerformanceStats::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (guiDoc) {
        Cpp::toggle(guiDoc->graphicsView()->ChangeRenderingParams().ToShowStats);
        guiDoc->graphicsView().redraw();
    }
}

void CommandTogglePerformanceStats::onCurrentDocumentChanged()
{
    const GuiDocument* guiDoc = this->currentGuiDocument();
    if (guiDoc) {
        // Sync action with current visibility status of rendering performance stats
        [[maybe_unused]] QSignalBlocker sigBlk(this->action());
        this->action()->setChecked(guiDoc->v3dView()->RenderingParams().ToShowStats);
    }
    else {
        this->action()->setChecked(false);
    }
}

CommandZoomInCurrentDocument::CommandZoomInCurrentDocument(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Zoom In"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::ZoomIn));
    action->setShortcut(QKeySequence::StandardKey::ZoomIn);
}

void CommandZoomInCurrentDocument::execute()
{
    auto ctrl = this->context()->v3dViewController(this->currentGuiDocument());
    if (ctrl)
        ctrl->zoomIn();
}

CommandZoomOutCurrentDocument::CommandZoomOutCurrentDocument(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Zoom Out"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::ZoomOut));
    action->setShortcut(QKeySequence::StandardKey::ZoomOut);
}

void CommandZoomOutCurrentDocument::execute()
{
    auto ctrl = this->context()->v3dViewController(this->currentGuiDocument());
    if (ctrl)
        ctrl->zoomOut();
}

CommandTurnViewCounterClockWise::CommandTurnViewCounterClockWise(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Turn Counter Clockwise"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::TurnCounterClockwise));
    action->setShortcut(Qt::CTRL | Qt::Key_Left);
}

void CommandTurnViewCounterClockWise::execute()
{
    const QuantityAngle increment = AppModule::get()->properties()->turnViewAngleIncrement.quantity();
    auto ctrl = this->context()->v3dViewController(this->currentGuiDocument());
    if (ctrl)
        ctrl->turn(V3d_Z, -increment);
}

CommandTurnViewClockWise::CommandTurnViewClockWise(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Turn Clockwise"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::TurnClockwise));
    action->setShortcut(Qt::CTRL | Qt::Key_Right);
}

void CommandTurnViewClockWise::execute()
{
    const QuantityAngle increment = AppModule::get()->properties()->turnViewAngleIncrement.quantity();
    auto ctrl = this->context()->v3dViewController(this->currentGuiDocument());
    if (ctrl)
        ctrl->turn(V3d_Z, increment);
}

CommandDisplayShadedWithFaceBoundary::CommandDisplayShadedWithFaceBoundary(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Shaded with face boundaries"));
    action->setToolTip(Command::tr("Switch display mode to shaded with face boundaries"));
}

void CommandDisplayShadedWithFaceBoundary::execute()
{
    CommandChangeDisplayMode::applyShadedWithFaceBoundary(this->currentGuiDocument());
}

CommandDisplayWireframe::CommandDisplayWireframe(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Wireframe"));
    action->setToolTip(Command::tr("Switch display mode to wireframe"));
}

void CommandDisplayWireframe::execute()
{
    CommandChangeDisplayMode::applyWireframe(this->currentGuiDocument());
}

CommandNormalTo::CommandNormalTo(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Normal to"));
    action->setToolTip(Command::tr("Align view normal to selected face or nearest standard view"));
}

void CommandNormalTo::execute()
{
    if (WidgetGuiDocument* widgetDoc = findCurrentWidgetGuiDocument(this->context()))
        widgetDoc->normalTo();
}

CommandToggleMeasure::CommandToggleMeasure(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Toggle measure"));
    action->setToolTip(Command::tr("Show/hide measure panel"));
}

void CommandToggleMeasure::execute()
{
    if (WidgetGuiDocument* widgetDoc = findCurrentWidgetGuiDocument(this->context()))
        widgetDoc->toggleMeasure();
}

CommandToggleSelectionVisibility::CommandToggleSelectionVisibility(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Show/hide selection"));
    action->setToolTip(Command::tr("Toggle visibility of selected items"));
}

void CommandToggleSelectionVisibility::execute()
{
    if (WidgetGuiDocument* widgetDoc = findCurrentWidgetGuiDocument(this->context()))
        widgetDoc->toggleSelectionVisibility();
}

CommandStandardView::CommandStandardView(
    IAppContext* context,
    V3d_TypeOfOrientation orientation,
    Theme::Icon icon,
    const QString& text,
    const QKeySequence& shortcut
)
    : BaseCommandDisplay(context),
      m_orientation(orientation)
{
    auto action = this->createAction();
    action->setText(text);
    action->setToolTip(Command::tr("Switch to %1 view (%2)").arg(text, shortcut.toString(QKeySequence::NativeText)));
    action->setIcon(mayoTheme()->icon(icon));
    action->setShortcut(shortcut);
}

void CommandStandardView::execute()
{
    if (GuiDocument* guiDoc = this->currentGuiDocument())
        guiDoc->setViewCameraOrientation(m_orientation, GuiDocument::ViewOrientationFlag_FitAll);
}

CommandViewFront::CommandViewFront(IAppContext* context)
    : CommandStandardView(context, V3d_Yneg, Theme::Icon::View3dFront, Command::tr("Front"), QKeySequence(Qt::CTRL | Qt::Key_1))
{}

CommandViewBack::CommandViewBack(IAppContext* context)
    : CommandStandardView(context, V3d_Ypos, Theme::Icon::View3dBack, Command::tr("Back"), QKeySequence(Qt::CTRL | Qt::Key_2))
{}

CommandViewLeft::CommandViewLeft(IAppContext* context)
    : CommandStandardView(context, V3d_Xneg, Theme::Icon::View3dLeft, Command::tr("Left"), QKeySequence(Qt::CTRL | Qt::Key_3))
{}

CommandViewRight::CommandViewRight(IAppContext* context)
    : CommandStandardView(context, V3d_Xpos, Theme::Icon::View3dRight, Command::tr("Right"), QKeySequence(Qt::CTRL | Qt::Key_4))
{}

CommandViewTop::CommandViewTop(IAppContext* context)
    : CommandStandardView(context, V3d_Zpos, Theme::Icon::View3dTop, Command::tr("Top"), QKeySequence(Qt::CTRL | Qt::Key_5))
{}

CommandViewBottom::CommandViewBottom(IAppContext* context)
    : CommandStandardView(context, V3d_Zneg, Theme::Icon::View3dBottom, Command::tr("Bottom"), QKeySequence(Qt::CTRL | Qt::Key_6))
{}

CommandViewIsometric::CommandViewIsometric(IAppContext* context)
    : CommandStandardView(context, V3d_XposYnegZpos, Theme::Icon::View3dIso, Command::tr("Isometric"), QKeySequence(Qt::CTRL | Qt::Key_7))
{}

CommandShowAllHidden::CommandShowAllHidden(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Show All Hidden"));
    action->setToolTip(Command::tr("Show all hidden parts and exit isolation (Shift+H)"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::VisibilityShowAll));
}

void CommandShowAllHidden::execute()
{
    if (GuiDocument* guiDoc = this->currentGuiDocument())
        guiDoc->showAllNodes();
}

CommandToggleSection::CommandToggleSection(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Toggle Section View"));
    action->setToolTip(Command::tr("Show/hide section planes (S)"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::ClipPlane));
}

void CommandToggleSection::execute()
{
    if (WidgetGuiDocument* widgetDoc = findCurrentWidgetGuiDocument(this->context()))
        widgetDoc->toggleSection();
}

CommandToggleAutoPartColoring::CommandToggleAutoPartColoring(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Auto Color Parts"));
    action->setToolTip(Command::tr("Toggle temporary automatic per-part coloring"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::AutoColor));
    action->setCheckable(true);
    action->setChecked(false);

    if (context) {
        QObject::connect(
            context, &IAppContext::currentDocumentChanged,
            this, &CommandToggleAutoPartColoring::onCurrentDocumentChanged
        );
        if (context->guiApp()) {
            for (GuiDocument* guiDoc : context->guiApp()->guiDocuments())
                this->connectGuiDocument(guiDoc);

            m_vecSignalConn.push_back(
                context->guiApp()->signalGuiDocumentAdded.connectSlot([this](GuiDocument* guiDoc) {
                    this->connectGuiDocument(guiDoc);
                })
            );
            m_vecSignalConn.push_back(
                context->guiApp()->signalGuiDocumentErased.connectSlot([this](GuiDocument* guiDoc) {
                    auto it = m_mapGuiDocConn.find(guiDoc);
                    if (it != m_mapGuiDocConn.end()) {
                        it->second.disconnect();
                        m_mapGuiDocConn.erase(it);
                    }
                })
            );
        }
    }

    this->onCurrentDocumentChanged();
}

CommandToggleAutoPartColoring::~CommandToggleAutoPartColoring()
{
    for (SignalConnectionHandle& conn : m_vecSignalConn)
        conn.disconnect();
    m_vecSignalConn.clear();

    for (auto& [guiDoc, conn] : m_mapGuiDocConn)
        conn.disconnect();
    m_mapGuiDocConn.clear();
}

void CommandToggleAutoPartColoring::connectGuiDocument(GuiDocument* guiDoc)
{
    if (!guiDoc || m_mapGuiDocConn.find(guiDoc) != m_mapGuiDocConn.cend())
        return;

    SignalConnectionHandle conn = guiDoc->signalAutoPartColoringChanged.connectSlot([this, guiDoc](bool on) {
        IAppContext* ctx = this->context();
        QAction* act = this->action();
        if (ctx && act && guiDoc == this->currentGuiDocument() && guiDoc->documentIdentifier() == ctx->currentDocument()) {
            [[maybe_unused]] QSignalBlocker sigBlk(act);
            act->setChecked(on);
        }
    });
    m_mapGuiDocConn.emplace(guiDoc, std::move(conn));
}

void CommandToggleAutoPartColoring::execute()
{
    if (GuiDocument* guiDoc = this->currentGuiDocument())
        guiDoc->setAutoPartColoring(!guiDoc->isAutoPartColoringOn());
}

void CommandToggleAutoPartColoring::onCurrentDocumentChanged()
{
    QAction* act = this->action();
    if (!act)
        return;

    const GuiDocument* guiDoc = this->currentGuiDocument();
    [[maybe_unused]] QSignalBlocker sigBlk(act);
    act->setChecked(guiDoc && guiDoc->isAutoPartColoringOn());
}

CommandTogglePbrShading::CommandTogglePbrShading(IAppContext* context)
    : BaseCommandDisplay(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("PBR Metallic Shading"));
    action->setToolTip(Command::tr("Toggle physically-based metallic shading (RealView style)"));
    action->setCheckable(true);
    action->setChecked(false);

    if (context) {
        QObject::connect(
            context, &IAppContext::currentDocumentChanged,
            this, &CommandTogglePbrShading::onCurrentDocumentChanged
        );
        if (context->guiApp()) {
            for (GuiDocument* guiDoc : context->guiApp()->guiDocuments())
                this->connectGuiDocument(guiDoc);

            m_vecSignalConn.push_back(
                context->guiApp()->signalGuiDocumentAdded.connectSlot([this](GuiDocument* guiDoc) {
                    this->connectGuiDocument(guiDoc);
                })
            );
            m_vecSignalConn.push_back(
                context->guiApp()->signalGuiDocumentErased.connectSlot([this](GuiDocument* guiDoc) {
                    auto it = m_mapGuiDocConn.find(guiDoc);
                    if (it != m_mapGuiDocConn.end()) {
                        it->second.disconnect();
                        m_mapGuiDocConn.erase(it);
                    }
                })
            );
        }
    }

    this->onCurrentDocumentChanged();
}

CommandTogglePbrShading::~CommandTogglePbrShading()
{
    for (SignalConnectionHandle& conn : m_vecSignalConn)
        conn.disconnect();
    m_vecSignalConn.clear();

    for (auto& [guiDoc, conn] : m_mapGuiDocConn)
        conn.disconnect();
    m_mapGuiDocConn.clear();
}

void CommandTogglePbrShading::connectGuiDocument(GuiDocument* guiDoc)
{
    if (!guiDoc || m_mapGuiDocConn.find(guiDoc) != m_mapGuiDocConn.cend())
        return;

    SignalConnectionHandle conn = guiDoc->signalPbrShadingChanged.connectSlot([this, guiDoc](bool on) {
        IAppContext* ctx = this->context();
        QAction* act = this->action();
        if (ctx && act && guiDoc == this->currentGuiDocument() && guiDoc->documentIdentifier() == ctx->currentDocument()) {
            [[maybe_unused]] QSignalBlocker sigBlk(act);
            act->setChecked(on);
        }
    });
    m_mapGuiDocConn.emplace(guiDoc, std::move(conn));
}

void CommandTogglePbrShading::execute()
{
    if (GuiDocument* guiDoc = this->currentGuiDocument())
        guiDoc->setPbrShadingOn(!guiDoc->isPbrShadingOn());
}

void CommandTogglePbrShading::onCurrentDocumentChanged()
{
    QAction* act = this->action();
    if (!act)
        return;

    const GuiDocument* guiDoc = this->currentGuiDocument();
    [[maybe_unused]] QSignalBlocker sigBlk(act);
    act->setChecked(guiDoc && guiDoc->isPbrShadingOn());
}

CommandToggleFastPreview::CommandToggleFastPreview(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Fast Preview Meshing"));
    action->setToolTip(Command::tr("Use coarse tessellation for faster loading of large assemblies"));
    action->setCheckable(true);

    m_connSettingsChanged = AppModule::get()->settings()->signalChanged.connectSlot([this](const Property* prop) {
        if (prop == &AppModule::get()->properties()->meshingQuality)
            this->syncCheckedState();
    });
    this->syncCheckedState();
}

CommandToggleFastPreview::~CommandToggleFastPreview()
{
    m_connSettingsChanged.disconnect();
}

void CommandToggleFastPreview::execute()
{
    using BRepMeshQuality = AppModuleProperties::BRepMeshQuality;
    auto* props = AppModule::get()->properties();
    const bool isFast = (props->meshingQuality == BRepMeshQuality::VeryCoarse);
    props->meshingQuality.setValue(isFast ? BRepMeshQuality::Normal : BRepMeshQuality::VeryCoarse);
    AppModule::get()->emitInfo(to_stdString(
        isFast
            ? Command::tr("Meshing quality set to Normal (applies to newly opened models)")
            : Command::tr("Meshing quality set to Fast Preview (applies to newly opened models)")
    ));
}

void CommandToggleFastPreview::syncCheckedState()
{
    if (QAction* act = this->action()) {
        [[maybe_unused]] QSignalBlocker sigBlk(act);
        act->setChecked(AppModule::get()->properties()->meshingQuality == AppModuleProperties::BRepMeshQuality::VeryCoarse);
    }
}

} // namespace Mayo
