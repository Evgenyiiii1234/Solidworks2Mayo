/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/libtree.h"
#include "../base/signal.h"
#include "../measure/measure_mass_properties.h"

#include <QtWidgets/QDialog>
#include <gsl/span>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace Mayo {

class GuiDocument;

class DialogMassProperties : public QDialog {
    Q_OBJECT
public:
    explicit DialogMassProperties(GuiDocument* guiDoc, QWidget* parent = nullptr);
    DialogMassProperties(GuiDocument* guiDoc, gsl::span<const TreeNodeId> nodeIds, QWidget* parent = nullptr);
    ~DialogMassProperties() override;

    const MassPropertiesResult& result() const { return m_result; }
    QString formattedSummaryText() const;

private:
    void computeInitial(gsl::span<const TreeNodeId> explicitNodeIds);
    void onMaterialPresetChanged(int index);
    void onDensitySpinChanged(double densityGPerCm3);
    void updateLabels();
    void copyAllToClipboard();

    GuiDocument* m_guiDoc = nullptr;
    MassPropertiesResult m_baseResult;
    MassPropertiesResult m_result;
    std::vector<TreeNodeId> m_targetNodes;
    bool m_isSelectionScope = false;

    QLabel* m_labelScope = nullptr;
    QComboBox* m_comboPreset = nullptr;
    QDoubleSpinBox* m_spinDensity = nullptr;

    QLabel* m_labelDimensions = nullptr;
    QLabel* m_labelBounds = nullptr;
    QLabel* m_labelVolume = nullptr;
    QLabel* m_labelArea = nullptr;
    QLabel* m_labelMass = nullptr;
    QLabel* m_labelCentroid = nullptr;
    QLabel* m_labelInertiaDiag = nullptr;
    QLabel* m_labelInertiaCross = nullptr;
    QPushButton* m_btnCopyAll = nullptr;

    SignalConnectionHandle m_connGuiDocErased;
};

} // namespace Mayo
