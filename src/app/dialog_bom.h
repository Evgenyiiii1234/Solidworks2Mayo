/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/signal.h"
#include "../measure/bom_exporter.h"

#include <QtWidgets/QDialog>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QTableWidget;

namespace Mayo {

class GuiDocument;

class DialogBom : public QDialog {
    Q_OBJECT
public:
    explicit DialogBom(GuiDocument* guiDoc, QWidget* parent = nullptr);
    ~DialogBom() override;

    const BomTable& bomTable() const { return m_table; }

private:
    void rebuildBom();
    void onMaterialPresetChanged(int index);
    void onDensitySpinChanged(double densityGPerCm3);
    void populateTable();
    void updateSummaryLabel();
    void applyFilter(const QString& text);
    void onTableRowClicked(int row);
    void exportCsv();
    void copyMarkdown();
    void copyCsv();

    GuiDocument* m_guiDoc = nullptr;
    BomTable m_table;

    QComboBox* m_comboPreset = nullptr;
    QDoubleSpinBox* m_spinDensity = nullptr;
    QRadioButton* m_radioFullAssembly = nullptr;
    QRadioButton* m_radioSelectedItems = nullptr;
    QLineEdit* m_editFilter = nullptr;
    QTableWidget* m_tableWidget = nullptr;
    QLabel* m_labelSummary = nullptr;
    QPushButton* m_btnExportCsv = nullptr;
    QPushButton* m_btnCopyMarkdown = nullptr;
    QPushButton* m_btnCopyCsv = nullptr;

    SignalConnectionHandle m_connGuiDocErased;
    SignalConnectionHandle m_connEntityDestroyed;
};

} // namespace Mayo
