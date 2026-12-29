/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "dialog_geometry_diff.h"

#include "app_module.h"
#include "../base/application.h"
#include "../base/application_item.h"
#include "../base/application_item_selection_model.h"
#include "../base/caf_utils.h"
#include "../base/document.h"
#include "../base/filepath.h"
#include "../base/io_system.h"
#include "../base/messenger.h"
#include "../base/task_manager.h"
#include "../base/tkernel_utils.h"
#include "../graphics/graphics_scene.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../measure/measure_mass_properties.h"
#include "../qtcommon/filepath_conv.h"
#include "../qtcommon/qstring_conv.h"

#include <AIS_DisplayMode.hxx>
#include <AIS_Shape.hxx>
#include <Quantity_NameOfColor.hxx>

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtGui/QCloseEvent>
#include <QtGui/QFontDatabase>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QRadioButton>
#include <QtWidgets/QVBoxLayout>

#include <gsl/util>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace Mayo {

namespace {

QLabel* makeValueLabel(QWidget* parent, const QFont& monoFont)
{
    auto* lbl = new QLabel(parent);
    lbl->setFont(monoFont);
    lbl->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    return lbl;
}

QString formatVolumeMm3(double volMm3)
{
    return QStringLiteral("%1 mm³ (%2 cm³)")
        .arg(volMm3, 0, 'f', 3)
        .arg(volMm3 / 1000.0, 0, 'f', 4);
}

QString formatSignedVolumeMm3(double volMm3)
{
    if (std::abs(volMm3) < 1e-9)
        volMm3 = 0.0;

    const QString sign = (volMm3 > 0.0) ? QStringLiteral("+") : QString();
    return QStringLiteral("%1%2 mm³ (%1%3 cm³)")
        .arg(sign)
        .arg(volMm3, 0, 'f', 3)
        .arg(volMm3 / 1000.0, 0, 'f', 4);
}

std::vector<TreeNodeId> selectedPartNodesForDoc(const GuiDocument* guiDoc)
{
    std::vector<TreeNodeId> nodes;
    if (!guiDoc || guiDoc->document().IsNull())
        return nodes;

    if (!guiDoc->guiApplication() || !guiDoc->guiApplication()->selectionModel())
        return nodes;

    const DocumentPtr doc = guiDoc->document();
    for (const ApplicationItem& item : guiDoc->guiApplication()->selectionModel()->selectedItems()) {
        if (item.isDocumentTreeNode() && item.document() == doc)
            nodes.push_back(item.documentTreeNode().id());
    }
    return nodes;
}

QString nodeDisplayName(const DocumentPtr& doc, TreeNodeId nodeId)
{
    if (doc.IsNull() || nodeId == 0)
        return {};

    const QString name = to_QString(CafUtils::labelAttrStdName(doc->modelTreeNodeLabel(nodeId))).trimmed();
    return name.isEmpty() ? QStringLiteral("#%1").arg(nodeId) : name;
}

TopoDS_Shape loadExternalShape(
    const FilePath& filepath,
    TaskProgress* progress,
    QString* outError
)
{
    auto appModule = AppModule::get();
    if (!appModule || !appModule->ioSystem()) {
        if (outError)
            *outError = DialogGeometryDiff::tr("IO system is not available.");
        return {};
    }

    // Use a dedicated temporary Application so importing/closing never alters the GUI document list or model tree
    auto tempApp = makeOccHandle<Application>();
    if (appModule->application())
        tempApp->setAutoExpandCompoundToAssembly(appModule->application()->autoExpandCompoundToAssembly());

    DocumentPtr tempDoc = tempApp->newDocument();
    if (tempDoc.IsNull()) {
        if (outError)
            *outError = DialogGeometryDiff::tr("Failed to create temporary document.");
        return {};
    }

    auto closeGuard = gsl::finally([&] {
        tempApp->closeDocument(tempDoc);
    });

    MessageCollecter msgCollect;
    const bool okImport =
        appModule->ioSystem()->importInDocument()
            .targetDocument(tempDoc)
            .withFilepath(filepath)
            .withParametersProvider(appModule)
            .withMessenger(&msgCollect)
            .withTaskProgress(progress)
        .execute();

    if (TaskProgress::isAbortRequested(progress))
        return {};

    if (!okImport || tempDoc->entityCount() == 0) {
        if (outError) {
            const std::string errStr = msgCollect.asString("; ", MessageType::Error);
            *outError = errStr.empty()
                ? DialogGeometryDiff::tr("Failed to import CAD file: %1").arg(filepathTo<QString>(filepath))
                : DialogGeometryDiff::tr("Failed to import CAD file: %1").arg(to_QString(errStr));
        }
        return {};
    }

    const TopoDS_Shape shape = GeometryDiff::shapeForDocument(tempDoc);
    if (shape.IsNull() && outError)
        *outError = DialogGeometryDiff::tr("External CAD file contains no BRep geometry.");

    return shape;
}

} // namespace

