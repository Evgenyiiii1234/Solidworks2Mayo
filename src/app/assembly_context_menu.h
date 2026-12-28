/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include <functional>

class QMenu;
class QWidget;

namespace Mayo {

struct AssemblyContextMenuActions {
    bool hasSelection = false;
    bool anySelectedVisible = false;
    bool allSelectedVisible = false;
    bool allDocumentVisible = false;
    bool isIsolateActive = false;
    bool isAutoPartColoringOn = false;
    bool hasPlanarFaceSelected = false;
    std::function<void()> toggleVisibility;
    std::function<void()> isolateSelection;
    std::function<void()> exitIsolate;
    std::function<void(double)> setTransparency;
    std::function<void()> zoomToSelected;
    std::function<void()> locateInModelTree;
    std::function<void()> showAllHidden;
    std::function<void(bool)> setAutoPartColoring;
    std::function<void()> sectionFromSelectedFace;
    std::function<void()> openMassProperties;
    std::function<void()> openInSolidWorks;
    std::function<void()> exportPartStep;
    std::function<void()> exportPartStl;
    std::function<void()> sendToBambuStudio;
};

QMenu* createAssemblyContextMenu(const AssemblyContextMenuActions& actions, QWidget* parent = nullptr);

} // namespace Mayo
