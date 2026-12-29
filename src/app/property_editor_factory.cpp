/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "property_editor_factory.h"

#include "../base/property_builtins.h"
#include "../base/property_enumeration.h"
#include "../base/signal.h"
#include "../base/unit_system.h"
#include "../qtcommon/filepath_conv.h"
#include "../qtcommon/qstring_conv.h"
#include "../qtcommon/qtcore_utils.h"
#include "app_module.h"
#include "qstring_utils.h"
#include "qtgui_utils.h"
#include "qtwidgets_utils.h"

#include <QtCore/QFileInfo>
#include <QtGui/QKeySequence>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QColorDialog>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QKeySequenceEdit>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLayout>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QToolButton>

#include <limits>
#include <string_view>

namespace Mayo {

class PropertyEditorI18N { Q_DECLARE_TR_FUNCTIONS(Mayo::PropertyEditorI18N) };

namespace {

// Helper that returns an empty widget with stretch-based horizontal space
QWidget* hSpacerWidget(QWidget* parent, int stretch = 1)
{
    auto widget = new QWidget(parent);
    QSizePolicy sp = widget->sizePolicy();
    sp.setHorizontalStretch(stretch);
    widget->setSizePolicy(sp);
    return widget;
}

// Base interface of all property editors
struct InterfacePropertyEditor {
    virtual ~InterfacePropertyEditor() = default;
    virtual void syncWithProperty() = 0;
};

struct PropertyBoolEditor : public InterfacePropertyEditor, public QCheckBox {
    PropertyBoolEditor(PropertyBool* property, QWidget* parentWidget)
        : QCheckBox(parentWidget), m_property(property)
    {
        QObject::connect(this, &QCheckBox::toggled, [=](bool on) {
            property->setValue(on);
            this->setText(QStringUtils::yesNoText(on));
        });
    }

    void syncWithProperty() override {
        this->setText(QStringUtils::yesNoText(*m_property));
        this->setChecked(*m_property);
    }

    PropertyBool* m_property;
};

struct PropertyIntEditor : public InterfacePropertyEditor, public QSpinBox {
    PropertyIntEditor(PropertyInt* property, QWidget* parentWidget)
        : QSpinBox(parentWidget), m_property(property)
    {
        if (property->constraintsEnabled()) {
            this->setRange(property->minimum(), property->maximum());
            this->setSingleStep(property->singleStep());
        }
        else {
            this->setRange(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
            this->setButtonSymbols(QAbstractSpinBox::NoButtons);
        }

        QObject::connect(this, qOverload<int>(&QSpinBox::valueChanged), [=](int val) {
            property->setValue(val);
        });
    }

    void syncWithProperty() override {
        this->setValue(m_property->value());
    }

    PropertyInt* m_property;
};

struct PropertyDoubleEditor : public InterfacePropertyEditor, public QDoubleSpinBox {
    PropertyDoubleEditor(PropertyDouble* property, QWidget* parentWidget)
        : QDoubleSpinBox(parentWidget), m_property(property)
    {
        if (property->constraintsEnabled()) {
            this->setRange(property->minimum(), property->maximum());
            this->setSingleStep(property->singleStep());
        }
        else {
            this->setRange(std::numeric_limits<double>::min(), std::numeric_limits<double>::max());
            this->setButtonSymbols(QAbstractSpinBox::NoButtons);
        }

        this->setDecimals(AppModule::get()->properties()->unitSystemDecimals.value());
        QObject::connect(this, qOverload<double>(&QDoubleSpinBox::valueChanged), [=](double val) {
            property->setValue(val);
        });
    }

    void syncWithProperty() override {
        this->setValue(m_property->value());
    }

    PropertyDouble* m_property;
};

struct PropertyCheckStateEditor : public InterfacePropertyEditor, public QCheckBox {
    PropertyCheckStateEditor(PropertyCheckState* property, QWidget* parentWidget)
        : QCheckBox(parentWidget), m_property(property)
    {
        //this->setTristate();
        QObject::connect(this, &QCheckBox::stateChanged, [=](int state) {
            auto estate = QtCoreUtils::toCheckState(Qt::CheckState(state));
            property->setValue(estate);
            this->setText(QStringUtils::yesNoText(estate));
        });
    }