DialogGeometryDiff::DialogGeometryDiff(
    GuiDocument* guiDoc,
    TaskManager* taskMgr,
    QWidget* parent
)
    : QDialog(parent),
      m_guiDoc(guiDoc),
      m_taskMgr(taskMgr)
{
    this->setWindowTitle(tr("Geometry Diff (3D Revision Compare)"));
    this->setMinimumWidth(540);
    this->resize(580, 480);

    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    auto* mainLayout = new QVBoxLayout(this);

    // Compare Mode group
    auto* grpMode = new QGroupBox(tr("Comparison Mode"), this);
    auto* layoutMode = new QVBoxLayout(grpMode);

    m_radioExternalFile = new QRadioButton(tr("Compare active model with external CAD file..."), grpMode);
    layoutMode->addWidget(m_radioExternalFile);

    auto* layoutFileRow = new QHBoxLayout;
    layoutFileRow->setContentsMargins(20, 0, 0, 0);
    m_editExternalPath = new QLineEdit(grpMode);
    m_editExternalPath->setPlaceholderText(tr("Select STEP, IGES, or BREP revision file..."));
    m_btnBrowse = new QPushButton(tr("..."), grpMode);
    m_btnBrowse->setFixedWidth(36);
    m_btnBrowse->setToolTip(tr("Browse CAD file"));
    layoutFileRow->addWidget(m_editExternalPath, 1);
    layoutFileRow->addWidget(m_btnBrowse);
    layoutMode->addLayout(layoutFileRow);

    m_radioSelectedParts = new QRadioButton(tr("Compare two selected parts in active assembly"), grpMode);
    layoutMode->addWidget(m_radioSelectedParts);

    m_labelSelectedPartsHint = new QLabel(grpMode);
    m_labelSelectedPartsHint->setContentsMargins(20, 0, 0, 0);
    m_labelSelectedPartsHint->setWordWrap(true);
    layoutMode->addWidget(m_labelSelectedPartsHint);

    auto* layoutRunRow = new QHBoxLayout;
    layoutRunRow->addStretch(1);
    m_btnRun = new QPushButton(tr("Run Diff"), grpMode);
    m_btnCancel = new QPushButton(tr("Cancel"), grpMode);
    m_btnCancel->setVisible(false);
    m_btnCancel->setEnabled(false);
    layoutRunRow->addWidget(m_btnRun);
    layoutRunRow->addWidget(m_btnCancel);
    layoutMode->addLayout(layoutRunRow);
    mainLayout->addWidget(grpMode);

    // Progress & Status
    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(false);
    mainLayout->addWidget(m_progressBar);

    m_labelStatus = new QLabel(tr("Ready."), this);
    m_labelStatus->setWordWrap(true);
    mainLayout->addWidget(m_labelStatus);

    // Diff Summary group
    auto* grpSummary = new QGroupBox(tr("Comparison Summary"), this);
    auto* formSummary = new QFormLayout(grpSummary);

    m_labelIdentical = makeValueLabel(grpSummary, monoFont);
    m_labelBaseVolume = makeValueLabel(grpSummary, monoFont);
    m_labelTargetVolume = makeValueLabel(grpSummary, monoFont);
    m_labelAddedVolume = makeValueLabel(grpSummary, monoFont);
    m_labelRemovedVolume = makeValueLabel(grpSummary, monoFont);
    m_labelNetDelta = makeValueLabel(grpSummary, monoFont);
    m_labelCentroidShift = makeValueLabel(grpSummary, monoFont);

    formSummary->addRow(tr("Status:"), m_labelIdentical);
    formSummary->addRow(tr("Base Volume:"), m_labelBaseVolume);
    formSummary->addRow(tr("Target Volume:"), m_labelTargetVolume);
    formSummary->addRow(tr("Added Volume (Green):"), m_labelAddedVolume);
    formSummary->addRow(tr("Removed Volume (Red):"), m_labelRemovedVolume);
    formSummary->addRow(tr("Net Delta:"), m_labelNetDelta);
    formSummary->addRow(tr("Centroid Shift:"), m_labelCentroidShift);
    mainLayout->addWidget(grpSummary);

    // Layer visibility controls
    auto* grpLayers = new QGroupBox(tr("Overlay Layers"), this);
    auto* layoutLayers = new QHBoxLayout(grpLayers);
    m_checkShowAdded = new QCheckBox(tr("Show Added (Green)"), grpLayers);
    m_checkShowRemoved = new QCheckBox(tr("Show Removed (Red)"), grpLayers);
    m_checkShowUnchanged = new QCheckBox(tr("Show Unchanged (Translucent Gray)"), grpLayers);
    m_checkShowAdded->setChecked(true);
    m_checkShowRemoved->setChecked(true);
    m_checkShowUnchanged->setChecked(true);
    layoutLayers->addWidget(m_checkShowAdded);
    layoutLayers->addWidget(m_checkShowRemoved);
    layoutLayers->addWidget(m_checkShowUnchanged);
    mainLayout->addWidget(grpLayers);

    // Bottom buttons
    auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_btnClearDiff = btnBox->addButton(tr("Clear Diff"), QDialogButtonBox::ActionRole);
    m_btnClearDiff->setEnabled(false);
    mainLayout->addWidget(btnBox);

    // Signal connections
    QObject::connect(m_radioExternalFile, &QRadioButton::toggled, this, &DialogGeometryDiff::updateModeUi);
    QObject::connect(m_radioSelectedParts, &QRadioButton::toggled, this, &DialogGeometryDiff::updateModeUi);
    QObject::connect(m_btnBrowse, &QPushButton::clicked, this, &DialogGeometryDiff::browseExternalFile);
    QObject::connect(m_btnRun, &QPushButton::clicked, this, &DialogGeometryDiff::runDiff);
    QObject::connect(m_btnCancel, &QPushButton::clicked, this, [this] {
        this->cancelDiff(true);
    });
    QObject::connect(m_checkShowAdded, &QCheckBox::toggled, this, &DialogGeometryDiff::updateOverlayVisibility);
    QObject::connect(m_checkShowRemoved, &QCheckBox::toggled, this, &DialogGeometryDiff::updateOverlayVisibility);
    QObject::connect(m_checkShowUnchanged, &QCheckBox::toggled, this, &DialogGeometryDiff::updateOverlayVisibility);
    QObject::connect(m_btnClearDiff, &QPushButton::clicked, this, &DialogGeometryDiff::clearDiff);
    QObject::connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::close);

    // Default compare mode based on current selection
    const std::vector<TreeNodeId> initialSel = selectedPartNodesForDoc(m_guiDoc);
    if (initialSel.size() >= 2)
        m_radioSelectedParts->setChecked(true);
    else
        m_radioExternalFile->setChecked(true);

    if (m_guiDoc) {
        if (m_guiDoc->guiApplication()) {
            m_connGuiDocErased = m_guiDoc->guiApplication()->signalGuiDocumentErased.connectSlot(
                [this](GuiDocument* erased) {
                    if (erased == m_guiDoc) {
                        this->cancelDiff(false);
                        m_aisAdded.Nullify();
                        m_aisRemoved.Nullify();
                        m_aisUnchanged.Nullify();
                        m_savedNodeVisibility.clear();
                        m_hasSavedVisibility = false;
                        if (m_btnClearDiff)
                            m_btnClearDiff->setEnabled(false);
                        m_guiDoc = nullptr;
                    }
                }
            );
            if (m_guiDoc->guiApplication()->selectionModel()) {
                m_connSelectionChanged = m_guiDoc->guiApplication()->selectionModel()->signalChanged.connectSlot(
                    [this](gsl::span<const ApplicationItem>, gsl::span<const ApplicationItem>) {
                        this->updateSelectionHint();
                    }
                );
            }
        }
        if (!m_guiDoc->document().IsNull()) {
            m_connEntityDestroyed = m_guiDoc->document()->signalEntityAboutToBeDestroyed.connectSlot(
                [this](TreeNodeId) {
                    this->clearDiff();
                }
            );
        }
    }

    this->updateModeUi();
    this->updateSelectionHint();
    this->updateSummaryLabels();
}

