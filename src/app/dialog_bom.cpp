/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "dialog_bom.h"

#include "app_module.h"
#include "../base/application_item.h"
#include "../base/application_item_selection_model.h"
#include "../base/document.h"
#include "../base/document_tree_node.h"
#include "../gui/gui_application.h"
#include "../gui/gui_document.h"
#include "../measure/measure_mass_properties.h"
#include "../qtcommon/filepath_conv.h"
#include "../qtcommon/qstring_conv.h"

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QRadioButton>
#include <QtWidgets/QTableWidget>
#include <QtWidgets/QVBoxLayout>

#include <vector>

namespace Mayo {

namespace {

constexpr int kEntryIndexRole = Qt::UserRole + 1;

struct MaterialPresetItem {
    MaterialPreset preset;
    const char* name;
};

const MaterialPresetItem kMaterialPresets[] = {
    { MaterialPreset::Aluminum6061,      QT_TRANSLATE_NOOP("Mayo::DialogBom", "6061 Aluminum (2.70 g/cm³)") },
    { MaterialPreset::StainlessSteel304, QT_TRANSLATE_NOOP("Mayo::DialogBom", "304 Stainless Steel (7.93 g/cm³)") },
    { MaterialPreset::Steel45,           QT_TRANSLATE_NOOP("Mayo::DialogBom", "45 Steel (7.85 g/cm³)") },
    { MaterialPreset::PLA,               QT_TRANSLATE_NOOP("Mayo::DialogBom", "PLA (1.24 g/cm³)") },
    { MaterialPreset::PETG,              QT_TRANSLATE_NOOP("Mayo::DialogBom", "PETG (1.27 g/cm³)") },
    { MaterialPreset::CarbonPlate,       QT_TRANSLATE_NOOP("Mayo::DialogBom", "Carbon Plate (1.60 g/cm³)") },
    { MaterialPreset::Custom,            QT_TRANSLATE_NOOP("Mayo::DialogBom", "Custom") }
};

class NumericTableWidgetItem : public QTableWidgetItem {
public:
    NumericTableWidgetItem(const QString& text, double sortKey, int alignment = Qt::AlignRight | Qt::AlignVCenter)
        : QTableWidgetItem(text)
    {
        this->setData(Qt::UserRole, sortKey);
        this->setTextAlignment(alignment);
    }

