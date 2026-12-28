/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "external_tools_detect.h"

#include "../qtcommon/filepath_conv.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSettings>

#include <algorithm>
#include <vector>

namespace Mayo {

namespace {

bool defaultFileExists(const FilePath& fp)
{
    return !fp.empty() && filepathIsRegularFile(fp);
}

QString defaultReadRegistryString(const QString& key, const QString& valueName)
{
#ifdef Q_OS_WIN
    QSettings reg(key, QSettings::NativeFormat);
    const QString effectiveName = valueName.isEmpty() ? QStringLiteral(".") : valueName;
    return reg.value(effectiveName).toString();
#else
    Q_UNUSED(key);
    Q_UNUSED(valueName);
    return {};
#endif
}

QStringList defaultListRegistrySubKeys(const QString& key)
{
#ifdef Q_OS_WIN
    QSettings reg(key, QSettings::NativeFormat);
    return reg.childGroups();
#else
    Q_UNUSED(key);
    return {};
#endif
}

QStringList defaultDriveRoots()
{
    QStringList roots;
    const QFileInfoList drives = QDir::drives();
    roots.reserve(drives.size());
    for (const QFileInfo& fi : drives)
        roots.push_back(fi.absoluteFilePath());

    return roots;
}

QString defaultEnvVar(const char* name)
{
    return qEnvironmentVariable(name);
}

QString cleanCommandExePath(const QString& rawCommand)
{
    QString trimmed = rawCommand.trimmed();
    if (trimmed.isEmpty())
        return {};

    // Quoted path: "C:\Path\To\app.exe" "%1"
    if (trimmed.startsWith(QLatin1Char('"'))) {
        const int endQuote = trimmed.indexOf(QLatin1Char('"'), 1);
        if (endQuote > 1)
            trimmed = trimmed.mid(1, endQuote - 1);
    }
    else {
        // Unquoted path possibly followed by ",0" (DisplayIcon) or " /arg"
        const int exeIdx = trimmed.indexOf(QStringLiteral(".exe"), 0, Qt::CaseInsensitive);
        if (exeIdx >= 0)
            trimmed = trimmed.left(exeIdx + 4);
    }

    // Strip icon resource suffix like ",0" if still present
    const int commaIdx = trimmed.lastIndexOf(QLatin1Char(','));
    if (commaIdx > 0 && trimmed.mid(commaIdx - 4, 4).compare(QStringLiteral(".exe"), Qt::CaseInsensitive) == 0)
        trimmed = trimmed.left(commaIdx);

    return trimmed.trimmed();
}

FilePath joinDirAndExe(const QString& dirPath, const QString& exeName)
{
    if (dirPath.trimmed().isEmpty())
        return {};

    return filepathFrom(QDir(dirPath.trimmed()).filePath(exeName));
}

FilePath joinPathSegments(const QString& root, const QStringList& segments)
{
    if (root.trimmed().isEmpty())
        return {};

    QDir dir(root);
    QString path = dir.path();
    for (const QString& seg : segments) {
        if (!path.endsWith(QLatin1Char('/')) && !path.endsWith(QLatin1Char('\\')))
            path += QLatin1Char('/');
        path += seg;
    }
    return filepathFrom(QDir::cleanPath(path));
}

bool existsWithProbe(const ToolPathProbe& probe, const FilePath& candidate)
{
    if (candidate.empty())
        return false;

    if (probe.fileExists)
        return probe.fileExists(candidate);

    return defaultFileExists(candidate);
}

QString readRegWithProbe(const ToolPathProbe& probe, const QString& key, const QString& valueName)
{
    return probe.readRegistryString ? probe.readRegistryString(key, valueName) : QString{};
}

QStringList listRegWithProbe(const ToolPathProbe& probe, const QString& key)
{
    return probe.listRegistrySubKeys ? probe.listRegistrySubKeys(key) : QStringList{};
}

QStringList driveRootsWithProbe(const ToolPathProbe& probe)
{
    return probe.driveRoots ? probe.driveRoots() : QStringList{};
}

QString envVarWithProbe(const ToolPathProbe& probe, const char* name)
{
    return probe.envVar ? probe.envVar(name) : QString{};
}

} // namespace

const ToolPathProbe& defaultToolPathProbe()
{
    static const ToolPathProbe probe = {
        &defaultFileExists,
        &defaultReadRegistryString,
        &defaultListRegistrySubKeys,
        &defaultDriveRoots,
        &defaultEnvVar
    };
    return probe;
}

FilePath detectSolidWorksExecutable(const ToolPathProbe& probe)
{
    const QString exeName = QStringLiteral("SLDWORKS.exe");
    auto fnTryCandidate = [&](const FilePath& fp) -> FilePath {
        return existsWithProbe(probe, fp) ? fp : FilePath{};
    };
    auto fnTryCommand = [&](const QString& cmd) -> FilePath {
        const QString exe = cleanCommandExePath(cmd);
        return exe.isEmpty() ? FilePath{} : fnTryCandidate(filepathFrom(exe));
    };

    // 1. Registry: enumerate all SOLIDWORKS <Year> subkeys newest-first, with fallback probe
    const QStringList swRootKeys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\SolidWorks"),
        QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\SolidWorks")
    };
    const QStringList fallbackRegVersions = {
        QStringLiteral("SOLIDWORKS 2026"),
        QStringLiteral("SOLIDWORKS 2025"),
        QStringLiteral("SOLIDWORKS 2024"),
        QStringLiteral("SOLIDWORKS 2023"),
        QStringLiteral("SOLIDWORKS 2022"),
        QStringLiteral("SOLIDWORKS 2021"),
        QStringLiteral("SOLIDWORKS 2020")
    };
    for (const QString& rootKey : swRootKeys) {
        QStringList subKeys = listRegWithProbe(probe, rootKey);
        std::sort(subKeys.begin(), subKeys.end(), std::greater<QString>());
        for (const QString& sub : subKeys) {
            if (!sub.contains(QStringLiteral("SOLIDWORKS"), Qt::CaseInsensitive))
                continue;

            const QString setupKey = rootKey + QLatin1Char('\\') + sub + QStringLiteral("\\Setup");
            if (FilePath found = fnTryCandidate(joinDirAndExe(
                    readRegWithProbe(probe, setupKey, QStringLiteral("SolidWorks Folder")),
                    exeName));
                !found.empty())
            {
                return found;
            }
        }

        for (const QString& ver : fallbackRegVersions) {
            const QString setupKey = rootKey + QLatin1Char('\\') + ver + QStringLiteral("\\Setup");
            if (FilePath found = fnTryCandidate(joinDirAndExe(
                    readRegWithProbe(probe, setupKey, QStringLiteral("SolidWorks Folder")),
                    exeName));
                !found.empty())
            {
                return found;
            }
        }
    }

