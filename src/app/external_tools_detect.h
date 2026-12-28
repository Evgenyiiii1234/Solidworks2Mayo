/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/filepath.h"

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <functional>

namespace Mayo {

// Injectable OS probe used by external-tool path detection (QtCore-only)
struct ToolPathProbe {
    std::function<bool(const FilePath&)> fileExists;
    std::function<QString(const QString& key, const QString& valueName)> readRegistryString;
    std::function<QStringList(const QString& key)> listRegistrySubKeys;
    std::function<QStringList()> driveRoots;
    std::function<QString(const char* name)> envVar;
};

// Returns the default Windows/QtCore probe
const ToolPathProbe& defaultToolPathProbe();

// Attempts to locate SolidWorks (SLDWORKS.exe) via Windows Registry and standard install directories
FilePath detectSolidWorksExecutable(const ToolPathProbe& probe = defaultToolPathProbe());

// Attempts to locate Bambu Studio (bambu-studio.exe) via Windows Registry and standard install directories
FilePath detectBambuStudioExecutable(const ToolPathProbe& probe = defaultToolPathProbe());

// Resolves executable path: prefers configuredPath if non-empty and exists, else falls back to detector()
FilePath resolveExecutablePath(
    const FilePath& configuredPath,
    const std::function<FilePath()>& detector,
    const ToolPathProbe& probe = defaultToolPathProbe()
);

} // namespace Mayo