    bool operator<(const QTableWidgetItem& other) const override
    {
        const QVariant lhs = this->data(Qt::UserRole);
        const QVariant rhs = other.data(Qt::UserRole);
        if (lhs.isValid() && rhs.isValid())
            return lhs.toDouble() < rhs.toDouble();

        return QTableWidgetItem::operator<(other);
    }
};

QString suggestBomBaseName(const GuiDocument* guiDoc)
{
    if (guiDoc && !guiDoc->document().IsNull()) {
        const QString rawName = to_QString(guiDoc->document()->name()).trimmed();
        if (!rawName.isEmpty()) {
            const QString stem = QFileInfo(rawName).completeBaseName();
            return stem.isEmpty() ? rawName : stem;
        }
    }
    return QStringLiteral("assembly");
}

} // namespace

DialogBom::DialogBom(GuiDocument* guiDoc, QWidget* parent)
    : QDialog(parent),
      m_guiDoc(guiDoc)
{
    this->setWindowTitle(tr("Bill of Materials (BOM)"));
    this->setMinimumSize(720, 440);
    this->resize(820, 520);

    auto* mainLayout = new QVBoxLayout(this);

    // Controls group: Material + Density + Scope
    auto* grpOptions = new QGroupBox(tr("Material & Scope"), this);
    auto* layoutOptions = new QVBoxLayout(grpOptions);

    auto* rowMaterial = new QHBoxLayout;
    rowMaterial->addWidget(new QLabel(tr("Material:"), grpOptions));
    m_comboPreset = new QComboBox(grpOptions);
    for (const MaterialPresetItem& item : kMaterialPresets)
        m_comboPreset->addItem(tr(item.name), static_cast<int>(item.preset));
    rowMaterial->addWidget(m_comboPreset, 1);

    rowMaterial->addSpacing(12);
    rowMaterial->addWidget(new QLabel(tr("Density:"), grpOptions));
    m_spinDensity = new QDoubleSpinBox(grpOptions);
    m_spinDensity->setRange(0.001, 100.0);
    m_spinDensity->setDecimals(3);
    m_spinDensity->setSingleStep(0.05);
    m_spinDensity->setSuffix(tr(" g/cm³"));
    m_spinDensity->setValue(BRepMassProperties::presetDensityGPerCm3(MaterialPreset::Aluminum6061));
    rowMaterial->addWidget(m_spinDensity);
    layoutOptions->addLayout(rowMaterial);

    auto* rowScopeFilter = new QHBoxLayout;
    m_radioFullAssembly = new QRadioButton(tr("Full Assembly"), grpOptions);
    m_radioSelectedItems = new QRadioButton(tr("Selected Items"), grpOptions);
    m_radioFullAssembly->setChecked(true);
    rowScopeFilter->addWidget(m_radioFullAssembly);
    rowScopeFilter->addWidget(m_radioSelectedItems);
    rowScopeFilter->addSpacing(16);

    m_editFilter = new QLineEdit(grpOptions);
    m_editFilter->setPlaceholderText(tr("Filter parts..."));
    m_editFilter->setClearButtonEnabled(true);
    rowScopeFilter->addWidget(m_editFilter, 1);
    layoutOptions->addLayout(rowScopeFilter);

    mainLayout->addWidget(grpOptions);

    // BOM Table
    m_tableWidget = new QTableWidget(this);
    m_tableWidget->setColumnCount(7);
    m_tableWidget->setHorizontalHeaderLabels({
        tr("#"),
        tr("Part Name"),
        tr("Qty"),
        tr("Dimensions L × W × H (mm)"),
        tr("Unit Vol (cm³)"),
        tr("Unit Mass (g)"),
        tr("Total Mass (g)")
    });
    m_tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableWidget->setAlternatingRowColors(false);
    m_tableWidget->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder);
    m_tableWidget->setSortingEnabled(true);
    m_tableWidget->verticalHeader()->setVisible(false);

    QHeaderView* header = m_tableWidget->horizontalHeader();
    header->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    mainLayout->addWidget(m_tableWidget, 1);

    // Summary label
    m_labelSummary = new QLabel(this);
    QFont summaryFont = m_labelSummary->font();
    summaryFont.setBold(true);
    m_labelSummary->setFont(summaryFont);
    m_labelSummary->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    mainLayout->addWidget(m_labelSummary);

    // Action buttons
    auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_btnExportCsv = btnBox->addButton(tr("Export CSV..."), QDialogButtonBox::ActionRole);
    m_btnCopyMarkdown = btnBox->addButton(tr("Copy Markdown"), QDialogButtonBox::ActionRole);
    m_btnCopyCsv = btnBox->addButton(tr("Copy CSV"), QDialogButtonBox::ActionRole);
    mainLayout->addWidget(btnBox);

