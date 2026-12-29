/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/signal.h"
#include "../graphics/graphics_object_ptr.h"
#include "../measure/print_dfm_analyzer.h"

#include <TopoDS_Shape.hxx>
#include <QtWidgets/QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QSlider;

namespace Mayo {

class GuiDocument;

class DialogPrintDfm : public QDialog {
    Q_OBJECT
public:
    explicit DialogPrintDfm(GuiDocument* guiDoc, QWidget* parent = nullptr);
    ~DialogPrintDfm() override;

    const PrintDfmResult& result() const { return m_result; }
    void clearOverlays();

signals:
    void sendToBambuStudioRequested();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    PrinterBuildVolume currentBuildVolume() const;
    void collectTargetShape();
    void runAnalysis(bool refreshShape);
    void onThresholdSliderChanged(int value);
    void onThresholdSpinChanged(double value);
    void onPrinterPresetChanged(int index);
    void onBuildVolumeSpinChanged();
    void updateSummaryLabels();
    void rebuildOverlays();
    void updateOverlayVisibility();

    GuiDocument* m_guiDoc = nullptr;
    TopoDS_Shape m_cachedWorldShape;
    PrintDfmResult m_result;

    GraphicsObjectPtr m_aisOverhang;
    GraphicsObjectPtr m_aisBuildVolume;

    QRadioButton* m_radioSelected = nullptr;
    QRadioButton* m_radioFullAssembly = nullptr;
    QPushButton* m_btnAnalyze = nullptr;

    QSlider* m_sliderThreshold = nullptr;
    QDoubleSpinBox* m_spinThreshold = nullptr;

    QComboBox* m_comboPrinter = nullptr;
    QDoubleSpinBox* m_spinBuildX = nullptr;
    QDoubleSpinBox* m_spinBuildY = nullptr;
    QDoubleSpinBox* m_spinBuildZ = nullptr;

    QCheckBox* m_checkOverhang = nullptr;
    QCheckBox* m_checkBuildVolume = nullptr;

    QLabel* m_labelDimensions = nullptr;
    QLabel* m_labelFitStatus = nullptr;
    QLabel* m_labelOverhangArea = nullptr;
    QLabel* m_labelTriangleCount = nullptr;

    QPushButton* m_btnSendBambu = nullptr;
    QPushButton* m_btnClearOverlays = nullptr;

    SignalConnectionHandle m_connGuiDocErased;
    SignalConnectionHandle m_connEntityDestroyed;
};

} // namespace Mayo