    void syncWithProperty() override {
        this->setText(QStringUtils::yesNoText(*m_property));
        this->setCheckState(QtCoreUtils::toQtCheckState(*m_property));
    }

    PropertyCheckState* m_property;
};

struct PropertyStringEditor : public InterfacePropertyEditor, public QLineEdit {
    PropertyStringEditor(PropertyString* property, QWidget* parentWidget)
        : QLineEdit(parentWidget), m_property(property)
    {
        QObject::connect(this, &QLineEdit::textChanged, [=](const QString& text) {
            property->setValue(to_stdString(text));
        });
    }

    void syncWithProperty() override {
        this->setText(to_QString(m_property->value()));
    }

    PropertyString* m_property;
};

bool isShortcutStringProperty(const Property* property)
{
    if (!property || dynamic_cast<const PropertyString*>(property) == nullptr)
        return false;

    constexpr std::string_view prefix = "shortcut";
    const std::string_view key = property->name().key;
    return key.size() >= prefix.size() && key.substr(0, prefix.size()) == prefix;
}

struct PropertyKeySequenceEditor : public InterfacePropertyEditor, public QWidget {
    PropertyKeySequenceEditor(PropertyString* property, QWidget* parentWidget)
        : QWidget(parentWidget), m_property(property)
    {
        auto frameLayout = new QHBoxLayout(this);
        frameLayout->setContentsMargins(0, 0, 0, 0);
        frameLayout->setSpacing(4);

        m_keySeqEdit = new QKeySequenceEdit(this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        m_keySeqEdit->setMaximumSequenceLength(1);
#endif
        m_keySeqEdit->setMinimumWidth(160);
        m_keySeqEdit->setMaximumWidth(220);

        m_btnClear = new QToolButton(this);
        m_btnClear->setText(QStringLiteral("\u00D7"));
        m_btnClear->setToolTip(PropertyEditorI18N::tr("Clear shortcut"));
        m_btnClear->setAutoRaise(true);

        frameLayout->addWidget(m_keySeqEdit);
        frameLayout->addWidget(m_btnClear);
        frameLayout->addWidget(hSpacerWidget(this));

        QObject::connect(
            m_keySeqEdit, &QKeySequenceEdit::keySequenceChanged,
            this, [this](const QKeySequence& seq) {
                QKeySequence singleSeq = seq;
                if (singleSeq.count() > 1) {
                    singleSeq = QKeySequence(singleSeq[0]);
                    [[maybe_unused]] QSignalBlocker sigBlocker(m_keySeqEdit);
                    m_keySeqEdit->setKeySequence(singleSeq);
                }

                const std::string portable = to_stdString(singleSeq.toString(QKeySequence::PortableText));
                if (m_property->value() != portable)
                    m_property->setValue(portable);

                this->updateConflictState();
            }
        );

        QObject::connect(m_btnClear, &QAbstractButton::clicked, this, [this] {
            {
                [[maybe_unused]] QSignalBlocker sigBlocker(m_keySeqEdit);
                m_keySeqEdit->clear();
            }
            if (!m_property->value().empty())
                m_property->setValue({});

            this->updateConflictState();
        });

        if (PropertyGroup* group = m_property->group()) {
            m_connGroupPropertyChanged = group->signalPropertyChanged.connectSlot(
                [this](const Property* changedProp) {
                    if (changedProp && isShortcutStringProperty(changedProp))
                        this->updateConflictState();
                }
            );
        }
    }

    ~PropertyKeySequenceEditor() override
    {
        m_connGroupPropertyChanged.disconnect();
    }

    void syncWithProperty() override
    {
        const QKeySequence seq = QKeySequence::fromString(
            to_QString(m_property->value()),
            QKeySequence::PortableText
        );
        if (m_keySeqEdit->keySequence() != seq) {
            [[maybe_unused]] QSignalBlocker sigBlocker(m_keySeqEdit);
            m_keySeqEdit->setKeySequence(seq);
        }
        this->updateConflictState();
    }

    bool hasDuplicateShortcut() const
    {
        const QKeySequence currentSeq = QKeySequence::fromString(
            to_QString(m_property->value()),
            QKeySequence::PortableText
        );
        if (currentSeq.isEmpty())
            return false;

        auto fnHasConflictInGroup = [&](const PropertyGroup* group) -> bool {
            if (!group)
                return false;

            for (const Property* sibling : group->properties()) {
                if (!sibling || sibling == m_property || !isShortcutStringProperty(sibling))
                    continue;

                const auto* siblingStr = static_cast<const PropertyString*>(sibling);
                const QKeySequence otherSeq = QKeySequence::fromString(
                    to_QString(siblingStr->value()),
                    QKeySequence::PortableText
                );
                if (!otherSeq.isEmpty() && otherSeq == currentSeq)
                    return true;
            }
            return false;
        };

        if (const PropertyGroup* group = m_property->group())
            return fnHasConflictInGroup(group);

        if (const AppModule* appModule = AppModule::get())
            return fnHasConflictInGroup(appModule->properties());

        return false;
    }

    void updateConflictState()
    {
        m_btnClear->setEnabled(!m_property->value().empty());
        if (this->hasDuplicateShortcut()) {
            const QString tip = PropertyEditorI18N::tr("Conflicts with another shortcut");
            m_keySeqEdit->setStyleSheet(
                QStringLiteral("QKeySequenceEdit QLineEdit { border: 1px solid #E53935; border-radius: 2px; }")
            );
            m_keySeqEdit->setToolTip(tip);
            this->setToolTip(tip);
        }
        else {
            m_keySeqEdit->setStyleSheet(QString());
            m_keySeqEdit->setToolTip(QString());
            this->setToolTip(QString());
        }
    }

    PropertyString* m_property = nullptr;
    QKeySequenceEdit* m_keySeqEdit = nullptr;
    QToolButton* m_btnClear = nullptr;
    SignalConnectionHandle m_connGroupPropertyChanged;
};

struct PropertyFilePathEditor : public InterfacePropertyEditor, public QWidget {
    PropertyFilePathEditor(PropertyFilePath* property, QWidget* parentWidget)
        : QWidget(parentWidget), m_property(property)
    {
        auto frameLayout = new QHBoxLayout(this);
        frameLayout->setContentsMargins(0, 0, 0, 0);
        frameLayout->setSpacing(2);

        m_lineEdit = new QLineEdit(this);
        m_lineEdit->setClearButtonEnabled(true);

        auto btnBrowse = new QToolButton(this);
        btnBrowse->setText(QStringLiteral("..."));
        btnBrowse->setToolTip(PropertyEditorI18N::tr("Browse file ..."));

        QObject::connect(m_lineEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
            const FilePath fp = filepathFrom(text);
            if (m_property->value() != fp)
                m_property->setValue(fp);
        });
        QObject::connect(m_lineEdit, &QLineEdit::editingFinished, this, [this] {
            const FilePath fp = filepathFrom(m_lineEdit->text().trimmed());
            if (m_property->value() != fp)
                m_property->setValue(fp);
        });
        QObject::connect(btnBrowse, &QAbstractButton::clicked, this, [this] {
            const QString currentPath = filepathTo<QString>(m_property->value());
            const QString initialDir =
                !currentPath.isEmpty() ? QFileInfo(currentPath).absolutePath() : QString();
            const QString filter = PropertyEditorI18N::tr("Executable files (*.exe);;All files (*.*)");
            const QString chosen = QFileDialog::getOpenFileName(
                this,
                PropertyEditorI18N::tr("Select File"),
                initialDir,
                filter
            );
            if (!chosen.isEmpty()) {
                m_property->setValue(filepathFrom(chosen));
                this->syncWithProperty();
            }
        });

