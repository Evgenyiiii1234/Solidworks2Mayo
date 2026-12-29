/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "dialog_interference.h"

#include "../base/application_item.h"
#include "../base/application_item_selection_model.h"
#include "../base/bnd_utils.h"
#include "../base/document.h"
#include "../base/task_manager.h"
#include "../graphics/graphics_scene.h"
#include "../graphics/graphics_utils.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../qtcommon/qstring_conv.h"

#include <AIS_Shape.hxx>

#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QCloseEvent>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QRadioButton>
#include <QtWidgets/QTableWidget>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <memory>

namespace Mayo {

DialogInterference::DialogInterference(
    GuiDocument* guiDoc,
    TaskManager* taskMgr,
    QWidget* parent
)
    : QDialog(parent),
      m_guiDoc(guiDoc),
      m_taskMgr(taskMgr)
{
    this->setWindowTitle(tr("Assembly Interference Detection"));
    this->resize(560, 400);

    auto* mainLayout = new QVBoxLayout(this);

    // Scope & options group
    auto* grpScope = new QGroupBox(tr("Detection Scope"), this);
    auto* layoutScopeOuter = new QVBoxLayout(grpScope);
    auto* layoutScope = new QHBoxLayout;
    m_radioSelected = new QRadioButton(tr("Selected Parts"), grpScope);
    m_radioFullAssembly = new QRadioButton(tr("Full Assembly"), grpScope);
    m_btnRun = new QPushButton(tr("Check Interference"), grpScope);
    m_btnCancel = new QPushButton(tr("Cancel"), grpScope);
    m_btnCancel->setVisible(false);
    m_btnCancel->setEnabled(false);
    layoutScope->addWidget(m_radioSelected);
    layoutScope->addWidget(m_radioFullAssembly);
    layoutScope->addStretch(1);
    layoutScope->addWidget(m_btnRun);
    layoutScope->addWidget(m_btnCancel);
    layoutScopeOuter->addLayout(layoutScope);

    m_checkTranslucent = new QCheckBox(tr("Make interfering parts translucent"), grpScope);
    m_checkTranslucent->setChecked(true);
    layoutScopeOuter->addWidget(m_checkTranslucent);
    mainLayout->addWidget(grpScope);

    // Progress & Status
    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(false);
    mainLayout->addWidget(m_progressBar);

    m_labelStatus = new QLabel(tr("Ready."), this);
    mainLayout->addWidget(m_labelStatus);

    // Results table
    m_tableResults = new QTableWidget(this);
    m_tableResults->setColumnCount(4);
    m_tableResults->setHorizontalHeaderLabels({
        tr("Part A"),
        tr("Part B"),
        tr("Volume (mm³)"),
        tr("Volume (cm³)")
    });
    m_tableResults->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableResults->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableResults->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableResults->horizontalHeader()->setStretchLastSection(true);
    m_tableResults->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tableResults->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    mainLayout->addWidget(m_tableResults, 1);

    // Bottom buttons
    auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_btnClearHighlights = btnBox->addButton(tr("Clear Highlights"), QDialogButtonBox::ActionRole);
    m_btnClearHighlights->setEnabled(false);
    mainLayout->addWidget(btnBox);

    QObject::connect(m_btnRun, &QPushButton::clicked, this, &DialogInterference::runDetection);
    QObject::connect(m_btnCancel, &QPushButton::clicked, this, [this] {
        this->cancelDetection(true);
    });
    QObject::connect(m_checkTranslucent, &QCheckBox::toggled, this, &DialogInterference::onTranslucencyToggled);
    QObject::connect(m_btnClearHighlights, &QPushButton::clicked, this, &DialogInterference::clearHighlights);
    QObject::connect(m_tableResults, &QTableWidget::cellClicked, this, [this](int row, int) {
        this->onResultRowClicked(row);
    });
    QObject::connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::close);