DialogGeometryDiff::~DialogGeometryDiff()
{
    this->cancelDiff(false);
    this->clearDiff();
    m_connTaskProgress.disconnect();
    m_connTaskStep.disconnect();
    m_connTaskEnded.disconnect();
    m_connSelectionChanged.disconnect();
    m_connGuiDocErased.disconnect();
    m_connEntityDestroyed.disconnect();
}

void DialogGeometryDiff::closeEvent(QCloseEvent* event)
{
    this->cancelDiff(false);
    this->clearDiff();
    QDialog::closeEvent(event);
}

void DialogGeometryDiff::updateModeUi()
{
    const bool externalMode = m_radioExternalFile->isChecked();
    m_editExternalPath->setEnabled(externalMode);
    m_btnBrowse->setEnabled(externalMode);
    m_labelSelectedPartsHint->setEnabled(!externalMode);
}

void DialogGeometryDiff::updateSelectionHint()
{
    if (!m_labelSelectedPartsHint)
        return;

    if (!m_guiDoc || m_guiDoc->document().IsNull()) {
        m_labelSelectedPartsHint->setText(tr("No active document."));
        return;
    }

    const std::vector<TreeNodeId> sel = selectedPartNodesForDoc(m_guiDoc);
    if (sel.size() < 2) {
        m_labelSelectedPartsHint->setText(
            tr("Select 2 parts in the 3D view or model tree (currently selected: %1).").arg(sel.size())
        );
    }
    else {
        const DocumentPtr doc = m_guiDoc->document();
        const QString nameBase = nodeDisplayName(doc, sel[0]);
        const QString nameTarget = nodeDisplayName(doc, sel[1]);
        m_labelSelectedPartsHint->setText(
            tr("Base: %1   |   Target: %2").arg(nameBase, nameTarget)
        );
    }
}

