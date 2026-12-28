/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "external_tools.h"

#include "../base/application_item.h"
#include "../base/application_item_selection_model.h"
#include "../base/bnd_utils.h"
#include "../base/brep_utils.h"
#include "../base/caf_utils.h"
#include "../base/document.h"
#include "../base/math_utils.h"
#include "../base/occ_brep_mesh_parameters.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../io_occ/io_occ_step.h"
#include "../measure/measure_mass_properties.h"
#include "../qtcommon/filepath_conv.h"
#include "../qtcommon/qstring_conv.h"
#include "app_module.h"
#include "commands_api.h"
#include "external_tools_detect.h"
#include "qtwidgets_utils.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <StlAPI_Writer.hxx>

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>

#include <algorithm>
#include <vector>

namespace Mayo {

namespace {

std::vector<TreeNodeId> selectedNodeIdsForDoc(const GuiDocument* guiDoc)
{
    std::vector<TreeNodeId> nodeIds;
    if (!guiDoc || !guiDoc->guiApplication())
        return nodeIds;

    const DocumentPtr doc = guiDoc->document();
    for (const ApplicationItem& item : guiDoc->guiApplication()->selectionModel()->selectedItems()) {
        if (item.isDocumentTreeNode() && item.document() == doc)
            nodeIds.push_back(item.documentTreeNode().id());
    }
    return nodeIds;
}

QString sanitizeFileStem(const QString& raw)
{
    QString out;
    out.reserve(raw.size());
    for (QChar ch : raw) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-'))
            out.append(ch);
        else if (ch.isSpace())
            out.append(QLatin1Char('_'));
    }
    if (out.isEmpty())
        out = QStringLiteral("part");
    return out;
}

QString suggestBaseName(const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds)
{
    if (!doc.IsNull()) {
        if (nodeIds.size() == 1) {
            const TDF_Label lbl = doc->modelTreeNodeLabel(nodeIds.front());
            const QString nodeName = to_QString(CafUtils::labelAttrStdName(lbl)).trimmed();
            if (!nodeName.isEmpty())
                return sanitizeFileStem(nodeName);
        }
        const QString docName = to_QString(doc->name()).trimmed();
        if (!docName.isEmpty())
            return sanitizeFileStem(QFileInfo(docName).completeBaseName().isEmpty() ? docName : QFileInfo(docName).completeBaseName());
    }
    return QStringLiteral("part");
}

FilePath makeUniqueTempFile(const QString& subFolder, const QString& baseStem, const QString& extWithDot)
{
    const QString dirPath = QDir(QDir::tempPath()).filePath(subFolder);
    QDir().mkpath(dirPath);
    const qint64 ts = QDateTime::currentMSecsSinceEpoch();
    const QString fileName = QStringLiteral("%1_%2%3").arg(sanitizeFileStem(baseStem)).arg(ts).arg(extWithDot);
    return filepathFrom(QDir(dirPath).filePath(fileName));
}

bool isCadNativeFileForSolidWorks(const FilePath& fp)
{
    if (fp.empty() || !filepathExists(fp))
        return false;

    const QString ext = filepathTo<QString>(fp.extension()).toLower();
    return ext == QStringLiteral(".step")
        || ext == QStringLiteral(".stp")
        || ext == QStringLiteral(".iges")
        || ext == QStringLiteral(".igs")
        || ext == QStringLiteral(".brep")
        || ext == QStringLiteral(".brp")
        || ext == QStringLiteral(".sldprt")
        || ext == QStringLiteral(".sldasm");
}

bool isSoleDocumentRootSelection(const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds)
{
    if (doc.IsNull() || nodeIds.size() != 1)
        return false;

    const auto roots = doc->allEntityNodeIds();
    return roots.size() == 1 && roots.front() == nodeIds.front();
}

void reportMissingExecutable(
    QWidget* parent,
    const QString& toolName,
    const std::function<void()>& openOptionsCallback
)
{
    const QString msg = ExternalTools::tr(
        "%1 executable was not found.\n"
        "Please configure its path in Tools -> Options -> External Tools."
    ).arg(toolName);

    auto* box = new QMessageBox(
        QMessageBox::Warning,
        ExternalTools::tr("External Tool Not Found"),
        msg,
        QMessageBox::NoButton,
        parent
    );
    QPushButton* btnOptions = nullptr;
    if (openOptionsCallback)
        btnOptions = box->addButton(ExternalTools::tr("Open Options..."), QMessageBox::ActionRole);

    box->addButton(QMessageBox::Close);
    if (btnOptions) {
        QObject::connect(btnOptions, &QPushButton::clicked, box, [openOptionsCallback] {
            openOptionsCallback();
        });
    }
    QtWidgetsUtils::asyncDialogExec(box);
}

QWidget* parentWidgetFrom(IAppContext* context)
{
    return context ? context->widgetMain() : nullptr;
}

} // namespace

