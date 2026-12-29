/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/signal.h"
#include "../base/task_progress.h"
#include "../graphics/graphics_object_ptr.h"
#include "../measure/interference_detector.h"

#include <QtWidgets/QDialog>
#include <unordered_map>
#include <vector>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QTableWidget;

namespace Mayo {

class GuiDocument;
class TaskManager;

class DialogInterference : public QDialog {
    Q_OBJECT
public:
    explicit DialogInterference(
        GuiDocument* guiDoc,
        TaskManager* taskMgr = nullptr,
        QWidget* parent = nullptr
    );
    ~DialogInterference() override;

    const std::vector<InterferenceResult>& results() const { return m_results; }
    void clearHighlights();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void runDetection();
    void cancelDetection(bool updateStatus = false);
    void onDetectionFinished(std::vector<InterferenceResult> results);
    void onResultRowClicked(int row);
    void createHighlightOverlays();
    void applyInterferingPartTranslucency();
    void restorePartTranslucency();
    void onTranslucencyToggled(bool checked);

    GuiDocument* m_guiDoc = nullptr;
    TaskManager* m_taskMgr = nullptr;
    TaskId m_activeTaskId = 0;

    QRadioButton* m_radioSelected = nullptr;
    QRadioButton* m_radioFullAssembly = nullptr;
    QCheckBox* m_checkTranslucent = nullptr;
    QPushButton* m_btnRun = nullptr;
    QPushButton* m_btnCancel = nullptr;
    QPushButton* m_btnClearHighlights = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_labelStatus = nullptr;
    QTableWidget* m_tableResults = nullptr;

    std::vector<InterferenceResult> m_results;
    std::vector<GraphicsObjectPtr> m_overlayObjects;
    std::unordered_map<TreeNodeId, double> m_savedPartTransparency;

    SignalConnectionHandle m_connTaskProgress;
    SignalConnectionHandle m_connTaskStep;
    SignalConnectionHandle m_connTaskEnded;
    SignalConnectionHandle m_connGuiDocErased;
    SignalConnectionHandle m_connEntityDestroyed;
};

} // namespace Mayo