void DialogGeometryDiff::browseExternalFile()
{
    const FilePath lastDir = AppModule::get()->properties()->lastOpenDir.value();
    const QString initialDir = !lastDir.empty() ? filepathTo<QString>(lastDir) : QString();
    const QString filter = tr(
        "CAD Files (*.step *.stp *.iges *.igs *.brep *.brp);;"
        "STEP Files (*.step *.stp);;"
        "IGES Files (*.iges *.igs);;"
        "BREP Files (*.brep *.brp);;"
        "All Files (*.*)"
    );
    const QString chosen = QFileDialog::getOpenFileName(
        this,
        tr("Select Revision CAD File to Compare"),
        initialDir,
        filter
    );
    if (chosen.isEmpty())
        return;

    m_editExternalPath->setText(QDir::toNativeSeparators(chosen));
    m_radioExternalFile->setChecked(true);
    AppModule::get()->properties()->lastOpenDir.setValue(filepathFrom(chosen).parent_path());
}

void DialogGeometryDiff::cancelDiff(bool updateStatus)
{
    const bool wasRunning = (m_activeTaskId != 0);
    m_connTaskProgress.disconnect();
    m_connTaskStep.disconnect();
    m_connTaskEnded.disconnect();
    if (m_taskMgr && m_activeTaskId != 0) {
        m_taskMgr->requestAbort(m_activeTaskId);
        m_activeTaskId = 0;
    }

    m_progressBar->setVisible(false);
    m_progressBar->setValue(0);
    m_btnRun->setEnabled(true);
    if (m_btnCancel) {
        m_btnCancel->setEnabled(false);
        m_btnCancel->setVisible(false);
    }

    if (updateStatus && wasRunning)
        m_labelStatus->setText(tr("Geometry diff cancelled."));
}