bool ExternalTools::exportNodesToStep(
    const DocumentPtr& doc,
    gsl::span<const TreeNodeId> nodeIds,
    const FilePath& targetFile
)
{
    if (doc.IsNull() || targetFile.empty())
        return false;

    std::vector<ApplicationItem> items;
    if (nodeIds.empty()) {
        items.emplace_back(doc);
    }
    else {
        items.reserve(nodeIds.size());
        for (TreeNodeId id : nodeIds) {
            if (id != 0)
                items.emplace_back(DocumentTreeNode{ doc, id });
        }
    }

    if (items.empty())
        return false;

    IO::OccStepWriter writer;
    writer.parameters().schema = IO::OccStepWriter::Schema::AP214_IS;
    writer.parameters().lengthUnit = IO::OccCommon::LengthUnit::Millimeter;
    writer.parameters().writeParametricCurves = true;
    if (!writer.transfer(items, nullptr))
        return false;

    return writer.writeFile(targetFile, nullptr);
}

bool ExternalTools::exportShapeToHighPrecisionStl(
    const TopoDS_Shape& worldShape,
    const FilePath& targetFile,
    double linearDeflectionMm,
    double angularDeflectionDeg
)
{
    if (worldShape.IsNull() || targetFile.empty())
        return false;

    // Copy shape so live viewer triangulation is untouched
    BRepBuilderAPI_Copy copier(worldShape, Standard_True/*copyGeom*/, Standard_False/*copyMesh*/);
    if (!copier.IsDone())
        return false;

    TopoDS_Shape shapeCopy = copier.Shape();
    if (shapeCopy.IsNull())
        return false;

    Bnd_Box bndBox;
    BRepBndLib::AddOptimal(shapeCopy, bndBox, Standard_False, Standard_False);
    double effectiveDeflection = linearDeflectionMm;
    if (!bndBox.IsVoid()) {
        const auto coords = BndBoxCoords::get(bndBox);
        const double maxDim = std::max({
            coords.xmax - coords.xmin,
            coords.ymax - coords.ymin,
            coords.zmax - coords.zmin
        });
        if (maxDim > 0.0)
            effectiveDeflection = std::clamp(linearDeflectionMm, maxDim * 1e-5, std::max(linearDeflectionMm, maxDim * 0.02));
    }

    OccBRepMeshParameters meshParams;
    meshParams.Deflection = effectiveDeflection;
    meshParams.Angle = MathUtils::degreeToRadian(angularDeflectionDeg);
    meshParams.Relative = Standard_False;
    meshParams.InParallel = Standard_True;
    meshParams.MinSize = std::max(1e-4, effectiveDeflection * 0.1);

    BRepMesh_IncrementalMesh mesher(shapeCopy, meshParams);
    if (!mesher.IsDone())
        return false;

    StlAPI_Writer stlWriter;
    stlWriter.ASCIIMode() = Standard_False; // Binary STL
    return stlWriter.Write(shapeCopy, targetFile.u8string().c_str()) == Standard_True;
}