    // Connections
    QObject::connect(m_comboPreset, qOverload<int>(&QComboBox::currentIndexChanged),
                     this, &DialogBom::onMaterialPresetChanged);
    QObject::connect(m_spinDensity, qOverload<double>(&QDoubleSpinBox::valueChanged),
                     this, &DialogBom::onDensitySpinChanged);
    QObject::connect(m_radioFullAssembly, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            this->rebuildBom();
    });
    QObject::connect(m_radioSelectedItems, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            this->rebuildBom();
    });
    QObject::connect(m_editFilter, &QLineEdit::textChanged, this, &DialogBom::applyFilter);
    QObject::connect(m_tableWidget, &QTableWidget::cellClicked, this, [this](int row, int) {
        this->onTableRowClicked(row);
    });
    QObject::connect(m_btnExportCsv, &QPushButton::clicked, this, &DialogBom::exportCsv);
    QObject::connect(m_btnCopyMarkdown, &QPushButton::clicked, this, &DialogBom::copyMarkdown);
    QObject::connect(m_btnCopyCsv, &QPushButton::clicked, this, &DialogBom::copyCsv);
    QObject::connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::close);

    if (m_guiDoc) {
        if (m_guiDoc->guiApplication()) {
            m_connGuiDocErased = m_guiDoc->guiApplication()->signalGuiDocumentErased.connectSlot(
                [this](GuiDocument* erased) {
                    if (erased == m_guiDoc)
                        m_guiDoc = nullptr;
                }
            );
        }
        if (!m_guiDoc->document().IsNull()) {
            QPointer<DialogBom> self(this);
            m_connEntityDestroyed = m_guiDoc->document()->signalEntityAboutToBeDestroyed.connectSlot(
                [self](TreeNodeId) {
                    QTimer::singleShot(0, self.data(), [self] {
                        if (self)
                            self->rebuildBom();
                    });
                }
            );
        }
    }

    this->rebuildBom();
}

DialogBom::~DialogBom()
{
    m_connGuiDocErased.disconnect();
    m_connEntityDestroyed.disconnect();
}

void DialogBom::rebuildBom()
{
    const double density = m_spinDensity ? m_spinDensity->value() : 2.70;
    if (!m_guiDoc || m_guiDoc->document().IsNull()) {
        m_table = BomTable{};
        m_table.densityGPerCm3 = density;
        this->populateTable();
        this->updateSummaryLabel();
        return;
    }

    const DocumentPtr doc = m_guiDoc->document();
    if (m_radioSelectedItems && m_radioSelectedItems->isChecked()) {
        std::vector<TreeNodeId> selectedNodeIds;
        if (m_guiDoc->guiApplication() && m_guiDoc->guiApplication()->selectionModel()) {
            for (const ApplicationItem& item : m_guiDoc->guiApplication()->selectionModel()->selectedItems()) {
                if (item.isDocumentTreeNode() && item.document() == doc)
                    selectedNodeIds.push_back(item.documentTreeNode().id());
            }
        }
        if (selectedNodeIds.empty()) {
            m_table = BomTable{};
            m_table.densityGPerCm3 = density;
        }
        else {
            m_table = BomExporter::build(doc, density, selectedNodeIds);
        }
    }
    else {
        m_table = BomExporter::build(doc, density);
    }

    this->populateTable();
    this->updateSummaryLabel();
}

void DialogBom::onMaterialPresetChanged(int index)
{
    const auto preset = static_cast<MaterialPreset>(m_comboPreset->itemData(index).toInt());
    if (preset == MaterialPreset::Custom)
        return;

    const double density = BRepMassProperties::presetDensityGPerCm3(preset);
    {
        [[maybe_unused]] QSignalBlocker sigBlock(m_spinDensity);
        m_spinDensity->setValue(density);
    }

    m_table = BomExporter::rescaleDensity(m_table, density);
    this->populateTable();
    this->updateSummaryLabel();
}

void DialogBom::onDensitySpinChanged(double densityGPerCm3)
{
    const int customIdx = m_comboPreset->findData(static_cast<int>(MaterialPreset::Custom));
    if (customIdx >= 0 && m_comboPreset->currentIndex() != customIdx) {
        [[maybe_unused]] QSignalBlocker sigBlock(m_comboPreset);
        m_comboPreset->setCurrentIndex(customIdx);
    }

    m_table = BomExporter::rescaleDensity(m_table, densityGPerCm3);
    this->populateTable();
    this->updateSummaryLabel();
}