    // Default scope based on current selection
    int selectedPartCount = 0;
    if (m_guiDoc && m_guiDoc->guiApplication() && m_guiDoc->guiApplication()->selectionModel()) {
        const DocumentPtr doc = m_guiDoc->document();
        for (const ApplicationItem& item : m_guiDoc->guiApplication()->selectionModel()->selectedItems()) {
            if (item.isDocumentTreeNode() && item.document() == doc)
                ++selectedPartCount;
        }
    }
    if (selectedPartCount >= 2)
        m_radioSelected->setChecked(true);
    else
        m_radioFullAssembly->setChecked(true);

    if (m_guiDoc) {
        if (m_guiDoc->guiApplication()) {
            m_connGuiDocErased = m_guiDoc->guiApplication()->signalGuiDocumentErased.connectSlot(
                [this](GuiDocument* erased) {
                    if (erased == m_guiDoc) {
                        this->cancelDetection();
                        m_savedPartTransparency.clear();
                        m_overlayObjects.clear();
                        if (m_btnClearHighlights)
                            m_btnClearHighlights->setEnabled(false);
                        m_guiDoc = nullptr;
                    }
                }
            );
        }
        if (!m_guiDoc->document().IsNull()) {
            m_connEntityDestroyed = m_guiDoc->document()->signalEntityAboutToBeDestroyed.connectSlot(
                [this](TreeNodeId) {
                    this->clearHighlights();
                }
            );
        }
    }

    QTimer::singleShot(0, this, &DialogInterference::runDetection);
}

DialogInterference::~DialogInterference()
{
    this->cancelDetection(false);
    this->clearHighlights();
    m_connTaskProgress.disconnect();
    m_connTaskStep.disconnect();
    m_connTaskEnded.disconnect();
    m_connGuiDocErased.disconnect();
    m_connEntityDestroyed.disconnect();
}

void DialogInterference::closeEvent(QCloseEvent* event)
{
    this->cancelDetection(false);
    this->clearHighlights();
    QDialog::closeEvent(event);
}

void DialogInterference::cancelDetection(bool updateStatus)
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
        m_labelStatus->setText(tr("Detection cancelled."));
}

void DialogInterference::clearHighlights()
{
    this->restorePartTranslucency();
    if (m_guiDoc && !m_overlayObjects.empty()) {
        GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
        if (gfxScene) {
            for (const GraphicsObjectPtr& obj : m_overlayObjects)
                gfxScene->eraseObject(obj);
            gfxScene->redraw();
        }
    }
    m_overlayObjects.clear();
    if (m_btnClearHighlights)
        m_btnClearHighlights->setEnabled(false);
}