    // 2. Registry: App Paths and file association command
    const QStringList appPathKeys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\SLDWORKS.exe"),
        QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\SLDWORKS.exe")
    };
    for (const QString& key : appPathKeys) {
        if (FilePath found = fnTryCommand(readRegWithProbe(probe, key, QString())); !found.empty())
            return found;
        if (FilePath found = fnTryCandidate(joinDirAndExe(readRegWithProbe(probe, key, QStringLiteral("Path")), exeName));
            !found.empty())
        {
            return found;
        }
    }

    const QStringList assocKeys = {
        QStringLiteral("HKEY_CLASSES_ROOT\\SldPart.Document\\shell\\open\\command"),
        QStringLiteral("HKEY_CLASSES_ROOT\\SldAssem.Document\\shell\\open\\command")
    };
    for (const QString& key : assocKeys) {
        if (FilePath found = fnTryCommand(readRegWithProbe(probe, key, QString())); !found.empty())
            return found;
    }

    // 3. Standard installation paths via environment variables and available drive roots
    const QStringList versionFolderNames = {
        QStringLiteral("SOLIDWORKS 2026"),
        QStringLiteral("SOLIDWORKS 2025"),
        QStringLiteral("SOLIDWORKS 2024"),
        QStringLiteral("SOLIDWORKS 2023"),
        QStringLiteral("SOLIDWORKS 2022"),
        QStringLiteral("SOLIDWORKS 2021"),
        QStringLiteral("SOLIDWORKS 2020"),
        QStringLiteral("SOLIDWORKS")
    };

    const QStringList envRoots = {
        envVarWithProbe(probe, "ProgramFiles"),
        envVarWithProbe(probe, "ProgramW6432"),
        envVarWithProbe(probe, "ProgramFiles(x86)")
    };
    for (const QString& pf : envRoots) {
        if (pf.isEmpty())
            continue;

        for (const QString& ver : versionFolderNames) {
            if (FilePath found = fnTryCandidate(joinPathSegments(pf, { QStringLiteral("SOLIDWORKS Corp"), ver, exeName }));
                !found.empty())
            {
                return found;
            }
        }
        if (FilePath found = fnTryCandidate(joinPathSegments(pf, { QStringLiteral("SolidWorks"), exeName }));
            !found.empty())
        {
            return found;
        }
    }

    for (const QString& drive : driveRootsWithProbe(probe)) {
        for (const QString& ver : versionFolderNames) {
            if (FilePath found = fnTryCandidate(joinPathSegments(drive, { QStringLiteral("Program Files"), QStringLiteral("SOLIDWORKS Corp"), ver, exeName }));
                !found.empty())
            {
                return found;
            }
        }
        if (FilePath found = fnTryCandidate(joinPathSegments(drive, { QStringLiteral("Program Files"), QStringLiteral("SolidWorks"), exeName }));
            !found.empty())
        {
            return found;
        }
    }

    return {};
}