void DialogGeometryDiff::clearDiff()
{
    if (m_guiDoc) {
        GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
        if (gfxScene) {
            if (!m_aisAdded.IsNull())
                gfxScene->eraseObject(m_aisAdded);
            if (!m_aisRemoved.IsNull())
                gfxScene->eraseObject(m_aisRemoved);
            if (!m_aisUnchanged.IsNull())
                gfxScene->eraseObject(m_aisUnchanged);
        }
    }

    m_aisAdded.Nullify();
    m_aisRemoved.Nullify();
    m_aisUnchanged.Nullify();

    this->restoreOriginalVisibility();

    if (m_guiDoc && m_guiDoc->graphicsScene())
        m_guiDoc->graphicsScene()->redraw();

    if (m_btnClearDiff)
        m_btnClearDiff->setEnabled(false);
}

void DialogGeometryDiff::restoreOriginalVisibility()
{
    if (!m_hasSavedVisibility)
        return;

    if (m_guiDoc && !m_guiDoc->document().IsNull()) {
        for (const auto& [nodeId, state] : m_savedNodeVisibility)
            m_guiDoc->setNodeVisible(nodeId, state == CheckState::On);
    }

    m_savedNodeVisibility.clear();
    m_hasSavedVisibility = false;
}

void DialogGeometryDiff::runDiff()
{
    this->cancelDiff(false);
    this->clearDiff();
    m_result = GeometryDiffResult{};
    this->updateSummaryLabels();

    if (!m_guiDoc || m_guiDoc->document().IsNull()) {
        m_labelStatus->setText(tr("No active document."));
        return;
    }

    const DocumentPtr doc = m_guiDoc->document();
    TopoDS_Shape baseShape;
    TopoDS_Shape targetShape;
    FilePath externalFilePath;
    const bool externalMode = m_radioExternalFile->isChecked();

    if (externalMode) {
        const QString pathText = m_editExternalPath->text().trimmed();
        if (pathText.isEmpty()) {
            m_labelStatus->setText(tr("Please select an external CAD file to compare."));
            return;
        }
        if (!QFileInfo::exists(pathText)) {
            m_labelStatus->setText(tr("File does not exist: %1").arg(pathText));
            return;
        }

        externalFilePath = filepathFrom(pathText);

        std::vector<TreeNodeId> rootIds;
        for (TreeNodeId rootId : doc->allEntityNodeIds()) {
            if (m_guiDoc->nodeVisibleState(rootId) != CheckState::Off)
                rootIds.push_back(rootId);
        }
        if (rootIds.empty()) {
            for (TreeNodeId rootId : doc->allEntityNodeIds())
                rootIds.push_back(rootId);
        }

        baseShape = GeometryDiff::shapeForDocument(doc, rootIds);
        if (baseShape.IsNull()) {
            m_labelStatus->setText(tr("Active model contains no BRep solid geometry."));
            return;
        }
    }
    else {
        const std::vector<TreeNodeId> selNodes = selectedPartNodesForDoc(m_guiDoc);
        if (selNodes.size() < 2) {
            m_labelStatus->setText(tr("Please select at least 2 parts in the active assembly."));
            return;
        }

        baseShape = BRepMassProperties::worldShapeForNode(doc, selNodes[0]);
        targetShape = BRepMassProperties::worldShapeForNode(doc, selNodes[1]);
        if (baseShape.IsNull() || targetShape.IsNull()) {
            m_labelStatus->setText(tr("Both selected parts must contain valid BRep geometry."));
            return;
        }
    }

    if (!m_taskMgr) {
        m_labelStatus->setText(tr("Computing geometry diff..."));
        QString errMsg;
        if (externalMode)
            targetShape = loadExternalShape(externalFilePath, nullptr, &errMsg);

        GeometryDiffResult syncResult;
        if (errMsg.isEmpty() && !targetShape.IsNull())
            syncResult = GeometryDiff::compare(baseShape, targetShape, 1e-4, nullptr);

        this->onDiffFinished(std::move(syncResult), errMsg);
        return;
    }

    m_btnRun->setEnabled(false);
    m_btnCancel->setVisible(true);
    m_btnCancel->setEnabled(true);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    m_labelStatus->setText(externalMode
        ? tr("Loading external CAD file and comparing geometry...")
        : tr("Comparing selected parts..."));

    auto sharedResult = std::make_shared<GeometryDiffResult>();
    auto sharedError = std::make_shared<QString>();

    m_activeTaskId = m_taskMgr->newTask(
        [externalMode, externalFilePath, baseShape, targetShape, sharedResult, sharedError](TaskProgress* progress) mutable {
            if (externalMode) {
                TaskProgress loadProg(progress, 25.0, "Loading external CAD file");
                QString errMsg;
                targetShape = loadExternalShape(externalFilePath, &loadProg, &errMsg);
                if (TaskProgress::isAbortRequested(progress))
                    return;

                if (!errMsg.isEmpty() || targetShape.IsNull()) {
                    *sharedError = errMsg.isEmpty()
                        ? DialogGeometryDiff::tr("Failed to load external CAD geometry.")
                        : errMsg;
                    return;
                }

                TaskProgress compareProg(progress, 75.0, "Comparing geometry");
                *sharedResult = GeometryDiff::compare(baseShape, targetShape, 1e-4, &compareProg);
            }
            else {
                *sharedResult = GeometryDiff::compare(baseShape, targetShape, 1e-4, progress);
            }
        }
    );

    const TaskId targetTaskId = m_activeTaskId;
    QPointer<DialogGeometryDiff> self(this);
    m_connTaskProgress = m_taskMgr->signalProgressChanged.connectSlot([self, targetTaskId](TaskId id, double pct) {
        if (id != targetTaskId)
            return;

        const int pctInt = std::clamp(static_cast<int>(pct + 0.5), 0, 100);
        QMetaObject::invokeMethod(self.data(), [self, targetTaskId, pctInt]() {
            if (!self || self->m_activeTaskId != targetTaskId)
                return;

            self->m_progressBar->setValue(pctInt);
        }, Qt::QueuedConnection);
    });
    m_connTaskStep = m_taskMgr->signalProgressStep.connectSlot([self, targetTaskId](TaskId id, const std::string& step) {
        if (id != targetTaskId)
            return;

        const QString stepQStr = to_QString(step);
        QMetaObject::invokeMethod(self.data(), [self, targetTaskId, stepQStr]() {
            if (!self || self->m_activeTaskId != targetTaskId)
                return;

            self->m_labelStatus->setText(tr("Geometry diff (%1)...").arg(stepQStr));
        }, Qt::QueuedConnection);
    });
    m_connTaskEnded = m_taskMgr->signalEnded.connectSlot([self, targetTaskId, sharedResult, sharedError](TaskId endedId) {
        if (endedId != targetTaskId)
            return;

        QMetaObject::invokeMethod(self.data(), [self, targetTaskId, sharedResult, sharedError]() {
            if (!self || self->m_activeTaskId != targetTaskId)
                return;

            self->m_activeTaskId = 0;
            self->m_connTaskProgress.disconnect();
            self->m_connTaskStep.disconnect();
            self->m_connTaskEnded.disconnect();
            self->onDiffFinished(std::move(*sharedResult), *sharedError);
        }, Qt::QueuedConnection);
    });

    m_taskMgr->setTitle(m_activeTaskId, to_stdString(tr("Geometry Diff")));
    m_taskMgr->run(m_activeTaskId);
}