void DialogInterference::runDetection()
{
    this->cancelDetection();
    this->clearHighlights();
    m_results.clear();
    m_tableResults->setRowCount(0);

    if (!m_guiDoc || m_guiDoc->document().IsNull()) {
        m_labelStatus->setText(tr("No active document."));
        return;
    }

    const DocumentPtr doc = m_guiDoc->document();
    std::vector<TreeNodeId> nodeIds;
    if (m_radioSelected->isChecked()) {
        if (m_guiDoc->guiApplication() && m_guiDoc->guiApplication()->selectionModel()) {
            for (const ApplicationItem& item : m_guiDoc->guiApplication()->selectionModel()->selectedItems()) {
                if (item.isDocumentTreeNode() && item.document() == doc)
                    nodeIds.push_back(item.documentTreeNode().id());
            }
        }
    }
    else {
        for (TreeNodeId rootId : doc->allEntityNodeIds()) {
            if (m_guiDoc->nodeVisibleState(rootId) != CheckState::Off)
                nodeIds.push_back(rootId);
        }
        if (nodeIds.empty()) {
            for (TreeNodeId rootId : doc->allEntityNodeIds())
                nodeIds.push_back(rootId);
        }
    }

    // Collect parts on the UI thread before handing off to worker thread
    std::vector<InterferencePartInput> parts = InterferenceDetector::collectPartsForNodes(doc, nodeIds);
    if (parts.size() < 2) {
        m_labelStatus->setText(tr("At least 2 BRep parts are required for interference detection."));
        return;
    }

    if (!m_taskMgr) {
        m_labelStatus->setText(tr("Checking %1 parts...").arg(parts.size()));
        std::vector<InterferenceResult> syncResults = InterferenceDetector::detect(parts);
        this->onDetectionFinished(std::move(syncResults));
        return;
    }

    m_btnRun->setEnabled(false);
    if (m_btnCancel) {
        m_btnCancel->setVisible(true);
        m_btnCancel->setEnabled(true);
    }
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    m_labelStatus->setText(tr("Checking %1 parts for interference...").arg(parts.size()));

    auto sharedParts = std::make_shared<std::vector<InterferencePartInput>>(std::move(parts));
    auto sharedResults = std::make_shared<std::vector<InterferenceResult>>();

    m_activeTaskId = m_taskMgr->newTask([sharedParts, sharedResults](TaskProgress* progress) {
        *sharedResults = InterferenceDetector::detect(*sharedParts, 1e-4, progress);
    });

    const TaskId targetTaskId = m_activeTaskId;
    QPointer<DialogInterference> self(this);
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

            self->m_labelStatus->setText(tr("Checking interference pairs (%1)...").arg(stepQStr));
        }, Qt::QueuedConnection);
    });
    m_connTaskEnded = m_taskMgr->signalEnded.connectSlot([self, targetTaskId, sharedResults](TaskId endedId) {
        if (endedId != targetTaskId)
            return;

        QMetaObject::invokeMethod(self.data(), [self, targetTaskId, sharedResults]() {
            if (!self || self->m_activeTaskId != targetTaskId)
                return;

            self->m_activeTaskId = 0;
            self->m_connTaskProgress.disconnect();
            self->m_connTaskStep.disconnect();
            self->m_connTaskEnded.disconnect();
            self->onDetectionFinished(std::move(*sharedResults));
        }, Qt::QueuedConnection);
    });

    m_taskMgr->setTitle(m_activeTaskId, to_stdString(tr("Interference Check")));
    m_taskMgr->run(m_activeTaskId);
}

void DialogInterference::onDetectionFinished(std::vector<InterferenceResult> results)
{
    m_progressBar->setVisible(false);
    m_progressBar->setValue(100);
    m_btnRun->setEnabled(true);
    if (m_btnCancel) {
        m_btnCancel->setEnabled(false);
        m_btnCancel->setVisible(false);
    }
    m_results = std::move(results);

    m_tableResults->setRowCount(static_cast<int>(m_results.size()));
    for (int row = 0; row < static_cast<int>(m_results.size()); ++row) {
        const InterferenceResult& res = m_results[static_cast<size_t>(row)];
        const QString nameA = res.nameA.empty() ? tr("Part #%1").arg(res.nodeIdA) : to_QString(res.nameA);
        const QString nameB = res.nameB.empty() ? tr("Part #%1").arg(res.nodeIdB) : to_QString(res.nameB);

        m_tableResults->setItem(row, 0, new QTableWidgetItem(nameA));
        m_tableResults->setItem(row, 1, new QTableWidgetItem(nameB));
        m_tableResults->setItem(row, 2, new QTableWidgetItem(QString::number(res.volumeMm3, 'f', 3)));
        m_tableResults->setItem(row, 3, new QTableWidgetItem(QString::number(res.volumeMm3 / 1000.0, 'f', 5)));
    }

    if (m_results.empty()) {
        m_labelStatus->setText(tr("No interference detected."));
        return;
    }

    m_labelStatus->setText(tr("Detected %1 interfering pair(s).").arg(m_results.size()));
    this->createHighlightOverlays();
}

