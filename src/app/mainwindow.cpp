/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../qtcommon/qstring_conv.h"
#include "../qtcommon/qtcore_utils.h"
#include "app_context.h"
#include "app_module.h"
#include "app_ui_state.h"
#include "commands_file.h"
#include "commands_display.h"
#include "commands_tools.h"
#include "commands_window.h"
#include "commands_help.h"
#include "dialog_task_manager.h"
#include "qtgui_utils.h"
#include "qtwidgets_utils.h"
#include "shortcut_guard.h"
#include "theme.h"
#include "widget_gui_document.h"
#include "widget_main_control.h"
#include "widget_main_home.h"
#include "widget_message_indicator.h"

#ifdef Q_OS_WIN
#  include "win_taskbar_global_progress.h"
#endif

#include <QtDebug>
#include <QtGui/QFontMetrics>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QStyle>

namespace Mayo {

MainWindow::MainWindow(GuiApplication* guiApp, QWidget* parent)
    : QMainWindow(parent),
      m_guiApp(guiApp),
      m_ui(new Ui_MainWindow)
{
    m_ui->setupUi(this);
    this->addPage(IAppContext::Page::Home, new WidgetMainHome(this));
    this->addPage(IAppContext::Page::Documents, new WidgetMainControl(guiApp, this));

    // AppContext requires WidgetMainControl object, ensure it has been created beforehand
    m_appContext = new AppContext(this);
    m_cmdContainer.setAppContext(m_appContext);

    // Some commands requires WidgetMainControl UI page to exist, ensure it has been created beforehand
    this->createCommands();
    this->createMenus();

    // WidgetMainControl page depends on some Command objects, ensure they have been created beforehand
    for (auto [code, page] : m_mapWidgetPage)
        page->initialize(&m_cmdContainer);

    m_shortcutFilter = new SolidWorksShortcutFilter(
        m_appContext,
        this,
        {
            {},
            [this] {
                if (Command* cmd = m_cmdContainer.findCommand(CommandToggleMeasure::Name))
                    cmd->execute();
            },
            [this] {
                if (Command* cmd = m_cmdContainer.findCommand(CommandToggleSelectionVisibility::Name))
                    cmd->execute();
            },
            [this] {
                if (Command* cmd = m_cmdContainer.findCommand(CommandDisplayShadedWithFaceBoundary::Name))
                    cmd->execute();
            },
            [this] {
                if (Command* cmd = m_cmdContainer.findCommand(CommandDisplayWireframe::Name))
                    cmd->execute();
            },
            [this] {
                if (Command* cmd = m_cmdContainer.findCommand(CommandNormalTo::Name))
                    cmd->execute();
            },
            [this] {
                if (Command* cmd = m_cmdContainer.findCommand(CommandShowAllHidden::Name))
                    cmd->execute();
            },
            [this] {
                if (Command* cmd = m_cmdContainer.findCommand(CommandToggleSection::Name))
                    cmd->execute();
            },
            [this]() -> bool {
                auto* pageDocs = this->widgetPageDocuments();
                WidgetGuiDocument* widgetDoc = pageDocs ? pageDocs->currentWidgetGuiDocument() : nullptr;
                return widgetDoc && widgetDoc->isMeasureOn();
            },
            [this] {
                auto* pageDocs = this->widgetPageDocuments();
                if (WidgetGuiDocument* widgetDoc = pageDocs ? pageDocs->currentWidgetGuiDocument() : nullptr)
                    widgetDoc->setMeasureOn(false);
            },
            [this] {
                auto* pageDocs = this->widgetPageDocuments();
                if (WidgetGuiDocument* widgetDoc = pageDocs ? pageDocs->currentWidgetGuiDocument() : nullptr)
                    widgetDoc->fitAll();
            }
        },
        this
    );
    if (qApp)
        qApp->installEventFilter(m_shortcutFilter);

    this->applyShortcutSettings();
    m_connSettingsChanged = AppModule::get()->settings()->signalChanged.connectSlot(
        [this](const Property* prop) {
            const auto* props = AppModule::get()->properties();
            if (!props)
                return;
            if (prop == &props->shortcutPreset
                || prop == &props->shortcutMeasure
                || prop == &props->shortcutToggleVisibility
                || prop == &props->shortcutShowAllHidden
                || prop == &props->shortcutDisplayShadedWithEdges
                || prop == &props->shortcutDisplayWireframe
                || prop == &props->shortcutToggleSection
                || prop == &props->shortcutNormalTo
                || prop == &props->shortcutFitAll
                || prop == &props->shortcutCopyScreenshot
                || prop == &props->shortcutCommandPalette)
            {
                this->applyShortcutSettings();
            }
        }
    );

    m_connGuiDocAdded = guiApp->signalGuiDocumentAdded.connectSlot(&MainWindow::onGuiDocumentAdded, this);
    m_connGuiDocErased = guiApp->signalGuiDocumentErased.connectSlot(&MainWindow::onGuiDocumentErased, this);
    m_connDocNameChanged = guiApp->application()->signalDocumentNameChanged.connectSlot(
        [this](const DocumentPtr&, const std::string&) { this->updateWindowTitle(); }
    );
    QObject::connect(m_appContext, &IAppContext::currentDocumentChanged, this, &MainWindow::updateWindowTitle);
    if (auto* pageDocs = this->widgetPageDocuments()) {
        QObject::connect(pageDocs, &WidgetMainControl::currentDocumentIndexChanged, this, &MainWindow::updateWindowTitle);
    }

    new DialogTaskManager(&m_taskMgr, this);

    this->updateControlsActivation();
    this->updateWindowTitle();
}

MainWindow::~MainWindow()
{
    m_connSettingsChanged.disconnect();
    m_connDocNameChanged.disconnect();
    m_connGuiDocAdded.disconnect();
    m_connGuiDocErased.disconnect();

    if (qApp && m_shortcutFilter)
        qApp->removeEventFilter(m_shortcutFilter);

    m_cmdContainer.clear();
    delete m_ui;
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
#if defined(Q_OS_WIN) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    constexpr Qt::FindChildOption findMode = Qt::FindDirectChildrenOnly;
    auto winProgress = this->findChild<WinTaskbarGlobalProgress*>(QString{}, findMode);
    if (!winProgress)
        winProgress = new WinTaskbarGlobalProgress(&m_taskMgr, this);

    winProgress->setWindow(this->windowHandle());
#endif
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    for (const auto& fn : m_onCloseCallbacks)
        fn();

    FileCommandTools::closeAllDocuments(m_appContext);
    QMainWindow::closeEvent(event);
}

void MainWindow::addPage(IAppContext::Page page, IWidgetMainPage* pageWidget)
{
    assert(m_mapWidgetPage.find(page) == m_mapWidgetPage.cend());
    assert(m_ui->stack_Main->indexOf(pageWidget) == -1);
    m_mapWidgetPage.insert({ page, pageWidget });
    m_ui->stack_Main->addWidget(pageWidget);
    QObject::connect(
        pageWidget, &IWidgetMainPage::updateGlobalControlsActivationRequired,
        this, &MainWindow::updateControlsActivation
    );
}

void MainWindow::createCommands()
{
    // "File" commands
    this->addCommand<CommandNewDocument>();
    this->addCommand<CommandOpenDocuments>();
    this->addCommand<CommandRecentFiles>(m_ui->menu_File);
    this->addCommand<CommandImportInCurrentDocument>();
    this->addCommand<CommandExportSelectedApplicationItems>();
    this->addCommand<CommandExportPartStep>();
    this->addCommand<CommandExportPartStl>();
    this->addCommand<CommandCloseCurrentDocument>();
    this->addCommand<CommandCloseAllDocuments>();
    this->addCommand<CommandCloseAllDocumentsExceptCurrent>();
    this->addCommand<CommandQuitApplication>();

    // "Display" commands
    this->addCommand<CommandChangeProjection>();
    this->addCommand<CommandChangeDisplayMode>(m_ui->menu_Display);
    this->addCommand<CommandViewFront>();
    this->addCommand<CommandViewBack>();
    this->addCommand<CommandViewLeft>();
    this->addCommand<CommandViewRight>();
    this->addCommand<CommandViewTop>();
    this->addCommand<CommandViewBottom>();
    this->addCommand<CommandViewIsometric>();
    this->addCommand<CommandToggleOriginTrihedron>();
    this->addCommand<CommandTogglePerformanceStats>();
    this->addCommand<CommandZoomInCurrentDocument>();
    this->addCommand<CommandZoomOutCurrentDocument>();
    this->addCommand<CommandTurnViewCounterClockWise>();
    this->addCommand<CommandTurnViewClockWise>();
    this->addCommand<CommandDisplayShadedWithFaceBoundary>();
    this->addCommand<CommandDisplayWireframe>();
    this->addCommand<CommandNormalTo>();
    this->addCommand<CommandToggleMeasure>();
    this->addCommand<CommandToggleSelectionVisibility>();
    this->addCommand<CommandShowAllHidden>();
    this->addCommand<CommandToggleSection>();
    this->addCommand<CommandToggleAutoPartColoring>();
    this->addCommand<CommandTogglePbrShading>();
    this->addCommand<CommandToggleFastPreview>();

    // "Tools" commands
    this->addCommand<CommandMassProperties>();
    this->addCommand<CommandInterferenceDetection>();
    this->addCommand<CommandGeometryDiff>();
    this->addCommand<CommandAssemblyBom>();
    this->addCommand<CommandPrintDfm>();
    this->addCommand<CommandOpenInSolidWorks>();
    this->addCommand<CommandSendToBambuStudio>();
    this->addCommand<CommandCopyCleanScreenshot>();
    this->addCommand<CommandSaveViewImage>();
    this->addCommand<CommandInspectXde>();
    this->addCommand<CommandCommandPalette>(&m_cmdContainer, [this](TreeNodeId nodeId) {
        auto* pageDocs = this->widgetPageDocuments();
        if (WidgetGuiDocument* widgetDoc = pageDocs ? pageDocs->currentWidgetGuiDocument() : nullptr)
            widgetDoc->focusAndZoomToNode(nodeId);
    });
    this->addCommand<CommandEditOptions>();

    // "Window" commands
    this->addCommand<CommandLeftSidebarWidgetToggle>(this->widgetPageDocuments()->widgetLeftSideBar());
    this->addCommand<CommandMainWidgetToggleFullscreen>();
    this->addCommand<CommandSwitchMainWidgetMode>();
    this->addCommand<CommandPreviousDocument>();
    this->addCommand<CommandNextDocument>();

    // "Help" commands
    this->addCommand<CommandReportBug>();
    this->addCommand<CommandSystemInformation>();
    this->addCommand<CommandAbout>();
}

void MainWindow::createMenus()
{
    // Helper function to add in 'menu' the QAction associated to 'commandName'
    auto fnAddAction = [=](QMenu* menu, std::string_view commandName) {
        menu->addAction(m_cmdContainer.findCommandAction(commandName));
    };

    // TODO Create menu bar programmatically(not hard-coded in .ui file)

    {   // File
        auto menu = m_ui->menu_File;
        fnAddAction(menu, CommandNewDocument::Name);
        fnAddAction(menu, CommandOpenDocuments::Name);
        fnAddAction(menu, CommandRecentFiles::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandImportInCurrentDocument::Name);
        fnAddAction(menu, CommandExportSelectedApplicationItems::Name);
        fnAddAction(menu, CommandExportPartStep::Name);
        fnAddAction(menu, CommandExportPartStl::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandCloseCurrentDocument::Name);
        fnAddAction(menu, CommandCloseAllDocumentsExceptCurrent::Name);
        fnAddAction(menu, CommandCloseAllDocuments::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandQuitApplication::Name);
    }

    {   // Display
        auto menu = m_ui->menu_Display;
        fnAddAction(menu, CommandChangeProjection::Name);
        fnAddAction(menu, CommandChangeDisplayMode::Name);
        QMenu* menuStdViews = menu->addMenu(tr("Standard Views"));
        fnAddAction(menuStdViews, CommandViewFront::Name);
        fnAddAction(menuStdViews, CommandViewBack::Name);
        fnAddAction(menuStdViews, CommandViewLeft::Name);
        fnAddAction(menuStdViews, CommandViewRight::Name);
        fnAddAction(menuStdViews, CommandViewTop::Name);
        fnAddAction(menuStdViews, CommandViewBottom::Name);
        fnAddAction(menuStdViews, CommandViewIsometric::Name);
        fnAddAction(menu, CommandToggleAutoPartColoring::Name);
        fnAddAction(menu, CommandTogglePbrShading::Name);
        fnAddAction(menu, CommandToggleFastPreview::Name);
        fnAddAction(menu, CommandShowAllHidden::Name);
        fnAddAction(menu, CommandToggleSection::Name);
        fnAddAction(menu, CommandToggleOriginTrihedron::Name);
        fnAddAction(menu, CommandTogglePerformanceStats::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandZoomInCurrentDocument::Name);
        fnAddAction(menu, CommandZoomOutCurrentDocument::Name);
        fnAddAction(menu, CommandTurnViewCounterClockWise::Name);
        fnAddAction(menu, CommandTurnViewClockWise::Name);
    }

    {   // Tools
        auto menu = m_ui->menu_Tools;
        fnAddAction(menu, CommandMassProperties::Name);
        fnAddAction(menu, CommandInterferenceDetection::Name);
        fnAddAction(menu, CommandGeometryDiff::Name);
        fnAddAction(menu, CommandAssemblyBom::Name);
        fnAddAction(menu, CommandPrintDfm::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandOpenInSolidWorks::Name);
        fnAddAction(menu, CommandSendToBambuStudio::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandCopyCleanScreenshot::Name);
        fnAddAction(menu, CommandSaveViewImage::Name);
        fnAddAction(menu, CommandInspectXde::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandCommandPalette::Name);
        fnAddAction(menu, CommandEditOptions::Name);
    }

    {   // Window
        auto menu = m_ui->menu_Window;
        fnAddAction(menu, CommandLeftSidebarWidgetToggle::Name);
        fnAddAction(menu, CommandMainWidgetToggleFullscreen::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandSwitchMainWidgetMode::Name);
        fnAddAction(menu, CommandPreviousDocument::Name);
        fnAddAction(menu, CommandNextDocument::Name);
    }

    {   // Help
        auto menu = m_ui->menu_Help;
        fnAddAction(menu, CommandReportBug::Name);
        fnAddAction(menu, CommandSystemInformation::Name);
        menu->addSeparator();
        fnAddAction(menu, CommandAbout::Name);
    }
}

void MainWindow::onOperationFinished(bool ok, const QString &msg)
{
    if (ok)
        WidgetMessageIndicator::showInfo(msg, this);
    else
        QtWidgetsUtils::asyncMsgBoxCritical(this, tr("Error"), msg);
}

void MainWindow::applyShortcutSettings()
{
    const auto* props = AppModule::get()->properties();
    if (!props)
        return;

    if (m_shortcutFilter)
        m_shortcutFilter->setBindings(SolidWorksShortcutFilter::bindingsFromProperties(*props));

    if (QAction* actScreenshot = m_cmdContainer.findCommandAction(CommandCopyCleanScreenshot::Name)) {
        const QKeySequence seq = SolidWorksShortcutFilter::parseKeySequence(
            to_QString(props->shortcutCopyScreenshot.value())
        );
        actScreenshot->setShortcut(seq);
    }
    if (QAction* actPalette = m_cmdContainer.findCommandAction(CommandCommandPalette::Name)) {
        const QKeySequence seq = SolidWorksShortcutFilter::parseKeySequence(
            to_QString(props->shortcutCommandPalette.value())
        );
        actPalette->setShortcut(seq);
    }
}

void MainWindow::updateWindowTitle()
{
    const QString appDisplayName = QGuiApplication::applicationDisplayName().isEmpty()
        ? QCoreApplication::applicationName()
        : QGuiApplication::applicationDisplayName();

    if (m_appContext && m_appContext->currentPage() == IAppContext::Page::Documents && m_guiApp) {
        DocumentPtr doc;
        const Document::Identifier currDocId = m_appContext->currentDocument();
        if (currDocId != -1)
            doc = m_guiApp->application()->findDocumentByIdentifier(currDocId);
        if (doc.IsNull() && !m_guiApp->guiDocuments().empty())
            doc = m_guiApp->guiDocuments().front()->document();
        if (!doc.IsNull()) {
            const QString docName = to_QString(doc->name()).trimmed();
            if (!docName.isEmpty()) {
                this->setWindowTitle(QStringLiteral("%1 - %2").arg(docName, appDisplayName));
                return;
            }
        }
    }

    this->setWindowTitle(appDisplayName);
}

void MainWindow::onGuiDocumentAdded(GuiDocument* guiDoc)
{
    auto gfxScene = guiDoc->graphicsScene();
    // Configure highlighting aspect
    auto fnConfigureHighlightStyle = [=](Prs3d_Drawer* drawer) {
        const QColor fillAreaQColor = mayoTheme()->color(Theme::Color::Graphic3d_AspectFillArea);
        if (!fillAreaQColor.isValid())
            return;

        auto fillArea = makeOccHandle<Graphic3d_AspectFillArea3d>();
        auto defaultShadingAspect = gfxScene->drawerDefault()->ShadingAspect();
        if (defaultShadingAspect && defaultShadingAspect->Aspect())
            *fillArea = *defaultShadingAspect->Aspect();

        const Quantity_Color fillAreaColor = QtGuiUtils::toPreferredColorSpace(fillAreaQColor);
        fillArea->SetInteriorColor(fillAreaColor);
        Graphic3d_MaterialAspect fillMaterial(Graphic3d_NOM_PLASTER);
        fillMaterial.SetColor(fillAreaColor);
        //fillMaterial.SetTransparency(0.1f);
        fillArea->SetFrontMaterial(fillMaterial);
        fillArea->SetBackMaterial(fillMaterial);
        drawer->SetDisplayMode(AIS_Shaded);
        drawer->SetBasicFillAreaAspect(fillArea);
    };
    fnConfigureHighlightStyle(gfxScene->drawerHighlight(Prs3d_TypeOfHighlight_LocalSelected).get());
    fnConfigureHighlightStyle(gfxScene->drawerHighlight(Prs3d_TypeOfHighlight_Selected).get());

    this->updateCurrentPage();
    this->updateControlsActivation();
}

void MainWindow::onGuiDocumentErased(GuiDocument* /*guiDoc*/)
{
    this->updateCurrentPage();
    this->updateControlsActivation();
}

// Async execution of a resizable message box dialog
// Text is also selectable and displayed within a scroll area
QDialog* runMessageBox(
        QMessageBox::Icon icon,
        QWidget* parentWidget,
        const QString& text,
        QDialogButtonBox::StandardButtons btns = QDialogButtonBox::StandardButton::Ok
    )
{
    auto dlg = new QDialog(parentWidget);
    dlg->setModal(true);

    QStyle::StandardPixmap dlgIcon;
    QString title;
    switch (icon) {
    case QMessageBox::NoIcon:
    case QMessageBox::Information:
        dlgIcon = QStyle::SP_MessageBoxInformation;
        title = MainWindow::tr("Information");
        break;
    case QMessageBox::Warning:
        dlgIcon = QStyle::SP_MessageBoxWarning;
        title = MainWindow::tr("Warning");
        break;
    case QMessageBox::Critical:
        dlgIcon = QStyle::SP_MessageBoxCritical;
        title = MainWindow::tr("Error");
        break;
    case QMessageBox::Question:
        dlgIcon = QStyle::SP_MessageBoxQuestion;
        title = MainWindow::tr("Question");
        break;
    }

    dlg->setWindowTitle(title);

    auto dlgMsgLayout = new QHBoxLayout;
    auto label = new QLabel(dlg);
    const int iconSize = QApplication::style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, dlg);
    label->setPixmap(QApplication::style()->standardIcon(dlgIcon).pixmap(iconSize, iconSize));
    dlgMsgLayout->addWidget(label, 0, Qt::AlignHCenter | Qt::AlignTop);