void DialogBom::populateTable()
{
    const bool wasSorting = m_tableWidget->isSortingEnabled();
    const int sortCol = m_tableWidget->horizontalHeader()->sortIndicatorSection();
    const Qt::SortOrder sortOrder = m_tableWidget->horizontalHeader()->sortIndicatorOrder();

    m_tableWidget->setSortingEnabled(false);
    m_tableWidget->setRowCount(static_cast<int>(m_table.entries.size()));

    for (int i = 0; i < static_cast<int>(m_table.entries.size()); ++i) {
        const BomEntry& entry = m_table.entries[static_cast<size_t>(i)];

        auto* itemIndex = new NumericTableWidgetItem(
            QString::number(i + 1),
            static_cast<double>(i + 1),
            Qt::AlignCenter
        );
        itemIndex->setData(kEntryIndexRole, i);

        auto* itemName = new QTableWidgetItem(to_QString(entry.partName));

        auto* itemQty = new NumericTableWidgetItem(
            QString::number(entry.quantity),
            static_cast<double>(entry.quantity),
            Qt::AlignRight | Qt::AlignVCenter
        );

        const QString dimText = QStringLiteral("%1 × %2 × %3")
            .arg(entry.lengthXmm, 0, 'f', 2)
            .arg(entry.lengthYmm, 0, 'f', 2)
            .arg(entry.lengthZmm, 0, 'f', 2);
        const double bboxVol = entry.lengthXmm * entry.lengthYmm * entry.lengthZmm;
        auto* itemDims = new NumericTableWidgetItem(
            dimText,
            bboxVol,
            Qt::AlignRight | Qt::AlignVCenter
        );

        auto* itemUnitVol = new NumericTableWidgetItem(
            entry.hasSolidVolume ? QString::number(entry.unitVolumeCm3, 'f', 3) : tr("N/A"),
            entry.hasSolidVolume ? entry.unitVolumeCm3 : -1.0
        );
        auto* itemUnitMass = new NumericTableWidgetItem(
            entry.hasSolidVolume ? QString::number(entry.unitMassG, 'f', 2) : tr("N/A"),
            entry.hasSolidVolume ? entry.unitMassG : -1.0
        );
        auto* itemTotalMass = new NumericTableWidgetItem(
            entry.hasSolidVolume ? QString::number(entry.totalMassG, 'f', 2) : tr("N/A"),
            entry.hasSolidVolume ? entry.totalMassG : -1.0
        );

        m_tableWidget->setItem(i, 0, itemIndex);
        m_tableWidget->setItem(i, 1, itemName);
        m_tableWidget->setItem(i, 2, itemQty);
        m_tableWidget->setItem(i, 3, itemDims);
        m_tableWidget->setItem(i, 4, itemUnitVol);
        m_tableWidget->setItem(i, 5, itemUnitMass);
        m_tableWidget->setItem(i, 6, itemTotalMass);
    }

    m_tableWidget->setSortingEnabled(wasSorting);
    if (wasSorting && sortCol >= 0 && sortCol < m_tableWidget->columnCount())
        m_tableWidget->sortItems(sortCol, sortOrder);

    this->applyFilter(m_editFilter ? m_editFilter->text() : QString());

    const bool hasEntries = !m_table.entries.empty();
    if (m_btnExportCsv)
        m_btnExportCsv->setEnabled(hasEntries);
    if (m_btnCopyMarkdown)
        m_btnCopyMarkdown->setEnabled(hasEntries);
    if (m_btnCopyCsv)
        m_btnCopyCsv->setEnabled(hasEntries);
}

void DialogBom::updateSummaryLabel()
{
    m_labelSummary->setText(
        tr("Unique parts: %1 | Total instances: %2 | Total volume: %3 cm³ | Total mass: %4 g (%5 kg)")
            .arg(m_table.totalUniqueParts)
            .arg(m_table.totalInstances)
            .arg(m_table.totalVolumeCm3, 0, 'f', 3)
            .arg(m_table.totalMassG, 0, 'f', 2)
            .arg(m_table.totalMassG / 1000.0, 0, 'f', 4)
    );
}

