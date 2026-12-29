/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include <QtCore/QObject>

namespace Mayo {

class TestAppWidgets : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void ShortcutGuard_test();
    void SolidWorksShortcutFilter_test();
    void MainWindowIntegration_test();
    void LocalizationZh_test();

    void NavigationAndCamera_test();
    void AssemblyInspectionAndContextMenu_test();
    void EngineeringEvaluationUi_test();
    void ExternalToolsHotReloadAndScreenshot_test();
    void V120_UiAndDesktop_test();
};

} // namespace Mayo