void DialogGeometryDiff::onDiffFinished(GeometryDiffResult result, const QString& errorMsg)
{
    m_progressBar->setVisible(false);
    m_progressBar->setValue(100);
    m_btnRun->setEnabled(true);
    if (m_btnCancel) {
        m_btnCancel->setEnabled(false);
        m_btnCancel->setVisible(false);
    }

    if (!errorMsg.isEmpty()) {
        m_result = GeometryDiffResult{};
        this->updateSummaryLabels();
        m_labelStatus->setText(errorMsg);
        return;
    }

    m_result = std::move(result);
    this->updateSummaryLabels();

    if (!m_result.isValid) {
        m_labelStatus->setText(tr("Comparison failed: both models must contain closed BRep solids."));
        return;
    }

    if (m_result.isIdentical)
        m_labelStatus->setText(tr("Models are geometrically identical within tolerance."));
    else
        m_labelStatus->setText(tr("Geometry differences detected. Toggle overlay layers below to inspect."));

    this->createDiffOverlays();
}

void DialogGeometryDiff::updateSummaryLabels()
{
    if (!m_result.isValid) {
        const QString na = tr("N/A");
        m_labelIdentical->setStyleSheet(QString());
        m_labelIdentical->setText(na);
        m_labelBaseVolume->setText(na);
        m_labelTargetVolume->setText(na);
        m_labelAddedVolume->setText(na);
        m_labelRemovedVolume->setText(na);
        m_labelNetDelta->setText(na);
        m_labelCentroidShift->setText(na);
        return;
    }

    if (m_result.isIdentical) {
        m_labelIdentical->setStyleSheet(QStringLiteral("color: #2e8b57; font-weight: bold;"));
        m_labelIdentical->setText(tr("IDENTICAL"));
    }
    else {
        m_labelIdentical->setStyleSheet(QStringLiteral("color: #d97706; font-weight: bold;"));
        m_labelIdentical->setText(tr("DIFFERENCES FOUND"));
    }

    m_labelBaseVolume->setText(formatVolumeMm3(m_result.baseVolumeMm3));
    m_labelTargetVolume->setText(formatVolumeMm3(m_result.targetVolumeMm3));
    m_labelAddedVolume->setText(formatVolumeMm3(m_result.addedVolumeMm3));
    m_labelRemovedVolume->setText(formatVolumeMm3(m_result.removedVolumeMm3));
    m_labelNetDelta->setText(formatSignedVolumeMm3(m_result.netDeltaVolumeMm3));
    m_labelCentroidShift->setText(QStringLiteral("%1 mm").arg(m_result.centroidShiftMm, 0, 'f', 3));
}

