/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/document_ptr.h"
#include "../base/filepath.h"
#include "../base/libtree.h"

#include <QtCore/QCoreApplication>
#include <TopoDS_Shape.hxx>
#include <gsl/span>
#include <functional>

namespace Mayo {

class GuiDocument;
class IAppContext;

struct ExternalToolResult {
    bool ok = false;
    QString message;
    FilePath exportedFile;
    FilePath executablePath;
};

class ExternalTools {
    Q_DECLARE_TR_FUNCTIONS(Mayo::ExternalTools)
public:
    static ExternalToolResult openInSolidWorks(
        IAppContext* context,
        GuiDocument* guiDoc,
        const FilePath& configuredExePath = {},
        const std::function<void()>& openOptionsCallback = {}
    );

    static ExternalToolResult exportSelectedPartsStep(
        IAppContext* context,
        GuiDocument* guiDoc
    );

    static ExternalToolResult exportSelectedPartsHighPrecisionStl(
        IAppContext* context,
        GuiDocument* guiDoc
    );

    static ExternalToolResult sendToBambuStudio(
        IAppContext* context,
        GuiDocument* guiDoc,
        const FilePath& configuredExePath = {},
        const std::function<void()>& openOptionsCallback = {}
    );

    static bool exportNodesToStep(
        const DocumentPtr& doc,
        gsl::span<const TreeNodeId> nodeIds,
        const FilePath& targetFile
    );

    static bool exportShapeToHighPrecisionStl(
        const TopoDS_Shape& worldShape,
        const FilePath& targetFile,
        double linearDeflectionMm = 0.015,
        double angularDeflectionDeg = 8.0
    );
};

} // namespace Mayo