        frameLayout->addWidget(m_lineEdit, 1);
        frameLayout->addWidget(btnBrowse);
    }

    void syncWithProperty() override {
        [[maybe_unused]] QSignalBlocker sigBlocker(m_lineEdit);
        m_lineEdit->setText(filepathTo<QString>(m_property->value()));
    }

    PropertyFilePath* m_property;
    QLineEdit* m_lineEdit = nullptr;
};

struct PropertyEnumerationEditor : public InterfacePropertyEditor, public QComboBox {
    PropertyEnumerationEditor(PropertyEnumeration* property, QWidget* parentWidget)
        : QComboBox(parentWidget), m_property(property)
    {
        for (const Enumeration::Item& enumItem : property->enumeration().items()) {
            this->addItem(to_QString(enumItem.name.tr()), enumItem.value);
            const QString itemDescr = to_QString(property->findDescription(enumItem.value));
            if (!itemDescr.isEmpty()) {
                const int itemIndex = this->count() - 1;
                this->setItemData(itemIndex, itemDescr, Qt::ToolTipRole);
            }
        }

        QObject::connect(this, qOverload<int>(&QComboBox::activated), [=](int index) {
            property->setValue(this->itemData(index).toInt());
        });
    }

    void syncWithProperty() override {
        this->setCurrentIndex(this->findData(m_property->value()));
    }

