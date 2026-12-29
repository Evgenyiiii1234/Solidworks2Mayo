/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "commands_tools.h"

#include "../base/application.h"
#include "../base/application_item_selection_model.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../qtcommon/qstring_conv.h"
#include "app_module.h"
#include "dialog_bom.h"
#include "dialog_command_palette.h"
#include "dialog_geometry_diff.h"
#include "dialog_inspect_xde.h"
#include "dialog_interference.h"
#include "dialog_mass_properties.h"
#include "dialog_options.h"
#include "dialog_print_dfm.h"
#include "dialog_save_image_view.h"
#include "external_tools.h"
#include "qtwidgets_utils.h"
#include "theme.h"
#include "viewport_screenshot.h"

#include <QtGui/QKeySequence>
#include <QtWidgets/QWidget>

namespace Mayo {

CommandSaveViewImage::CommandSaveViewImage(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Save View to Image"));
    action->setToolTip(Command::tr("Save View to Image"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::Camera));
}

void CommandSaveViewImage::execute()
{
    auto guiDoc = this->currentGuiDocument();
    auto dlg = new DialogSaveImageView(guiDoc->v3dView(), this->widgetMain());
    QtWidgetsUtils::asyncDialogExec(dlg);
}

bool CommandSaveViewImage::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandInspectXde::CommandInspectXde(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Inspect XDE"));
    action->setToolTip(Command::tr("Inspect XDE"));
}

void CommandInspectXde::execute()
{
    const gsl::span<const ApplicationItem> spanAppItem = this->guiApp()->selectionModel()->selectedItems();
    DocumentPtr doc;
    for (const ApplicationItem& appItem : spanAppItem) {
        if (appItem.document()->isXCafDocument()) {
            doc = appItem.document();
            break;
        }
    }

    if (doc) {
        auto dlg = new DialogInspectXde(this->widgetMain());
        dlg->load(doc);
        QtWidgetsUtils::asyncDialogExec(dlg);
    }
}

bool CommandInspectXde::getEnabledStatus() const
{
    gsl::span<const ApplicationItem> spanSelectedAppItem = this->guiApp()->selectionModel()->selectedItems();
    const ApplicationItem firstAppItem =
            !spanSelectedAppItem.empty() ? spanSelectedAppItem.front() : ApplicationItem();
    return spanSelectedAppItem.size() == 1
            && firstAppItem.isValid()
            && firstAppItem.document()->isXCafDocument()
            && this->context()->currentPage() == IAppContext::Page::Documents
        ;
}

CommandEditOptions::CommandEditOptions(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setMenuRole(QAction::PreferencesRole);
    action->setText(Command::tr("Options"));
    action->setToolTip(Command::tr("Options"));
    action->setShortcut(QKeySequence::StandardKey::Preferences);
}

void CommandEditOptions::execute()
{
    auto dlg = new DialogOptions(AppModule::get()->settings(), this->widgetMain());
    QtWidgetsUtils::asyncDialogExec(dlg);
}

CommandMassProperties::CommandMassProperties(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Mass Properties..."));
    action->setToolTip(Command::tr("Compute bounding box, volume, mass, and inertia"));
}

void CommandMassProperties::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    auto dlg = new DialogMassProperties(guiDoc, this->widgetMain());
    QtWidgetsUtils::asyncDialogExec(dlg);
}

bool CommandMassProperties::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandInterferenceDetection::CommandInterferenceDetection(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Interference Detection..."));
    action->setToolTip(Command::tr("Detect static interferences between assembly parts"));
}

void CommandInterferenceDetection::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    auto dlg = new DialogInterference(guiDoc, this->taskMgr(), this->widgetMain());
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->show();
}

bool CommandInterferenceDetection::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandOpenInSolidWorks::CommandOpenInSolidWorks(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Open with SolidWorks"));
    action->setToolTip(Command::tr("Open current document or selected part in SolidWorks"));
}

void CommandOpenInSolidWorks::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    const auto openOptions = [this] {
        auto dlg = new DialogOptions(AppModule::get()->settings(), this->widgetMain());
        QtWidgetsUtils::asyncDialogExec(dlg);
    };
    const ExternalToolResult res = ExternalTools::openInSolidWorks(
        this->context(),
        guiDoc,
        AppModule::get()->properties()->solidWorksExePath,
        openOptions
    );
    if (res.ok && !res.message.isEmpty())
        AppModule::get()->emitInfo(to_stdString(res.message));
}

bool CommandOpenInSolidWorks::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandSendToBambuStudio::CommandSendToBambuStudio(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Send to Bambu Studio"));
    action->setToolTip(Command::tr("Export selected part or assembly to STL and open in Bambu Studio"));
}