void DialogInterference::createHighlightOverlays()
{
    this->clearHighlights();
    if (!m_guiDoc)
        return;

    GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
    if (!gfxScene)
        return;

    for (const InterferenceResult& res : m_results) {
        if (res.intersectionShape.IsNull())
            continue;

        auto aisOverlay = makeOccHandle<AIS_Shape>(res.intersectionShape);
        aisOverlay->SetColor(Quantity_NOC_RED);
        aisOverlay->SetTransparency(0.25);
        aisOverlay->SetDisplayMode(AIS_Shaded);
        gfxScene->addObject(aisOverlay, GraphicsScene::AddObjectDisableSelectionMode);
        m_overlayObjects.push_back(aisOverlay);
    }

    if (m_checkTranslucent && m_checkTranslucent->isChecked())
        this->applyInterferingPartTranslucency();

    m_btnClearHighlights->setEnabled(!m_overlayObjects.empty() || !m_savedPartTransparency.empty());
    gfxScene->redraw();
}

void DialogInterference::applyInterferingPartTranslucency()
{
    if (!m_guiDoc || m_guiDoc->document().IsNull() || m_results.empty())
        return;

    if (!m_checkTranslucent || !m_checkTranslucent->isChecked())
        return;

    GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
    auto fnApplyForNode = [this](TreeNodeId nodeId) {
        if (nodeId == 0)
            return;

        if (m_savedPartTransparency.find(nodeId) == m_savedPartTransparency.end())
            m_savedPartTransparency.emplace(nodeId, m_guiDoc->nodeTransparency(nodeId));

        m_guiDoc->setNodeTransparency(nodeId, 0.75);
    };

    {
        std::unique_ptr<GraphicsSceneRedrawBlocker> redrawBlocker;
        if (gfxScene)
            redrawBlocker = std::make_unique<GraphicsSceneRedrawBlocker>(gfxScene);

        for (const InterferenceResult& res : m_results) {
            fnApplyForNode(res.nodeIdA);
            fnApplyForNode(res.nodeIdB);
        }
    }

    if (gfxScene)
        gfxScene->redraw();
}

void DialogInterference::restorePartTranslucency()
{
    if (m_savedPartTransparency.empty())
        return;

    if (m_guiDoc && !m_guiDoc->document().IsNull()) {
        GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
        {
            std::unique_ptr<GraphicsSceneRedrawBlocker> redrawBlocker;
            if (gfxScene)
                redrawBlocker = std::make_unique<GraphicsSceneRedrawBlocker>(gfxScene);

            for (const auto& [nodeId, origTransp] : m_savedPartTransparency)
                m_guiDoc->setNodeTransparency(nodeId, origTransp);
        }

        if (gfxScene)
            gfxScene->redraw();
    }

    m_savedPartTransparency.clear();
}

void DialogInterference::onTranslucencyToggled(bool checked)
{
    if (checked) {
        if (!m_results.empty())
            this->applyInterferingPartTranslucency();
    }
    else {
        this->restorePartTranslucency();
    }

    if (m_btnClearHighlights)
        m_btnClearHighlights->setEnabled(!m_overlayObjects.empty() || !m_savedPartTransparency.empty());
}

void DialogInterference::onResultRowClicked(int row)
{
    if (!m_guiDoc || row < 0 || row >= static_cast<int>(m_results.size()))
        return;

    GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
    if (gfxScene && !m_overlayObjects.empty()) {
        for (int i = 0; i < static_cast<int>(m_overlayObjects.size()); ++i) {
            const double transp = (i == row) ? 0.05 : 0.45;
            gfxScene->setObjectTransparency(m_overlayObjects[static_cast<size_t>(i)], transp);
        }
        gfxScene->redraw();
    }

    const Bnd_Box& rawBox = m_results[static_cast<size_t>(row)].bndBox;
    if (!rawBox.IsVoid() && !m_guiDoc->v3dView().IsNull()) {
        Bnd_Box zoomBox = rawBox;
        const auto coords = BndBoxCoords::get(rawBox);
        const double diag = coords.center().Distance(gp_Pnt(coords.xmax, coords.ymax, coords.zmax));
        if (diag > 0.0)
            zoomBox.Enlarge(diag * 0.5);

        m_guiDoc->runViewCameraAnimation([zoomBox](OccHandle<V3d_View> view) {
            GraphicsUtils::V3dView_fitAll(view, zoomBox);
        });
    }
}

} // namespace Mayo