    auto textLabel = new QLabel;
    textLabel->setText(text);
    textLabel->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    auto scrollArea = new QScrollArea(dlg);
    scrollArea->setWidget(textLabel);
    scrollArea->setWidgetResizable(true);
    textLabel->setAlignment(Qt::AlignTop);
    dlgMsgLayout->addWidget(scrollArea, 5);

    auto dlgLayout = new QVBoxLayout(dlg);
    auto btnBox = new QDialogButtonBox(btns, dlg);
    if (btns.testFlag(QDialogButtonBox::StandardButton::Ok)) {
        btnBox->button(QDialogButtonBox::StandardButton::Ok)->setDefault(true);
        btnBox->button(QDialogButtonBox::StandardButton::Ok)->setFocus();
    }

    dlgLayout->addLayout(dlgMsgLayout);
    dlgLayout->addWidget(btnBox);

    QObject::connect(btnBox, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QtWidgetsUtils::asyncDialogExec(dlg);
    return dlg;
}

void MainWindow::showMessage(const Messenger::Message& msg)
{
    const auto qtext = to_QString(msg.text);

    switch (msg.type) {
    case MessageType::Trace:
        qDebug() << qtext;
        break;
    case MessageType::Info:
        WidgetMessageIndicator::showInfo(qtext, this);
        break;
    case MessageType::Warning:
        runMessageBox(QMessageBox::Warning, this, qtext);
        break;
    case MessageType::Error:
        runMessageBox(QMessageBox::Critical, this, qtext);
        break;
    }
}

void MainWindow::openDocumentsFromList(gsl::span<const FilePath> listFilePath)
{
    FileCommandTools::openDocumentsFromList(m_appContext, listFilePath);
}

void MainWindow::restoreUiState(const AppUiState& state)
{
    const auto& varMainWindowGeom = state.get("mainWindowGeometry");
    if (varMainWindowGeom.isByteArray()) {
        this->restoreGeometry(
            QtCoreUtils::QByteArray_fromRawData<uint8_t>(varMainWindowGeom.toConstRefByteArray())
        );
    }

    for (auto [code, page] : m_mapWidgetPage)
        page->restoreUiState(state);
}

void MainWindow::saveUiState(AppUiState& state)
{
    state.set("mainWindowGeometry", QtCoreUtils::toStdByteArray(this->saveGeometry()));
    for (auto [code, page] : m_mapWidgetPage)
        page->saveUiState(state);
}

void MainWindow::addOnCloseCallback(std::function<void ()> fn)
{
    m_onCloseCallbacks.push_back(std::move(fn));
}

void MainWindow::updateControlsActivation()
{
    m_cmdContainer.foreachCommand([](std::string_view, Command* cmd) {
        cmd->updateEnabled();
    });
}

void MainWindow::updateCurrentPage()
{
    const IAppContext::Page currentPage = m_appContext->currentPage();
    const bool appDocumentsEmpty = m_guiApp->guiDocuments().empty();
    const auto newPage = appDocumentsEmpty ? IAppContext::Page::Home : IAppContext::Page::Documents;
    if (currentPage != newPage)
        m_appContext->setCurrentPage(newPage);

    this->updateWindowTitle();
}

IWidgetMainPage* MainWindow::widgetMainPage(IAppContext::Page page) const
{
    auto it = m_mapWidgetPage.find(page);
    return it != m_mapWidgetPage.cend() ? it->second : nullptr;
}

WidgetMainHome* MainWindow::widgetPageHome() const
{
    return dynamic_cast<WidgetMainHome*>(this->widgetMainPage(IAppContext::Page::Home));
}

WidgetMainControl* MainWindow::widgetPageDocuments() const
{
    return dynamic_cast<WidgetMainControl*>(this->widgetMainPage(IAppContext::Page::Documents));
}

} // namespace Mayo