void CommandSendToBambuStudio::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    const auto openOptions = [this] {
        auto dlg = new DialogOptions(AppModule::get()->settings(), this->widgetMain());
        QtWidgetsUtils::asyncDialogExec(dlg);
    };
    const ExternalToolResult res = ExternalTools::sendToBambuStudio(
        this->context(),
        guiDoc,
        AppModule::get()->properties()->bambuStudioExePath,
        openOptions
    );
    if (res.ok && !res.message.isEmpty())
        AppModule::get()->emitInfo(to_stdString(res.message));
}

bool CommandSendToBambuStudio::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandCopyCleanScreenshot::CommandCopyCleanScreenshot(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Copy Clean Screenshot"));
    action->setToolTip(Command::tr("Copy UI-free 3D viewport image to clipboard (Ctrl+Shift+C)"));
    action->setIcon(mayoTheme()->icon(Theme::Icon::Camera));
    action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
}

void CommandCopyCleanScreenshot::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    const auto bgProp = AppModule::get()->properties()->screenshotBackground.value();
    const auto bg = (bgProp == ScreenshotBackground::Transparent)
        ? ViewportScreenshotBackground::Transparent
        : ViewportScreenshotBackground::White;

    if (ViewportScreenshot::captureCleanToClipboard(guiDoc, bg))
        AppModule::get()->emitInfo(to_stdString(Command::tr("Clean screenshot copied to clipboard")));
    else
        AppModule::get()->emitError(to_stdString(Command::tr("Failed to capture clean screenshot")));
}

bool CommandCopyCleanScreenshot::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandGeometryDiff::CommandGeometryDiff(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Geometry Diff..."));
    action->setToolTip(Command::tr("Compare active 3D model against another CAD file or two selected parts"));
}

void CommandGeometryDiff::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    auto dlg = new DialogGeometryDiff(guiDoc, this->taskMgr(), this->widgetMain());
    QtWidgetsUtils::asyncDialogExec(dlg);
}

bool CommandGeometryDiff::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandAssemblyBom::CommandAssemblyBom(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Assembly BOM..."));
    action->setToolTip(Command::tr("Generate assembly Bill of Materials with dimensions, mass, and CSV/Markdown export"));
}

void CommandAssemblyBom::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    auto dlg = new DialogBom(guiDoc, this->widgetMain());
    QtWidgetsUtils::asyncDialogExec(dlg);
}

bool CommandAssemblyBom::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandPrintDfm::CommandPrintDfm(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("3D Print Pre-Check (DFM)..."));
    action->setToolTip(Command::tr("Analyze overhang angles and preview printer build volume"));
}

void CommandPrintDfm::execute()
{
    GuiDocument* guiDoc = this->currentGuiDocument();
    if (!guiDoc)
        return;

    auto dlg = new DialogPrintDfm(guiDoc, this->widgetMain());
    QObject::connect(dlg, &DialogPrintDfm::sendToBambuStudioRequested, this, [this] {
        GuiDocument* activeGuiDoc = this->currentGuiDocument();
        if (!activeGuiDoc)
            return;

        const auto openOptions = [this] {
            auto optDlg = new DialogOptions(AppModule::get()->settings(), this->widgetMain());
            QtWidgetsUtils::asyncDialogExec(optDlg);
        };
        const ExternalToolResult res = ExternalTools::sendToBambuStudio(
            this->context(),
            activeGuiDoc,
            AppModule::get()->properties()->bambuStudioExePath,
            openOptions
        );
        if (res.ok && !res.message.isEmpty())
            AppModule::get()->emitInfo(to_stdString(res.message));
    });
    QtWidgetsUtils::asyncDialogExec(dlg);
}

bool CommandPrintDfm::getEnabledStatus() const
{
    return this->app()->documentCount() != 0
           && this->context()->currentPage() == IAppContext::Page::Documents;
}

CommandCommandPalette::CommandCommandPalette(
        IAppContext* context,
        CommandContainer* cmdContainer,
        std::function<void(TreeNodeId)> fnOnPartSelected
    )
    : Command(context),
      m_cmdContainer(cmdContainer),
      m_fnOnPartSelected(std::move(fnOnPartSelected))
{
    auto action = this->createAction();
    action->setText(Command::tr("Command Palette..."));
    action->setToolTip(Command::tr("Quick search commands and assembly parts (Ctrl+K)"));
    action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
}

void CommandCommandPalette::execute()
{
    if (!m_cmdContainer)
        return;

    auto dlg = new DialogCommandPalette(m_cmdContainer, this->currentGuiDocument(), this->widgetMain());
    if (m_fnOnPartSelected) {
        QObject::connect(dlg, &DialogCommandPalette::partSelected, this, [this](TreeNodeId nodeId) {
            if (m_fnOnPartSelected)
                m_fnOnPartSelected(nodeId);
        });
    }
    QtWidgetsUtils::asyncDialogExec(dlg);
}

} // namespace Mayo

