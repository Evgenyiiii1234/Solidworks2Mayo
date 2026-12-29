/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "dialog_print_dfm.h"

#include "../base/application_item.h"
#include "../base/application_item_selection_model.h"
#include "../base/document.h"
#include "../graphics/graphics_scene.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../measure/measure_mass_properties.h"

#include <AIS_DisplayMode.hxx>
#include <AIS_Shape.hxx>
#include <Aspect_PolygonOffsetMode.hxx>
#include <Graphic3d_AspectFillArea3d.hxx>
#include <Graphic3d_PolygonOffset.hxx>
#include <Prs3d_ShadingAspect.hxx>
#include <Quantity_NameOfColor.hxx>

#include <QtCore/QSignalBlocker>
#include <QtCore/QStringList>
#include <QtGui/QCloseEvent>
#include <QtGui/QFontDatabase>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QRadioButton>
#include <QtWidgets/QSlider>
#include <QtWidgets/QVBoxLayout>

#include <cmath>
#include <vector>

namespace Mayo {

namespace {

struct PrinterPresetEntry {
    PrinterBuildPreset preset;
    const char* name;
};

const PrinterPresetEntry kPrinterPresets[] = {
    { PrinterBuildPreset::BambuA1Mini,     QT_TRANSLATE_NOOP("Mayo::DialogPrintDfm", "Bambu Lab A1 mini (180×180×180)") },
    { PrinterBuildPreset::BambuP1S_X1C_A1, QT_TRANSLATE_NOOP("Mayo::DialogPrintDfm", "Bambu Lab P1S / X1C / A1 (256×256×256)") },
    { PrinterBuildPreset::BambuH2D,        QT_TRANSLATE_NOOP("Mayo::DialogPrintDfm", "Bambu Lab H2D (350×320×325)") },
    { PrinterBuildPreset::PrusaMK4S,       QT_TRANSLATE_NOOP("Mayo::DialogPrintDfm", "Prusa MK4S (250×210×220)") },
    { PrinterBuildPreset::Custom,          QT_TRANSLATE_NOOP("Mayo::DialogPrintDfm", "Custom") }
};

QLabel* makeValueLabel(QWidget* parent, const QFont& monoFont)
{
    auto* lbl = new QLabel(parent);
    lbl->setFont(monoFont);
    lbl->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    return lbl;
}

QDoubleSpinBox* makeDimensionSpin(QWidget* parent, double initialVal)
{
    auto* spin = new QDoubleSpinBox(parent);
    spin->setRange(10.0, 2000.0);
    spin->setDecimals(1);
    spin->setSingleStep(5.0);
    spin->setSuffix(QStringLiteral(" mm"));
    spin->setValue(initialVal);
    return spin;
}

std::vector<TreeNodeId> selectedNodesForDoc(const GuiDocument* guiDoc)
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

} // namespace

DialogPrintDfm::DialogPrintDfm(GuiDocument* guiDoc, QWidget* parent)
    : QDialog(parent),
      m_guiDoc(guiDoc)
{
    this->setWindowTitle(tr("3D Printability & Overhang Analysis (DFM)"));
    this->setMinimumWidth(520);
    this->resize(560, 480);

    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    auto* mainLayout = new QVBoxLayout(this);

    // Scope group
    auto* grpScope = new QGroupBox(tr("Analysis Scope"), this);
    auto* layoutScope = new QHBoxLayout(grpScope);
    m_radioSelected = new QRadioButton(tr("Selected Parts"), grpScope);
    m_radioFullAssembly = new QRadioButton(tr("Full Assembly"), grpScope);
    m_btnAnalyze = new QPushButton(tr("Analyze"), grpScope);
    layoutScope->addWidget(m_radioSelected);
    layoutScope->addWidget(m_radioFullAssembly);
    layoutScope->addStretch(1);
    layoutScope->addWidget(m_btnAnalyze);
    mainLayout->addWidget(grpScope);

    // Overhang & Build Volume Settings group
    auto* grpSettings = new QGroupBox(tr("Printer & Overhang Parameters"), this);
    auto* formSettings = new QFormLayout(grpSettings);

    auto* rowOverhang = new QHBoxLayout;
    m_sliderThreshold = new QSlider(Qt::Horizontal, grpSettings);
    m_sliderThreshold->setRange(20, 80);
    m_sliderThreshold->setValue(45);
    m_spinThreshold = new QDoubleSpinBox(grpSettings);
    m_spinThreshold->setRange(20.0, 80.0);
    m_spinThreshold->setDecimals(1);
    m_spinThreshold->setSingleStep(1.0);
    m_spinThreshold->setSuffix(QStringLiteral("°"));
    m_spinThreshold->setValue(45.0);
    rowOverhang->addWidget(m_sliderThreshold, 1);
    rowOverhang->addWidget(m_spinThreshold);
    formSettings->addRow(tr("Overhang Threshold:"), rowOverhang);

    m_comboPrinter = new QComboBox(grpSettings);
    for (const PrinterPresetEntry& entry : kPrinterPresets)
        m_comboPrinter->addItem(tr(entry.name), static_cast<int>(entry.preset));

    const int defaultPrinterIdx = m_comboPrinter->findData(static_cast<int>(PrinterBuildPreset::BambuP1S_X1C_A1));
    if (defaultPrinterIdx >= 0)
        m_comboPrinter->setCurrentIndex(defaultPrinterIdx);

    formSettings->addRow(tr("Printer Preset:"), m_comboPrinter);

    const PrinterBuildVolume defaultVol = PrintDfmAnalyzer::presetBuildVolume(PrinterBuildPreset::BambuP1S_X1C_A1);
    auto* rowDims = new QHBoxLayout;
    m_spinBuildX = makeDimensionSpin(grpSettings, defaultVol.sizeXmm);
    m_spinBuildY = makeDimensionSpin(grpSettings, defaultVol.sizeYmm);
    m_spinBuildZ = makeDimensionSpin(grpSettings, defaultVol.sizeZmm);
    rowDims->addWidget(new QLabel(QStringLiteral("X:"), grpSettings));
    rowDims->addWidget(m_spinBuildX, 1);
    rowDims->addWidget(new QLabel(QStringLiteral("Y:"), grpSettings));
    rowDims->addWidget(m_spinBuildY, 1);
    rowDims->addWidget(new QLabel(QStringLiteral("Z:"), grpSettings));
    rowDims->addWidget(m_spinBuildZ, 1);
    formSettings->addRow(tr("Build Volume:"), rowDims);

    auto* rowChecks = new QHBoxLayout;
    m_checkOverhang = new QCheckBox(tr("Highlight overhang faces (Red)"), grpSettings);
    m_checkBuildVolume = new QCheckBox(tr("Show printer build volume box"), grpSettings);
    m_checkOverhang->setChecked(true);
    m_checkBuildVolume->setChecked(true);
    rowChecks->addWidget(m_checkOverhang);
    rowChecks->addWidget(m_checkBuildVolume);
    formSettings->addRow(tr("3D Overlays:"), rowChecks);
    mainLayout->addWidget(grpSettings);

    // Summary group
    auto* grpSummary = new QGroupBox(tr("DFM Analysis Summary"), this);
    auto* formSummary = new QFormLayout(grpSummary);
    m_labelDimensions = makeValueLabel(grpSummary, monoFont);
    m_labelFitStatus = makeValueLabel(grpSummary, monoFont);
    m_labelOverhangArea = makeValueLabel(grpSummary, monoFont);
    m_labelTriangleCount = makeValueLabel(grpSummary, monoFont);

    formSummary->addRow(tr("Dimensions (L × W × H):"), m_labelDimensions);
    formSummary->addRow(tr("Build Volume Fit:"), m_labelFitStatus);
    formSummary->addRow(tr("Overhang Surface Area:"), m_labelOverhangArea);
    formSummary->addRow(tr("Overhang Triangles:"), m_labelTriangleCount);
    mainLayout->addWidget(grpSummary);

    // Bottom buttons
    auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_btnSendBambu = btnBox->addButton(tr("Send to Bambu Studio"), QDialogButtonBox::ActionRole);
    m_btnClearOverlays = btnBox->addButton(tr("Clear Overlays"), QDialogButtonBox::ActionRole);
    m_btnClearOverlays->setEnabled(false);
    mainLayout->addWidget(btnBox);

    // Default scope: Selected if selection non-empty, else Full Assembly
    const std::vector<TreeNodeId> initialSel = selectedNodesForDoc(m_guiDoc);
    if (!initialSel.empty())
        m_radioSelected->setChecked(true);
    else
        m_radioFullAssembly->setChecked(true);

    // Connections
    QObject::connect(m_radioSelected, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            this->runAnalysis(true);
    });
    QObject::connect(m_radioFullAssembly, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            this->runAnalysis(true);
    });
    QObject::connect(m_btnAnalyze, &QPushButton::clicked, this, [this] {
        this->runAnalysis(true);
    });
    QObject::connect(m_sliderThreshold, &QSlider::valueChanged, this, &DialogPrintDfm::onThresholdSliderChanged);
    QObject::connect(m_spinThreshold, qOverload<double>(&QDoubleSpinBox::valueChanged),
                     this, &DialogPrintDfm::onThresholdSpinChanged);
    QObject::connect(m_comboPrinter, qOverload<int>(&QComboBox::currentIndexChanged),
                     this, &DialogPrintDfm::onPrinterPresetChanged);
    QObject::connect(m_spinBuildX, qOverload<double>(&QDoubleSpinBox::valueChanged),
                     this, &DialogPrintDfm::onBuildVolumeSpinChanged);
    QObject::connect(m_spinBuildY, qOverload<double>(&QDoubleSpinBox::valueChanged),
                     this, &DialogPrintDfm::onBuildVolumeSpinChanged);
    QObject::connect(m_spinBuildZ, qOverload<double>(&QDoubleSpinBox::valueChanged),
                     this, &DialogPrintDfm::onBuildVolumeSpinChanged);
    QObject::connect(m_checkOverhang, &QCheckBox::toggled, this, &DialogPrintDfm::updateOverlayVisibility);
    QObject::connect(m_checkBuildVolume, &QCheckBox::toggled, this, &DialogPrintDfm::updateOverlayVisibility);
    QObject::connect(m_btnSendBambu, &QPushButton::clicked, this, &DialogPrintDfm::sendToBambuStudioRequested);
    QObject::connect(m_btnClearOverlays, &QPushButton::clicked, this, &DialogPrintDfm::clearOverlays);
    QObject::connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::close);

    if (m_guiDoc) {
        if (m_guiDoc->guiApplication()) {
            m_connGuiDocErased = m_guiDoc->guiApplication()->signalGuiDocumentErased.connectSlot(
                [this](GuiDocument* erased) {
                    if (erased == m_guiDoc) {
                        m_aisOverhang.Nullify();
                        m_aisBuildVolume.Nullify();
                        m_cachedWorldShape.Nullify();
                        if (m_btnClearOverlays)
                            m_btnClearOverlays->setEnabled(false);
                        m_guiDoc = nullptr;
                    }
                }
            );
        }
        if (!m_guiDoc->document().IsNull()) {
            m_connEntityDestroyed = m_guiDoc->document()->signalEntityAboutToBeDestroyed.connectSlot(
                [this](TreeNodeId) {
                    this->clearOverlays();
                    m_cachedWorldShape.Nullify();
                }
            );
        }
    }

    this->runAnalysis(true);
}