ExternalToolResult ExternalTools::openInSolidWorks(
    IAppContext* context,
    GuiDocument* guiDoc,
    const FilePath& configuredExePath,
    const std::function<void()>& openOptionsCallback
)
{
    QWidget* parent = parentWidgetFrom(context);
    if (!guiDoc || guiDoc->document().IsNull())
        return { false, tr("No active document."), {}, {} };

    const FilePath exe = resolveExecutablePath(configuredExePath, [] {
        return detectSolidWorksExecutable();
    });
    if (exe.empty()) {
        reportMissingExecutable(parent, tr("SolidWorks"), openOptionsCallback);
        return { false, tr("SolidWorks executable not found."), {}, {} };
    }

    const DocumentPtr doc = guiDoc->document();
    const std::vector<TreeNodeId> selectedNodes = selectedNodeIdsForDoc(guiDoc);
    FilePath fileToOpen;

    const bool useSelectedSubParts = !selectedNodes.empty() && !isSoleDocumentRootSelection(doc, selectedNodes);
    if (useSelectedSubParts) {
        fileToOpen = makeUniqueTempFile(
            QStringLiteral("mayo_solidworks"),
            suggestBaseName(doc, selectedNodes),
            QStringLiteral(".step")
        );
        if (!exportNodesToStep(doc, selectedNodes, fileToOpen)) {
            const QString err = tr("Failed to export selected part(s) to temporary STEP file.");
            QtWidgetsUtils::asyncMsgBoxCritical(parent, tr("Export Error"), err);
            return { false, err, {}, exe };
        }
    }
    else if (isCadNativeFileForSolidWorks(doc->filePath())) {
        fileToOpen = doc->filePath();
    }
    else {
        fileToOpen = makeUniqueTempFile(
            QStringLiteral("mayo_solidworks"),
            suggestBaseName(doc, {}),
            QStringLiteral(".step")
        );
        if (!exportNodesToStep(doc, {}, fileToOpen)) {
            const QString err = tr("Failed to export document to temporary STEP file.");
            QtWidgetsUtils::asyncMsgBoxCritical(parent, tr("Export Error"), err);
            return { false, err, {}, exe };
        }
    }

    const QString nativeExe = QDir::toNativeSeparators(filepathTo<QString>(exe));
    const QString nativeArg = QDir::toNativeSeparators(filepathTo<QString>(fileToOpen));
    if (!QProcess::startDetached(nativeExe, { nativeArg })) {
        const QString err = tr("Failed to launch SolidWorks (%1).").arg(nativeExe);
        QtWidgetsUtils::asyncMsgBoxCritical(parent, tr("Launch Error"), err);
        return { false, err, fileToOpen, exe };
    }

    return { true, tr("Launched SolidWorks."), fileToOpen, exe };
}

ExternalToolResult ExternalTools::exportSelectedPartsStep(IAppContext* context, GuiDocument* guiDoc)
{
    QWidget* parent = parentWidgetFrom(context);
    if (!guiDoc || guiDoc->document().IsNull())
        return { false, tr("No active document."), {}, {} };

    const DocumentPtr doc = guiDoc->document();
    std::vector<TreeNodeId> nodeIds = selectedNodeIdsForDoc(guiDoc);
    if (nodeIds.empty()) {
        for (TreeNodeId id : doc->allEntityNodeIds())
            nodeIds.push_back(id);
    }
    if (nodeIds.empty()) {
        const QString msg = tr("No part or geometry available to export.");
        QtWidgetsUtils::asyncMsgBoxWarning(parent, tr("Export STEP"), msg);
        return { false, msg, {}, {} };
    }

    auto appModule = AppModule::get();
    const FilePath lastDir = appModule->properties()->lastOpenDir.value();
    const QString baseName = suggestBaseName(doc, nodeIds);
    const QString initialPath = !lastDir.empty()
        ? QDir(filepathTo<QString>(lastDir)).filePath(baseName + QStringLiteral(".step"))
        : baseName + QStringLiteral(".step");

    const QString chosen = QFileDialog::getSaveFileName(
        parent,
        tr("Export Part as STEP"),
        initialPath,
        tr("STEP files (*.step *.stp)")
    );
    if (chosen.isEmpty())
        return { false, {}, {}, {} };

    const FilePath targetFile = filepathFrom(chosen);
    appModule->properties()->lastOpenDir.setValue(targetFile.parent_path());

    if (!exportNodesToStep(doc, nodeIds, targetFile)) {
        const QString err = tr("Failed to export STEP file '%1'.").arg(chosen);
        QtWidgetsUtils::asyncMsgBoxCritical(parent, tr("Export STEP"), err);
        return { false, err, targetFile, {} };
    }

    appModule->emitInfo(to_stdString(tr("Exported STEP: %1").arg(chosen)));
    return { true, tr("Exported STEP successfully."), targetFile, {} };
}