void DialogGeometryDiff::createDiffOverlays()
{
    this->clearDiff();
    if (!m_guiDoc || m_guiDoc->document().IsNull())
        return;

    GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
    if (!gfxScene)
        return;

    // Save original leaf node visibility states and temporarily hide document entities
    const DocumentPtr doc = m_guiDoc->document();
    const Tree<TDF_Label>& modelTree = doc->modelTree();
    m_savedNodeVisibility.clear();
    traverseTree(modelTree, [&](TreeNodeId id) {
        if (modelTree.nodeIsLeaf(id))
            m_savedNodeVisibility.emplace(id, m_guiDoc->nodeVisibleState(id));
    });
    m_hasSavedVisibility = true;

    for (TreeNodeId rootId : modelTree.roots())
        m_guiDoc->setNodeVisible(rootId, false);

    auto fnCreateOverlay = [&](const TopoDS_Shape& shape, Quantity_NameOfColor color, double transp, bool visible) -> GraphicsObjectPtr {
        if (shape.IsNull())
            return {};

        auto ais = makeOccHandle<AIS_Shape>(shape);
        ais->SetColor(color);
        ais->SetTransparency(transp);
        ais->SetDisplayMode(AIS_Shaded);
        gfxScene->addObject(ais, GraphicsScene::AddObjectDisableSelectionMode);
        if (!visible)
            gfxScene->setObjectVisible(ais, false);
        return ais;
    };

    m_aisAdded = fnCreateOverlay(
        m_result.addedShape, Quantity_NOC_GREEN, 0.1, m_checkShowAdded->isChecked()
    );
    m_aisRemoved = fnCreateOverlay(
        m_result.removedShape, Quantity_NOC_RED, 0.1, m_checkShowRemoved->isChecked()
    );
    m_aisUnchanged = fnCreateOverlay(
        m_result.unchangedShape, Quantity_NOC_GRAY60, 0.75, m_checkShowUnchanged->isChecked()
    );

    if (m_btnClearDiff)
        m_btnClearDiff->setEnabled(true);

    gfxScene->redraw();
}

void DialogGeometryDiff::updateOverlayVisibility()
{
    if (!m_guiDoc)
        return;

    GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
    if (!gfxScene)
        return;

    if (!m_aisAdded.IsNull())
        gfxScene->setObjectVisible(m_aisAdded, m_checkShowAdded->isChecked());
    if (!m_aisRemoved.IsNull())
        gfxScene->setObjectVisible(m_aisRemoved, m_checkShowRemoved->isChecked());
    if (!m_aisUnchanged.IsNull())
        gfxScene->setObjectVisible(m_aisUnchanged, m_checkShowUnchanged->isChecked());

    gfxScene->redraw();
}

} // namespace Mayo