    PropertyEnumeration* m_property;
};

struct PropertyOccColorEditor : public InterfacePropertyEditor, public QWidget {
    PropertyOccColorEditor(PropertyOccColor* property, QWidget* parentWidget)
        : QWidget(parentWidget), m_property(property)
    {
        QWidget* frame = this;
        auto frameLayout = new QHBoxLayout(frame);
        frameLayout->setContentsMargins(0, 0, 0, 0);

        m_labelColor = new QLabel(frame);
        m_labelRgb = new QLabel(frame);
        auto btnColor = new QToolButton(frame);
        btnColor->setText("...");
        btnColor->setToolTip(PropertyEditorI18N::tr("Choose color ..."));

        QObject::connect(btnColor, &QAbstractButton::clicked, [=]{
            auto dlg = new QColorDialog(frame);
            dlg->setCurrentColor(QtGuiUtils::toQColor(property->value()));
            QObject::connect(dlg, &QColorDialog::colorSelected, [=](const QColor& c) {
                property->setValue(QtGuiUtils::toColor<Quantity_Color>(c));
                this->syncWithProperty();
            });
            QtWidgetsUtils::asyncDialogExec(dlg);
        });

        frameLayout->addWidget(m_labelColor);
        frameLayout->addWidget(m_labelRgb);
        frameLayout->addWidget(btnColor);
        frameLayout->addWidget(hSpacerWidget(frame));
    }

    void syncWithProperty() override {
        const QColor qtColor = QtGuiUtils::toQColor(m_property->value());
        m_labelColor->setPixmap(IPropertyEditorFactory::colorSquarePixmap(qtColor));
        m_labelRgb->setText(QStringUtils::text(m_property->value()));
    }

    PropertyOccColor* m_property;
    QLabel* m_labelColor = nullptr;
    QLabel* m_labelRgb = nullptr;
};

// Helper generic interface over a XYZ-value property type to get/set the coordinates with gp_XYZ
template<typename PropertyCoordsType> class IProperty3dCoords {
    // Expected functions
    //     static const gp_XYZ& coords(const PROPERTY_COORDS_TYPE* prop);
    //     static void setCoords(PROPERTY_COORDS_TYPE* prop, const gp_XYZ& coords);
};

// Partial specialization of IProperty3dCoords for PropertyOccPnt
template<> struct IProperty3dCoords<PropertyOccPnt> {
    static const gp_XYZ& coords(const PropertyOccPnt* prop) { return prop->value().XYZ(); }
    static void setCoords(PropertyOccPnt* prop, const gp_XYZ& coords) { prop->setValue(coords); }
};

// Partial specialization of IProperty3dCoords for PropertyOccVec
template<> struct IProperty3dCoords<PropertyOccVec> {
    static const gp_XYZ& coords(const PropertyOccVec* prop) { return prop->value().XYZ(); }
    static void setCoords(PropertyOccVec* prop, const gp_XYZ& coords) { prop->setValue(coords); }
};

// Generic editor of XYZ-value properties
// The property type must provide a partial specialization of IProperty3dCoords
template<typename PropertyXyzType>
struct Property3dCoordsEditor : public InterfacePropertyEditor, public QWidget {
    using PropertyCoordsType = PropertyXyzType;
    using IProperty3dCoordsType = IProperty3dCoords<PropertyCoordsType>;
    enum class Coord { X, Y, Z };

