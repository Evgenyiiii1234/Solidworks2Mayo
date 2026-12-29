/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/global.h"
#include "../base/libtree.h"
#include "../base/signal.h"
#include "../base/task_progress.h"
#include "../graphics/graphics_object_ptr.h"
#include "../measure/geometry_diff.h"

#include <QtWidgets/QDialog>
#include <unordered_map>

class QCheckBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;

namespace Mayo {

class GuiDocument;
class TaskManager;

class DialogGeometryDiff : public QDialog {
    Q_OBJECT
public:
    explicit DialogGeometryDiff(
        GuiDocument* guiDoc,
        TaskManager* taskMgr = nullptr,
        QWidget* parent = nullptr
    );
    ~DialogGeometryDiff() override;

    const GeometryDiffResult& result() const { return m_result; }
    void clearDiff();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void updateModeUi();
    void updateSelectionHint();
    void browseExternalFile();
    void runDiff();
    void cancelDiff(bool updateStatus = false);
    void onDiffFinished(GeometryDiffResult result, const QString& errorMsg);
    void updateSummaryLabels();
    void createDiffOverlays();
    void updateOverlayVisibility();
    void restoreOriginalVisibility();

    GuiDocument* m_guiDoc = nullptr;
    TaskManager* m_taskMgr = nullptr;
    TaskId m_activeTaskId = 0;

    QRadioButton* m_radioExternalFile = nullptr;
    QRadioButton* m_radioSelectedParts = nullptr;
    QLineEdit* m_editExternalPath = nullptr;
    QPushButton* m_btnBrowse = nullptr;
    QLabel* m_labelSelectedPartsHint = nullptr;

    QPushButton* m_btnRun = nullptr;
    QPushButton* m_btnCancel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_labelStatus = nullptr;

    QLabel* m_labelIdentical = nullptr;
    QLabel* m_labelBaseVolume = nullptr;
    QLabel* m_labelTargetVolume = nullptr;
    QLabel* m_labelAddedVolume = nullptr;
    QLabel* m_labelRemovedVolume = nullptr;
    QLabel* m_labelNetDelta = nullptr;
    QLabel* m_labelCentroidShift = nullptr;

    QCheckBox* m_checkShowAdded = nullptr;
    QCheckBox* m_checkShowRemoved = nullptr;
    QCheckBox* m_checkShowUnchanged = nullptr;
    QPushButton* m_btnClearDiff = nullptr;

    GeometryDiffResult m_result;
    GraphicsObjectPtr m_aisAdded;
    GraphicsObjectPtr m_aisRemoved;
    GraphicsObjectPtr m_aisUnchanged;
    std::unordered_map<TreeNodeId, CheckState> m_savedNodeVisibility;
    bool m_hasSavedVisibility = false;

    SignalConnectionHandle m_connTaskProgress;
    SignalConnectionHandle m_connTaskStep;
    SignalConnectionHandle m_connTaskEnded;
    SignalConnectionHandle m_connSelectionChanged;
    SignalConnectionHandle m_connGuiDocErased;
    SignalConnectionHandle m_connEntityDestroyed;
};

} // namespace Mayo
