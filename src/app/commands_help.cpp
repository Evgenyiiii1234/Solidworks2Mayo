/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "commands_help.h"

#include "app_module.h"
#include "dialog_about.h"
#include "library_info.h"
#include "qtwidgets_utils.h"

#include <QtCore/QDir>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtCore/QCoreApplication>

namespace Mayo {

CommandReportBug::CommandReportBug(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setText(Command::tr("Report Bug"));
}

void CommandReportBug::execute()
{
#ifdef SOLIDWORKS2MAYO_ISSUES_URL
    const QString url = QString::fromUtf8(SOLIDWORKS2MAYO_ISSUES_URL);
#else
    const QString url = QStringLiteral("https://github.com/Solidworks2Mayo/Solidworks2Mayo/issues");
#endif
    QDesktopServices::openUrl(QUrl(url));
}

CommandAbout::CommandAbout(IAppContext* context)
    : Command(context)
{
    auto action = this->createAction();
    action->setMenuRole(QAction::AboutRole);
    const QString displayName = QGuiApplication::applicationDisplayName().isEmpty()
        ? QCoreApplication::applicationName()
        : QGuiApplication::applicationDisplayName();
    action->setText(Command::tr("About %1").arg(displayName));
}

void CommandAbout::execute()
{
    auto dlg = new DialogAbout(this->widgetMain());
    for (const LibraryInfo& libInfo : AppModule::get()->libraryInfoArray())
        dlg->addLibraryInfo(libInfo.name, libInfo.version);

    QtWidgetsUtils::asyncDialogExec(dlg);
}

} // namespace Mayo