    Property3dCoordsEditor(PropertyCoordsType* property, QWidget* parentWidget)
        : QWidget(parentWidget), m_property(property)
    {
        QWidget* frame = this;
        auto frameLayout = new QHBoxLayout(frame);
        frameLayout->setContentsMargins(0, 0, 0, 0);
        m_xCoordEditor = createCoordEditor(frame, property, Coord::X);
        m_yCoordEditor = createCoordEditor(frame, property, Coord::Y);
        m_zCoordEditor = createCoordEditor(frame, property, Coord::Z);
        frameLayout->addWidget(new QLabel("X", frame));
        frameLayout->addWidget(m_xCoordEditor);
        frameLayout->addWidget(new QLabel("Y", frame));
        frameLayout->addWidget(m_yCoordEditor);
        frameLayout->addWidget(new QLabel("Z", frame));
        frameLayout->addWidget(m_zCoordEditor);
        frameLayout->addWidget(hSpacerWidget(frame));
    }

    void syncWithProperty() override {
        auto fnSetEditorCoord = [](QDoubleSpinBox* editor, double coord){
            auto appModule = AppModule::get();
            auto trRes = UnitSystem::translate(appModule->properties()->unitSystemSchema, coord * Quantity_Millimeter);
            QSignalBlocker _(editor);
            editor->setValue(trRes.value);
        };

        fnSetEditorCoord(m_xCoordEditor, IProperty3dCoordsType::coords(m_property).X());
        fnSetEditorCoord(m_yCoordEditor, IProperty3dCoordsType::coords(m_property).Y());
        fnSetEditorCoord(m_zCoordEditor, IProperty3dCoordsType::coords(m_property).Z());
    }

    static QDoubleSpinBox* createCoordEditor(QWidget* parentWidget, PropertyCoordsType* property, Coord specCoord)
    {
        auto editor = new QDoubleSpinBox(parentWidget);
        auto appModule = AppModule::get();
        auto trRes = UnitSystem::translate(appModule->properties()->unitSystemSchema, 1., Unit::Length);
        //editor->setSuffix(QString::fromUtf8(trRes.strUnit));
        editor->setDecimals(appModule->properties()->unitSystemDecimals);
        editor->setButtonSymbols(QDoubleSpinBox::NoButtons);
        editor->setRange(-std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
        QSizePolicy sp = editor->sizePolicy();
        sp.setHorizontalPolicy(QSizePolicy::Expanding);
        editor->setSizePolicy(sp);
        editor->setMinimumWidth(25);
        QObject::connect(editor, qOverload<double>(&QDoubleSpinBox::valueChanged), [=](double value) {
            const double f = trRes.factor;
            value = qFuzzyCompare(f, 1.) ? value : value * f;
            gp_XYZ coords = IProperty3dCoordsType::coords(property);
            switch (specCoord) {
            case Coord::X: coords.SetX(value); break;
            case Coord::Y: coords.SetY(value); break;
            case Coord::Z: coords.SetZ(value); break;
            }

            IProperty3dCoordsType::setCoords(property, coords);
        });
        return editor;
    }

    PropertyCoordsType* m_property;
    QDoubleSpinBox* m_xCoordEditor = nullptr;
    QDoubleSpinBox* m_yCoordEditor = nullptr;
    QDoubleSpinBox* m_zCoordEditor = nullptr;
};

struct PropertyQuantityEditor : public InterfacePropertyEditor, public QDoubleSpinBox {
    PropertyQuantityEditor(BasePropertyQuantity* property, QWidget* parentWidget)
        : QDoubleSpinBox(parentWidget), m_property(property)
    {
        const UnitSystem::TranslateResult trRes = IPropertyEditorFactory::unitTranslate(property);
        this->setSuffix(QString::fromUtf8(trRes.strUnit));
        this->setDecimals(AppModule::get()->properties()->unitSystemDecimals.value());
        const double rangeMin =
                property->constraintsEnabled() ?
                    property->minimum() : std::numeric_limits<double>::min();
        const double rangeMax =
                property->constraintsEnabled() ?
                    property->maximum() : std::numeric_limits<double>::max();
        this->setRange(rangeMin, rangeMax);
        QObject::connect(this, &QDoubleSpinBox::editingFinished, [=]{
            double value = this->value();
            const double f = trRes.factor;
            value = qFuzzyCompare(f, 1.) ? value : value * f;
            if (!qFuzzyCompare(property->quantityValue(), value))
                property->setQuantityValue(value);
        });
    }