void DialogBom::applyFilter(const QString& text)
{
    const QString needle = text.trimmed();
    const int rowCount = m_tableWidget->rowCount();
    for (int row = 0; row < rowCount; ++row) {
        if (needle.isEmpty()) {
            m_tableWidget->setRowHidden(row, false);
            continue;
        }
        const QTableWidgetItem* nameItem = m_tableWidget->item(row, 1);
        const bool match = nameItem && nameItem->text().contains(needle, Qt::CaseInsensitive);
        m_tableWidget->setRowHidden(row, !match);
    }
}

void DialogBom::onTableRowClicked(int row)
{
    if (!m_guiDoc || m_guiDoc->document().IsNull() || row < 0 || row >= m_tableWidget->rowCount())
        return;

    if (!m_guiDoc->guiApplication() || !m_guiDoc->guiApplication()->selectionModel())
        return;

    const QTableWidgetItem* idxItem = m_tableWidget->item(row, 0);
    if (!idxItem)
        return;

    const int entryIdx = idxItem->data(kEntryIndexRole).toInt();
    if (entryIdx < 0 || entryIdx >= static_cast<int>(m_table.entries.size()))
        return;

    const DocumentPtr doc = m_guiDoc->document();
    const BomEntry& entry = m_table.entries[static_cast<size_t>(entryIdx)];

    std::vector<ApplicationItem> items;
    items.reserve(entry.nodeIds.size());
    for (TreeNodeId nodeId : entry.nodeIds) {
        if (nodeId != 0)
            items.emplace_back(DocumentTreeNode{ doc, nodeId });
    }

    ApplicationItemSelectionModel* selModel = m_guiDoc->guiApplication()->selectionModel();
    selModel->clear();
    if (!items.empty())
        selModel->add(items);
}

void DialogBom::exportCsv()
{
    if (m_table.entries.empty())
        return;

    auto appModule = AppModule::get();
    const FilePath lastDir = appModule->properties()->lastOpenDir.value();
    const QString defaultFileName = suggestBomBaseName(m_guiDoc) + QStringLiteral("_bom.csv");
    const QString initialPath = !lastDir.empty()
        ? QDir(filepathTo<QString>(lastDir)).filePath(defaultFileName)
        : defaultFileName;

    const QString chosen = QFileDialog::getSaveFileName(
        this,
        tr("Export BOM to CSV"),
        initialPath,
        tr("CSV Files (*.csv);;All Files (*.*)")
    );
    if (chosen.isEmpty())
        return;

    QFile file(chosen);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::critical(
            this,
            tr("Export CSV"),
            tr("Failed to open file for writing:\n%1").arg(chosen)
        );
        return;
    }

    const std::string csvData = BomExporter::toCsvUtf8(m_table, true);
    const qint64 written = file.write(csvData.data(), static_cast<qint64>(csvData.size()));
    file.close();
    if (written != static_cast<qint64>(csvData.size())) {
        QMessageBox::critical(
            this,
            tr("Export CSV"),
            tr("Failed to write complete BOM data to:\n%1").arg(chosen)
        );
        return;
    }

    appModule->properties()->lastOpenDir.setValue(filepathFrom(chosen).parent_path());
    appModule->emitInfo(to_stdString(tr("Exported BOM CSV: %1").arg(chosen)));
}

void DialogBom::copyMarkdown()
{
    if (m_table.entries.empty())
        return;

    if (QClipboard* clipboard = QApplication::clipboard()) {
        const std::string md = BomExporter::toMarkdown(m_table);
        clipboard->setText(QString::fromUtf8(md.data(), static_cast<int>(md.size())));
    }
}

void DialogBom::copyCsv()
{
    if (m_table.entries.empty())
        return;

    if (QClipboard* clipboard = QApplication::clipboard()) {
        const std::string csv = BomExporter::toCsvUtf8(m_table, false);
        clipboard->setText(QString::fromUtf8(csv.data(), static_cast<int>(csv.size())));
    }
}

} // namespace Mayo