FilePath detectBambuStudioExecutable(const ToolPathProbe& probe)
{
    const QString exeName = QStringLiteral("bambu-studio.exe");
    auto fnTryCandidate = [&](const FilePath& fp) -> FilePath {
        return existsWithProbe(probe, fp) ? fp : FilePath{};
    };
    auto fnTryCommand = [&](const QString& cmd) -> FilePath {
        const QString exe = cleanCommandExePath(cmd);
        return exe.isEmpty() ? FilePath{} : fnTryCandidate(filepathFrom(exe));
    };

    // 1. Registry: App Paths, software keys, uninstall keys, URI handler
    const QStringList appPathKeys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\bambu-studio.exe"),
        QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\bambu-studio.exe")
    };
    for (const QString& key : appPathKeys) {
        if (FilePath found = fnTryCommand(readRegWithProbe(probe, key, QString())); !found.empty())
            return found;
        if (FilePath found = fnTryCandidate(joinDirAndExe(readRegWithProbe(probe, key, QStringLiteral("Path")), exeName));
            !found.empty())
        {
            return found;
        }
    }

    const QStringList bambuKeys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Bambu Studio"),
        QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Bambu Studio"),
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Bambu Studio")
    };
    for (const QString& key : bambuKeys) {
        for (const QString& valName : { QStringLiteral("InstallLocation"), QStringLiteral("InstallPath"), QString() }) {
            const QString val = readRegWithProbe(probe, key, valName);
            if (FilePath found = fnTryCommand(val); !found.empty())
                return found;
            if (FilePath found = fnTryCandidate(joinDirAndExe(val, exeName)); !found.empty())
                return found;
        }
    }

    const QStringList uninstallKeys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Bambu Studio"),
        QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Bambu Studio"),
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Bambu Studio")
    };
    for (const QString& key : uninstallKeys) {
        if (FilePath found = fnTryCommand(readRegWithProbe(probe, key, QStringLiteral("DisplayIcon"))); !found.empty())
            return found;
        if (FilePath found = fnTryCandidate(joinDirAndExe(readRegWithProbe(probe, key, QStringLiteral("InstallLocation")), exeName));
            !found.empty())
        {
            return found;
        }
    }

    const QStringList uriKeys = {
        QStringLiteral("HKEY_CLASSES_ROOT\\bambustudio\\shell\\open\\command"),
        QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Classes\\bambustudio\\shell\\open\\command")
    };
    for (const QString& key : uriKeys) {
        if (FilePath found = fnTryCommand(readRegWithProbe(probe, key, QString())); !found.empty())
            return found;
    }

    // 2. Standard install paths via environment variables and drive roots
    const QStringList envRoots = {
        envVarWithProbe(probe, "ProgramFiles"),
        envVarWithProbe(probe, "ProgramW6432"),
        envVarWithProbe(probe, "ProgramFiles(x86)")
    };
    for (const QString& pf : envRoots) {
        if (FilePath found = fnTryCandidate(joinPathSegments(pf, { QStringLiteral("Bambu Studio"), exeName }));
            !found.empty())
        {
            return found;
        }
    }

    const QString localAppData = envVarWithProbe(probe, "LOCALAPPDATA");
    if (!localAppData.isEmpty()) {
        if (FilePath found = fnTryCandidate(joinPathSegments(localAppData, { QStringLiteral("Programs"), QStringLiteral("Bambu Studio"), exeName }));
            !found.empty())
        {
            return found;
        }
    }

    for (const QString& drive : driveRootsWithProbe(probe)) {
        for (const QStringList& segs : {
                QStringList{ QStringLiteral("Program Files"), QStringLiteral("Bambu Studio"), exeName },
                QStringList{ QStringLiteral("Program Files (x86)"), QStringLiteral("Bambu Studio"), exeName },
                QStringList{ QStringLiteral("Bambu Studio"), exeName }
            })
        {
            if (FilePath found = fnTryCandidate(joinPathSegments(drive, segs)); !found.empty())
                return found;
        }
    }

    return {};
}

FilePath resolveExecutablePath(
    const FilePath& configuredPath,
    const std::function<FilePath()>& detector,
    const ToolPathProbe& probe
)
{
    if (!configuredPath.empty() && existsWithProbe(probe, configuredPath))
        return configuredPath;

    if (detector) {
        const FilePath detected = detector();
        if (!detected.empty() && existsWithProbe(probe, detected))
            return detected;
    }

    return {};
}

} // namespace Mayo