    void syncWithProperty() override {
        const UnitSystem::TranslateResult trRes = IPropertyEditorFactory::unitTranslate(m_property);
        this->setValue(trRes.value);
    }

    BasePropertyQuantity* m_property;
};

} // namespace

DefaultPropertyEditorFactory::DefaultPropertyEditorFactory()
{
    this->registerPropertyEditor<PropertyBool, PropertyBoolEditor>();
    this->registerPropertyEditor<PropertyInt, PropertyIntEditor>();
    this->registerPropertyEditor<PropertyDouble, PropertyDoubleEditor>();
    this->registerPropertyEditor<PropertyCheckState, PropertyCheckStateEditor>();
    this->registerPropertyEditor<PropertyString, PropertyStringEditor>();
    this->registerPropertyEditor<PropertyFilePath, PropertyFilePathEditor>();
    this->registerPropertyEditor<PropertyOccColor, PropertyOccColorEditor>();
    this->registerPropertyEditor<PropertyOccPnt, Property3dCoordsEditor<PropertyOccPnt>>();
    this->registerPropertyEditor<PropertyOccVec, Property3dCoordsEditor<PropertyOccVec>>();
    this->registerPropertyEditor<PropertyEnumeration, PropertyEnumerationEditor>();
    this->registerPropertyEditor<BasePropertyQuantity, PropertyQuantityEditor>();
}

QWidget* DefaultPropertyEditorFactory::createEditor(Property* property, QWidget* parentWidget) const
{
    if (!property)
        return nullptr;

    QWidget* editor = nullptr;
    if (isShortcutStringProperty(property)) {
        editor = new PropertyKeySequenceEditor(static_cast<PropertyString*>(property), parentWidget);
    }
    else {
        auto itCreator = m_mapCreator.find(property->dynTypeName());
        if (itCreator != m_mapCreator.cend()) {
            auto& fnCreateEditor = itCreator->second;
            editor = fnCreateEditor(property, parentWidget);
        }
    }

    this->syncEditorWithProperty(editor);
    return editor;
}

void DefaultPropertyEditorFactory::syncEditorWithProperty(QWidget* editor) const
{
    auto intf = dynamic_cast<InterfacePropertyEditor*>(editor);
    if (intf) {
        [[maybe_unused]] QSignalBlocker sigBlocker(editor);
        intf->syncWithProperty();
    }
}

UnitSystem::TranslateResult IPropertyEditorFactory::unitTranslate(const BasePropertyQuantity* property)
{
    if (!property)
        return {};

    if (property->quantityUnit() == Unit::Angle) {
        auto propAngle = static_cast<const PropertyAngle*>(property);
        return UnitSystem::degrees(propAngle->quantity());
    }

    return UnitSystem::translate(
        AppModule::get()->properties()->unitSystemSchema,
        property->quantityValue(),
        property->quantityUnit()
    );
}

QPixmap IPropertyEditorFactory::colorSquarePixmap(const QColor& c, int sideLen)
{
    QPixmap pixColor(sideLen, sideLen);
    pixColor.fill(c);
    return pixColor;
}

} // namespace Mayo