DialogPrintDfm::~DialogPrintDfm()
{
    this->clearOverlays();
    m_connGuiDocErased.disconnect();
    m_connEntityDestroyed.disconnect();
}

void DialogPrintDfm::closeEvent(QCloseEvent* event)
{
    this->clearOverlays();
    QDialog::closeEvent(event);
}

void DialogPrintDfm::clearOverlays()
{
    if (m_guiDoc) {
        GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
        if (gfxScene) {
            bool erasedAny = false;
            if (!m_aisOverhang.IsNull()) {
                gfxScene->eraseObject(m_aisOverhang);
                erasedAny = true;
            }
            if (!m_aisBuildVolume.IsNull()) {
                gfxScene->eraseObject(m_aisBuildVolume);
                erasedAny = true;
            }
            if (erasedAny)
                gfxScene->redraw();
        }
    }

    m_aisOverhang.Nullify();
    m_aisBuildVolume.Nullify();
    if (m_btnClearOverlays)
        m_btnClearOverlays->setEnabled(false);
}

PrinterBuildVolume DialogPrintDfm::currentBuildVolume() const
{
    return {
        m_spinBuildX->value(),
        m_spinBuildY->value(),
        m_spinBuildZ->value()
    };
}

void DialogPrintDfm::collectTargetShape()
{
    m_cachedWorldShape.Nullify();
    if (!m_guiDoc || m_guiDoc->document().IsNull())
        return;

    const DocumentPtr doc = m_guiDoc->document();
    std::vector<TreeNodeId> nodeIds;
    if (m_radioSelected->isChecked()) {
        nodeIds = selectedNodesForDoc(m_guiDoc);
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

    if (!nodeIds.empty())
        m_cachedWorldShape = BRepMassProperties::worldShapeForNodes(doc, nodeIds);
}

void DialogPrintDfm::runAnalysis(bool refreshShape)
{
    if (refreshShape)
        this->collectTargetShape();

    if (m_cachedWorldShape.IsNull()) {
        m_result = PrintDfmResult{};
        this->clearOverlays();
        this->updateSummaryLabels();
        return;
    }

    m_result = PrintDfmAnalyzer::analyze(
        m_cachedWorldShape,
        m_spinThreshold->value(),
        this->currentBuildVolume()
    );

    this->updateSummaryLabels();
    this->rebuildOverlays();
}

void DialogPrintDfm::onThresholdSliderChanged(int value)
{
    {
        [[maybe_unused]] QSignalBlocker sigBlock(m_spinThreshold);
        m_spinThreshold->setValue(static_cast<double>(value));
    }
    this->runAnalysis(false);
}

void DialogPrintDfm::onThresholdSpinChanged(double value)
{
    {
        [[maybe_unused]] QSignalBlocker sigBlock(m_sliderThreshold);
        m_sliderThreshold->setValue(static_cast<int>(std::lround(value)));
    }
    this->runAnalysis(false);
}

void DialogPrintDfm::onPrinterPresetChanged(int index)
{
    const auto preset = static_cast<PrinterBuildPreset>(m_comboPrinter->itemData(index).toInt());
    if (preset == PrinterBuildPreset::Custom)
        return;

    const PrinterBuildVolume vol = PrintDfmAnalyzer::presetBuildVolume(preset);
    {
        [[maybe_unused]] QSignalBlocker bx(m_spinBuildX);
        [[maybe_unused]] QSignalBlocker by(m_spinBuildY);
        [[maybe_unused]] QSignalBlocker bz(m_spinBuildZ);
        m_spinBuildX->setValue(vol.sizeXmm);
        m_spinBuildY->setValue(vol.sizeYmm);
        m_spinBuildZ->setValue(vol.sizeZmm);
    }

    this->runAnalysis(false);
}

void DialogPrintDfm::onBuildVolumeSpinChanged()
{
    const int customIdx = m_comboPrinter->findData(static_cast<int>(PrinterBuildPreset::Custom));
    if (customIdx >= 0 && m_comboPrinter->currentIndex() != customIdx) {
        [[maybe_unused]] QSignalBlocker sigBlock(m_comboPrinter);
        m_comboPrinter->setCurrentIndex(customIdx);
    }

    this->runAnalysis(false);
}

void DialogPrintDfm::updateSummaryLabels()
{
    if (!m_result.isValid) {
        const QString na = tr("N/A");
        m_labelDimensions->setText(na);
        m_labelFitStatus->setStyleSheet(QString());
        m_labelFitStatus->setText(na);
        m_labelOverhangArea->setText(na);
        m_labelTriangleCount->setText(na);
        return;
    }

    m_labelDimensions->setText(
        QStringLiteral("%1 × %2 × %3 mm")
            .arg(m_result.lengthXmm, 0, 'f', 2)
            .arg(m_result.lengthYmm, 0, 'f', 2)
            .arg(m_result.lengthZmm, 0, 'f', 2)
    );

    if (m_result.fitsBuildVolume) {
        m_labelFitStatus->setStyleSheet(QStringLiteral("color: #2e8b57; font-weight: bold;"));
        m_labelFitStatus->setText(tr("Fits build volume"));
    }
    else {
        QStringList exceededAxes;
        if (m_result.exceedsX)
            exceededAxes << QStringLiteral("X");
        if (m_result.exceedsY)
            exceededAxes << QStringLiteral("Y");
        if (m_result.exceedsZ)
            exceededAxes << QStringLiteral("Z");

        m_labelFitStatus->setStyleSheet(QStringLiteral("color: #d97706; font-weight: bold;"));
        m_labelFitStatus->setText(tr("Exceeds build volume (%1)").arg(exceededAxes.join(QStringLiteral("/"))));
    }

    m_labelOverhangArea->setText(
        QStringLiteral("%1 mm² (%2%)")
            .arg(m_result.overhangAreaMm2, 0, 'f', 2)
            .arg(m_result.overhangPercent, 0, 'f', 1)
    );

    m_labelTriangleCount->setText(
        tr("%1 / %2 triangles")
            .arg(m_result.overhangTriangleCount)
            .arg(m_result.totalTriangleCount)
    );
}

void DialogPrintDfm::rebuildOverlays()
{
    this->clearOverlays();
    if (!m_guiDoc || !m_result.isValid)
        return;

    GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
    if (!gfxScene)
        return;

    if (!m_result.overhangMeshShape.IsNull()) {
        auto aisOverhang = makeOccHandle<AIS_Shape>(m_result.overhangMeshShape);
        aisOverhang->SetDisplayMode(AIS_Shaded);
        aisOverhang->SetColor(Quantity_NOC_RED);
        aisOverhang->Attributes()->SetAutoTriangulation(false);
        aisOverhang->Attributes()->SetFaceBoundaryDraw(false);
        if (aisOverhang->Attributes()->HasOwnShadingAspect()
            || aisOverhang->Attributes()->SetupOwnShadingAspect())
        {
            Graphic3d_PolygonOffset polyOffset;
            polyOffset.Mode = Aspect_POM_Fill;
            polyOffset.Factor = -1.0f;
            polyOffset.Units = -1.0f;
            const OccHandle<Graphic3d_AspectFillArea3d>& aspect =
                aisOverhang->Attributes()->ShadingAspect()->Aspect();
            aspect->SetPolygonOffset(polyOffset);
            aspect->SetFaceCulling(Graphic3d_TypeOfBackfacingModel_DoubleSided);
        }
        gfxScene->addObject(aisOverhang, GraphicsScene::AddObjectDisableSelectionMode);
        if (!m_checkOverhang->isChecked())
            gfxScene->setObjectVisible(aisOverhang, false);

        m_aisOverhang = aisOverhang;
    }

    const gp_Pnt baseCenterXYBottomZ(
        0.5 * (m_result.bndMin.X() + m_result.bndMax.X()),
        0.5 * (m_result.bndMin.Y() + m_result.bndMax.Y()),
        m_result.bndMin.Z()
    );
    const TopoDS_Shape boxShape = PrintDfmAnalyzer::createBuildVolumeWireframe(
        baseCenterXYBottomZ,
        this->currentBuildVolume()
    );
    if (!boxShape.IsNull()) {
        auto aisBox = makeOccHandle<AIS_Shape>(boxShape);
        aisBox->SetDisplayMode(AIS_WireFrame);
        aisBox->SetColor(m_result.fitsBuildVolume ? Quantity_NOC_CYAN1 : Quantity_NOC_ORANGE);
        aisBox->SetWidth(2.0);
        gfxScene->addObject(aisBox, GraphicsScene::AddObjectDisableSelectionMode);
        if (!m_checkBuildVolume->isChecked())
            gfxScene->setObjectVisible(aisBox, false);

        m_aisBuildVolume = aisBox;
    }

    if (m_btnClearOverlays)
        m_btnClearOverlays->setEnabled(!m_aisOverhang.IsNull() || !m_aisBuildVolume.IsNull());

    gfxScene->redraw();
}

void DialogPrintDfm::updateOverlayVisibility()
{
    if (!m_guiDoc)
        return;

    if (m_aisOverhang.IsNull() && m_aisBuildVolume.IsNull()) {
        if (m_result.isValid && (m_checkOverhang->isChecked() || m_checkBuildVolume->isChecked()))
            this->rebuildOverlays();
        return;
    }

    GraphicsScene* gfxScene = m_guiDoc->graphicsScene();
    if (!gfxScene)
        return;

    bool changed = false;
    if (!m_aisOverhang.IsNull()) {
        gfxScene->setObjectVisible(m_aisOverhang, m_checkOverhang->isChecked());
        changed = true;
    }
    if (!m_aisBuildVolume.IsNull()) {
        gfxScene->setObjectVisible(m_aisBuildVolume, m_checkBuildVolume->isChecked());
        changed = true;
    }
    if (changed)
        gfxScene->redraw();
}

} // namespace Mayo