ExternalToolResult ExternalTools::exportSelectedPartsHighPrecisionStl(IAppContext* context, GuiDocument* guiDoc)
{
    QWidget* parent = parentWidgetFrom(context);
    if (!guiDoc || guiDoc->document().IsNull())
        return { false, tr("No active document."), {}, {} };

    const DocumentPtr doc = guiDoc->document();
    std::vector<TreeNodeId> nodeIds = selectedNodeIdsForDoc(guiDoc);
    if (nodeIds.empty()) {
        for (TreeNodeId id : doc->allEntityNodeIds())
            nodeIds.push_back(id);
    }

    const TopoDS_Shape worldShape = BRepMassProperties::worldShapeForNodes(doc, nodeIds);
    if (worldShape.IsNull()) {
        const QString msg = tr("Selected item contains no BRep geometry to export as STL.");
        QtWidgetsUtils::asyncMsgBoxWarning(parent, tr("Export High-Precision STL"), msg);
        return { false, msg, {}, {} };
    }

    auto appModule = AppModule::get();
    const FilePath lastDir = appModule->properties()->lastOpenDir.value();
    const QString baseName = suggestBaseName(doc, nodeIds);
    const QString initialPath = !lastDir.empty()
        ? QDir(filepathTo<QString>(lastDir)).filePath(baseName + QStringLiteral(".stl"))
        : baseName + QStringLiteral(".stl");

    const QString chosen = QFileDialog::getSaveFileName(
        parent,
        tr("Export Part as High-Precision STL"),
        initialPath,
        tr("STL files (*.stl)")
    );
    if (chosen.isEmpty())
        return { false, {}, {}, {} };

    const FilePath targetFile = filepathFrom(chosen);
    appModule->properties()->lastOpenDir.setValue(targetFile.parent_path());

    if (!exportShapeToHighPrecisionStl(worldShape, targetFile)) {
        const QString err = tr("Failed to export STL file '%1'.").arg(chosen);
        QtWidgetsUtils::asyncMsgBoxCritical(parent, tr("Export High-Precision STL"), err);
        return { false, err, targetFile, {} };
    }

    appModule->emitInfo(to_stdString(tr("Exported High-Precision STL: %1").arg(chosen)));
    return { true, tr("Exported STL successfully."), targetFile, {} };
}

ExternalToolResult ExternalTools::sendToBambuStudio(
    IAppContext* context,
    GuiDocument* guiDoc,
    const FilePath& configuredExePath,
    const std::function<void()>& openOptionsCallback
)
{
    QWidget* parent = parentWidgetFrom(context);
    if (!guiDoc || guiDoc->document().IsNull())
        return { false, tr("No active document."), {}, {} };

    const FilePath exe = resolveExecutablePath(configuredExePath, [] {
        return detectBambuStudioExecutable();
    });
    if (exe.empty()) {
        reportMissingExecutable(parent, tr("Bambu Studio"), openOptionsCallback);
        return { false, tr("Bambu Studio executable not found."), {}, {} };
    }

    const DocumentPtr doc = guiDoc->document();
    std::vector<TreeNodeId> nodeIds = selectedNodeIdsForDoc(guiDoc);
    if (nodeIds.empty()) {
        for (TreeNodeId id : doc->allEntityNodeIds()) {
            if (guiDoc->nodeVisibleState(id) != CheckState::Off)
                nodeIds.push_back(id);
        }
        if (nodeIds.empty()) {
            for (TreeNodeId id : doc->allEntityNodeIds())
                nodeIds.push_back(id);
        }
    }

    const TopoDS_Shape worldShape = BRepMassProperties::worldShapeForNodes(doc, nodeIds);
    if (worldShape.IsNull()) {
        const QString msg = tr("No BRep geometry available to send to Bambu Studio.");
        QtWidgetsUtils::asyncMsgBoxWarning(parent, tr("Send to Bambu Studio"), msg);
        return { false, msg, {}, exe };
    }

    const FilePath tempStl = makeUniqueTempFile(
        QStringLiteral("mayo_bambu"),
        suggestBaseName(doc, nodeIds),
        QStringLiteral(".stl")
    );
    if (!exportShapeToHighPrecisionStl(worldShape, tempStl)) {
        const QString err = tr("Failed to mesh/export geometry to temporary STL file.");
        QtWidgetsUtils::asyncMsgBoxCritical(parent, tr("Send to Bambu Studio"), err);
        return { false, err, tempStl, exe };
    }

    const QString nativeExe = QDir::toNativeSeparators(filepathTo<QString>(exe));
    const QString nativeArg = QDir::toNativeSeparators(filepathTo<QString>(tempStl));
    if (!QProcess::startDetached(nativeExe, { nativeArg })) {
        const QString err = tr("Failed to launch Bambu Studio (%1).").arg(nativeExe);
        QtWidgetsUtils::asyncMsgBoxCritical(parent, tr("Launch Error"), err);
        return { false, err, tempStl, exe };
    }

    return { true, tr("Sent to Bambu Studio."), tempStl, exe };
}

} // namespace Mayo
