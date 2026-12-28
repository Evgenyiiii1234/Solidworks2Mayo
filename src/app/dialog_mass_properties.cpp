/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "dialog_mass_properties.h"

#include "../base/application_item.h"
#include "../base/application_item_selection_model.h"
#include "../base/caf_utils.h"
#include "../base/document.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../qtcommon/qstring_conv.h"

#include <QtCore/QSignalBlocker>
#include <QtGui/QClipboard>
#include <QtGui/QFontDatabase>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

namespace Mayo {

namespace {

struct PresetEntry {
    MaterialPreset preset;
    const char* name;
};

const PresetEntry kMaterialPresets[] = {
    { MaterialPreset::Aluminum6061, QT_TRANSLATE_NOOP("Mayo::DialogMassProperties", "6061 Aluminum (2.70 g/cm³)") },
    { MaterialPreset::StainlessSteel304, QT_TRANSLATE_NOOP("Mayo::DialogMassProperties", "304 Stainless Steel (7.93 g/cm³)") },
    { MaterialPreset::Steel45, QT_TRANSLATE_NOOP("Mayo::DialogMassProperties", "45 Steel (7.85 g/cm³)") },
    { MaterialPreset::PLA, QT_TRANSLATE_NOOP("Mayo::DialogMassProperties", "PLA (1.24 g/cm³)") },
    { MaterialPreset::PETG, QT_TRANSLATE_NOOP("Mayo::DialogMassProperties", "PETG (1.27 g/cm³)") },
    { MaterialPreset::CarbonPlate, QT_TRANSLATE_NOOP("Mayo::DialogMassProperties", "Carbon Plate (1.60 g/cm³)") },
    { MaterialPreset::Custom, QT_TRANSLATE_NOOP("Mayo::DialogMassProperties", "Custom") }
};

QLabel* makeValueLabel(QWidget* parent, const QFont& monoFont)
{
    auto* lbl = new QLabel(parent);
    lbl->setFont(monoFont);
    lbl->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    return lbl;
}

} // namespace

DialogMassProperties::DialogMassProperties(GuiDocument* guiDoc, QWidget* parent)
    : DialogMassProperties(guiDoc, gsl::span<const TreeNodeId>{}, parent)
{
}

DialogMassProperties::DialogMassProperties(
    GuiDocument* guiDoc,
    gsl::span<const TreeNodeId> nodeIds,
    QWidget* parent
)
    : QDialog(parent),
      m_guiDoc(guiDoc)
{
    this->setWindowTitle(tr("Mass Properties"));
    this->setMinimumWidth(460);

    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    auto* mainLayout = new QVBoxLayout(this);

    m_labelScope = new QLabel(this);
    QFont boldFont = m_labelScope->font();
    boldFont.setBold(true);
    m_labelScope->setFont(boldFont);
    mainLayout->addWidget(m_labelScope);

    // Material & Density group
    auto* grpMaterial = new QGroupBox(tr("Material & Density"), this);
    auto* formMaterial = new QFormLayout(grpMaterial);

    m_comboPreset = new QComboBox(grpMaterial);
    for (const PresetEntry& entry : kMaterialPresets)
        m_comboPreset->addItem(tr(entry.name), static_cast<int>(entry.preset));

    m_spinDensity = new QDoubleSpinBox(grpMaterial);
    m_spinDensity->setRange(0.001, 100.0);
    m_spinDensity->setDecimals(3);
    m_spinDensity->setSingleStep(0.05);
    m_spinDensity->setSuffix(tr(" g/cm³"));
    m_spinDensity->setValue(BRepMassProperties::presetDensityGPerCm3(MaterialPreset::Aluminum6061));

    formMaterial->addRow(tr("Material:"), m_comboPreset);
    formMaterial->addRow(tr("Density:"), m_spinDensity);
    mainLayout->addWidget(grpMaterial);

    // Geometry & Mass group
    auto* grpGeometry = new QGroupBox(tr("Geometry & Mass"), this);
    auto* formGeometry = new QFormLayout(grpGeometry);

    m_labelDimensions = makeValueLabel(grpGeometry, monoFont);
    m_labelBounds = makeValueLabel(grpGeometry, monoFont);
    m_labelVolume = makeValueLabel(grpGeometry, monoFont);
    m_labelArea = makeValueLabel(grpGeometry, monoFont);
    m_labelMass = makeValueLabel(grpGeometry, monoFont);
    m_labelCentroid = makeValueLabel(grpGeometry, monoFont);

    formGeometry->addRow(tr("Bounding Box (L × W × H):"), m_labelDimensions);
    formGeometry->addRow(tr("Bounds (Min .. Max):"), m_labelBounds);
    formGeometry->addRow(tr("Volume:"), m_labelVolume);
    formGeometry->addRow(tr("Surface Area:"), m_labelArea);
    formGeometry->addRow(tr("Mass:"), m_labelMass);
    formGeometry->addRow(tr("Centroid (X, Y, Z):"), m_labelCentroid);
    mainLayout->addWidget(grpGeometry);

    // Inertia tensor group
    auto* grpInertia = new QGroupBox(tr("Centroidal Inertia Tensor"), this);
    auto* formInertia = new QFormLayout(grpInertia);

    m_labelInertiaDiag = makeValueLabel(grpInertia, monoFont);
    m_labelInertiaCross = makeValueLabel(grpInertia, monoFont);
    formInertia->addRow(tr("Principal (Ixx, Iyy, Izz):"), m_labelInertiaDiag);
    formInertia->addRow(tr("Products (Ixy, Ixz, Iyz):"), m_labelInertiaCross);
    mainLayout->addWidget(grpInertia);

    // Buttons
    auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_btnCopyAll = btnBox->addButton(tr("Copy All"), QDialogButtonBox::ActionRole);
    mainLayout->addWidget(btnBox);

    QObject::connect(m_comboPreset, qOverload<int>(&QComboBox::currentIndexChanged),
                     this, &DialogMassProperties::onMaterialPresetChanged);
    QObject::connect(m_spinDensity, qOverload<double>(&QDoubleSpinBox::valueChanged),
                     this, &DialogMassProperties::onDensitySpinChanged);
    QObject::connect(m_btnCopyAll, &QPushButton::clicked,
                     this, &DialogMassProperties::copyAllToClipboard);
    QObject::connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    if (m_guiDoc && m_guiDoc->guiApplication()) {
        m_connGuiDocErased = m_guiDoc->guiApplication()->signalGuiDocumentErased.connectSlot(
            [this](GuiDocument* erased) {
                if (erased == m_guiDoc)
                    m_guiDoc = nullptr;
            }
        );
    }

    this->computeInitial(nodeIds);
}

DialogMassProperties::~DialogMassProperties()
{
    m_connGuiDocErased.disconnect();
}

void DialogMassProperties::computeInitial(gsl::span<const TreeNodeId> explicitNodeIds)
{
    m_targetNodes.clear();
    m_isSelectionScope = false;

    if (!m_guiDoc || m_guiDoc->document().IsNull()) {
        m_labelScope->setText(tr("Scope: No active document"));
        this->updateLabels();
        return;
    }

    const DocumentPtr doc = m_guiDoc->document();
    if (!explicitNodeIds.empty()) {
        m_targetNodes.assign(explicitNodeIds.begin(), explicitNodeIds.end());
        m_isSelectionScope = true;
    }
    else if (m_guiDoc->guiApplication() && m_guiDoc->guiApplication()->selectionModel()) {
        for (const ApplicationItem& item : m_guiDoc->guiApplication()->selectionModel()->selectedItems()) {
            if (item.isDocumentTreeNode() && item.document() == doc)
                m_targetNodes.push_back(item.documentTreeNode().id());
        }
        m_isSelectionScope = !m_targetNodes.empty();
    }

    if (m_targetNodes.empty()) {
        for (TreeNodeId rootId : doc->allEntityNodeIds()) {
            if (m_guiDoc->nodeVisibleState(rootId) != CheckState::Off)
                m_targetNodes.push_back(rootId);
        }
        if (m_targetNodes.empty()) {
            for (TreeNodeId rootId : doc->allEntityNodeIds())
                m_targetNodes.push_back(rootId);
        }
    }

    if (m_isSelectionScope) {
        if (m_targetNodes.size() == 1) {
            const QString nodeName = to_QString(CafUtils::labelAttrStdName(doc->modelTreeNodeLabel(m_targetNodes.front()))).trimmed();
            m_labelScope->setText(nodeName.isEmpty()
                ? tr("Scope: Selected part (1 item)")
                : tr("Scope: Selected part (%1)").arg(nodeName));
        }
        else {
            m_labelScope->setText(tr("Scope: Selected parts (%1 items)").arg(m_targetNodes.size()));
        }
    }
    else {
        m_labelScope->setText(tr("Scope: Full assembly (%1 root item(s))").arg(m_targetNodes.size()));
    }

    const double initialDensity = m_spinDensity->value();
    m_baseResult = BRepMassProperties::computeForNodes(doc, m_targetNodes, initialDensity);
    m_result = m_baseResult;
    this->updateLabels();
}

void DialogMassProperties::onMaterialPresetChanged(int index)
{
    const auto preset = static_cast<MaterialPreset>(m_comboPreset->itemData(index).toInt());
    if (preset == MaterialPreset::Custom)
        return;

    const double density = BRepMassProperties::presetDensityGPerCm3(preset);
    {
        [[maybe_unused]] QSignalBlocker sigBlock(m_spinDensity);
        m_spinDensity->setValue(density);
    }

    m_result = BRepMassProperties::rescaleDensity(m_baseResult, density);
    this->updateLabels();
}

void DialogMassProperties::onDensitySpinChanged(double densityGPerCm3)
{
    const int customIdx = m_comboPreset->findData(static_cast<int>(MaterialPreset::Custom));
    if (customIdx >= 0 && m_comboPreset->currentIndex() != customIdx) {
        [[maybe_unused]] QSignalBlocker sigBlock(m_comboPreset);
        m_comboPreset->setCurrentIndex(customIdx);
    }

    m_result = BRepMassProperties::rescaleDensity(m_baseResult, densityGPerCm3);
    this->updateLabels();
}

void DialogMassProperties::updateLabels()
{
    if (!m_result.isValid) {
        const QString na = tr("N/A");
        m_labelDimensions->setText(na);
        m_labelBounds->setText(na);
        m_labelVolume->setText(na);
        m_labelArea->setText(na);
        m_labelMass->setText(na);
        m_labelCentroid->setText(na);
        m_labelInertiaDiag->setText(na);
        m_labelInertiaCross->setText(na);
        m_btnCopyAll->setEnabled(false);
        return;
    }

    m_btnCopyAll->setEnabled(true);

    const double lx = m_result.lengthX / Quantity_Millimeter;
    const double ly = m_result.lengthY / Quantity_Millimeter;
    const double lz = m_result.lengthZ / Quantity_Millimeter;
    m_labelDimensions->setText(QStringLiteral("%1 × %2 × %3 mm")
        .arg(lx, 0, 'f', 3)
        .arg(ly, 0, 'f', 3)
        .arg(lz, 0, 'f', 3));

    m_labelBounds->setText(QStringLiteral("(%1, %2, %3) .. (%4, %5, %6) mm")
        .arg(m_result.bndMin.X(), 0, 'f', 3)
        .arg(m_result.bndMin.Y(), 0, 'f', 3)
        .arg(m_result.bndMin.Z(), 0, 'f', 3)
        .arg(m_result.bndMax.X(), 0, 'f', 3)
        .arg(m_result.bndMax.Y(), 0, 'f', 3)
        .arg(m_result.bndMax.Z(), 0, 'f', 3));

    const double areaMm2 = m_result.surfaceArea / Quantity_SquareMillimeter;
    const double areaCm2 = m_result.surfaceArea / Quantity_SquareCentimeter;
    m_labelArea->setText(QStringLiteral("%1 mm² (%2 cm²)")
        .arg(areaMm2, 0, 'f', 3)
        .arg(areaCm2, 0, 'f', 4));

    m_labelCentroid->setText(QStringLiteral("(%1, %2, %3) mm")
        .arg(m_result.centroid.X(), 0, 'f', 3)
        .arg(m_result.centroid.Y(), 0, 'f', 3)
        .arg(m_result.centroid.Z(), 0, 'f', 3));

    if (!m_result.hasSolidVolume) {
        const QString openShellText = tr("N/A (no closed solid)");
        m_labelVolume->setText(openShellText);
        m_labelMass->setText(openShellText);
        m_labelInertiaDiag->setText(openShellText);
        m_labelInertiaCross->setText(openShellText);
        return;
    }

    const double volMm3 = m_result.volume / Quantity_CubicMillimeter;
    const double volCm3 = m_result.volume / Quantity_CubicCentimeter;
    m_labelVolume->setText(QStringLiteral("%1 mm³ (%2 cm³)")
        .arg(volMm3, 0, 'f', 3)
        .arg(volCm3, 0, 'f', 4));

    const double massG = m_result.mass / Quantity_Gram;
    const double massKg = m_result.mass / Quantity_Kilogram;
    m_labelMass->setText(QStringLiteral("%1 g (%2 kg)")
        .arg(massG, 0, 'f', 3)
        .arg(massKg, 0, 'f', 5));

    m_labelInertiaDiag->setText(QStringLiteral("Ixx=%1  Iyy=%2  Izz=%3 g·mm²\n(%4, %5, %6 kg·m²)")
        .arg(m_result.ixx, 0, 'e', 4)
        .arg(m_result.iyy, 0, 'e', 4)
        .arg(m_result.izz, 0, 'e', 4)
        .arg(m_result.ixx * 1e-9, 0, 'e', 4)
        .arg(m_result.iyy * 1e-9, 0, 'e', 4)
        .arg(m_result.izz * 1e-9, 0, 'e', 4));

    m_labelInertiaCross->setText(QStringLiteral("Ixy=%1  Ixz=%2  Iyz=%3 g·mm²")
        .arg(m_result.ixy, 0, 'e', 4)
        .arg(m_result.ixz, 0, 'e', 4)
        .arg(m_result.iyz, 0, 'e', 4));
}

QString DialogMassProperties::formattedSummaryText() const
{
    QStringList lines;
    lines << m_labelScope->text();
    lines << tr("Material: %1 | Density: %2 g/cm³")
        .arg(m_comboPreset->currentText())
        .arg(m_spinDensity->value(), 0, 'f', 3);
    lines << tr("Bounding Box (L × W × H): %1").arg(m_labelDimensions->text());
    lines << tr("Bounds: %1").arg(m_labelBounds->text());
    lines << tr("Volume: %1").arg(m_labelVolume->text());
    lines << tr("Surface Area: %1").arg(m_labelArea->text());
    lines << tr("Mass: %1").arg(m_labelMass->text());
    lines << tr("Centroid: %1").arg(m_labelCentroid->text());
    lines << tr("Inertia (Principal): %1").arg(m_labelInertiaDiag->text().replace(QLatin1Char('\n'), QLatin1Char(' ')));
    lines << tr("Inertia (Products): %1").arg(m_labelInertiaCross->text());
    return lines.join(QLatin1Char('\n'));
}

void DialogMassProperties::copyAllToClipboard()
{
    if (!m_result.isValid)
        return;

    if (QClipboard* clipboard = QApplication::clipboard())
        clipboard->setText(this->formattedSummaryText());
}

} // namespace Mayo
