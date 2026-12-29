/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#if defined(_MSC_VER) && !defined(_USE_MATH_DEFINES)
#  define _USE_MATH_DEFINES
#endif

#include "test_app_widgets.h"

#include "../src/app/app_module.h"
#include "../src/app/assembly_context_menu.h"
#include "../src/app/commands_api.h"
#include "../src/app/dialog_command_palette.h"
#include "../src/app/dialog_interference.h"
#include "../src/app/dialog_mass_properties.h"
#include "../src/app/external_tools.h"
#include "../src/app/mainwindow.h"
#include "../src/app/property_editor_factory.h"
#include "../src/app/qtgui_utils.h"
#include "../src/app/qtopengl_utils.h"
#include "../src/app/shortcut_guard.h"
#include "../src/app/single_instance.h"
#include "../src/app/theme.h"
#include "../src/app/viewport_screenshot.h"
#include "../src/app/widget_clip_planes.h"
#include "../src/app/widget_gui_document.h"
#include "../src/app/widget_main_control.h"
#include "../src/app/widget_measure.h"
#include "../src/app/widget_model_tree.h"
#include "../src/app/widget_model_tree_builder_mesh.h"
#include "../src/app/widget_model_tree_builder_xde.h"
#include "../src/app/widget_mouse_gesture.h"
#include "../src/app/widget_occ_view.h"
#include "../src/app/widget_occ_view_controller.h"
#include "../src/base/application.h"
#include "../src/base/application_item.h"
#include "../src/base/brep_utils.h"
#include "../src/base/caf_utils.h"
#include "../src/base/io_system.h"
#include "../src/base/math_const.h"
#include "../src/base/text_id.h"
#include "../src/base/xcaf.h"
#include "../src/graphics/graphics_mesh_object_driver.h"
#include "../src/graphics/graphics_point_cloud_object_driver.h"
#include "../src/graphics/graphics_shape_object_driver.h"
#include "../src/graphics/graphics_utils.h"
#include "../src/gui/gui_application.h"
#include "../src/gui/gui_document.h"
#include "../src/gui/v3d_view_camera_animation.h"
#include "../src/io_occ/io_occ.h"
#include "../src/measure/measure_mass_properties.h"
#include "../src/qtbackend/qsettings_storage.h"
#include "../src/qtbackend/qt_app_translator.h"
#include "../src/qtbackend/qt_signal_thread_helper.h"
#include "../src/qtcommon/filepath_conv.h"
#include "../src/qtcommon/qstring_conv.h"

#include <AIS_ColoredShape.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <V3d_Viewer.hxx>

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMimeData>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QTranslator>
#include <QtCore/QVersionNumber>
#include <QtCore/QXmlStreamReader>
#include <QtGui/QClipboard>
#include <QtGui/QFocusEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLFunctions>
#include <QtGui/QWheelEvent>
#include <QtTest/QtTest>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QKeySequenceEdit>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QTableWidget>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QTreeWidget>
#include <QtWidgets/QVBoxLayout>

#include <gsl/util>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace Mayo {

void setFunctionCreateGraphicsDriver(std::function<OccHandle<Graphic3d_GraphicDriver>()> fn);
OccHandle<Graphic3d_GraphicDriver> graphicsCreateDriver();

namespace {

std::unique_ptr<Theme> s_testTheme;
std::unique_ptr<QTemporaryDir> s_tempSettingsDir;

std::string queryGlVersionString()
{
    QOpenGLContext glContext;
    if (!glContext.create())
        return {};

    QOffscreenSurface surface;
    surface.create();
    if (!glContext.makeCurrent(&surface))
        return {};

    auto glVersion = glContext.functions()->glGetString(GL_VERSION);
    return glVersion ? reinterpret_cast<const char*>(glVersion) : std::string{};
}

QString resolveRepoPath(const QString& relPath)
{
    const QString candidates[] = {
        QDir::current().filePath(relPath),
        QDir(QCoreApplication::applicationDirPath()).filePath(relPath),
        QDir(QCoreApplication::applicationDirPath()).filePath("../" + relPath),
#ifdef MAYO_SOURCE_DIR
        QDir(QStringLiteral(MAYO_SOURCE_DIR)).filePath(relPath),
#endif
    };
    for (const QString& path : candidates) {
        if (QFileInfo::exists(path))
            return QFileInfo(path).absoluteFilePath();
    }
    return {};
}

struct TsEntry {
    QString type;
    QString translation;
};

using TsMap = std::map<QPair<QString, QString>, TsEntry>;

bool parseTsFile(const QString& filePath, TsMap* outEntries, QStringList* outUnfinished, QStringList* outEmpty)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QXmlStreamReader xml(&file);
    QString currentContext;
    QString currentSource;
    QString currentType;
    QString currentTranslation;
    bool inContext = false;
    bool inMessage = false;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const QStringRef name = xml.name();
            if (name == QLatin1String("context")) {
                inContext = true;
                currentContext.clear();
            }
            else if (inContext && name == QLatin1String("name") && !inMessage) {
                currentContext = xml.readElementText();
            }
            else if (inContext && name == QLatin1String("message")) {
                inMessage = true;
                currentSource.clear();
                currentType.clear();
                currentTranslation.clear();
            }
            else if (inMessage && name == QLatin1String("source")) {
                currentSource = xml.readElementText(QXmlStreamReader::IncludeChildElements);
            }
            else if (inMessage && name == QLatin1String("translation")) {
                currentType = xml.attributes().value(QLatin1String("type")).toString();
                currentTranslation = xml.readElementText(QXmlStreamReader::IncludeChildElements);
            }
        }
        else if (xml.isEndElement()) {
            const QStringRef name = xml.name();
            if (name == QLatin1String("message") && inMessage) {
                inMessage = false;
                if (outEntries)
                    (*outEntries)[{currentContext, currentSource}] = {currentType, currentTranslation};

                const bool isActive = currentType != QLatin1String("vanished") && currentType != QLatin1String("obsolete");
                if (isActive && currentType == QLatin1String("unfinished") && outUnfinished)
                    outUnfinished->append(currentContext + "::" + currentSource);
                if (isActive && currentTranslation.trimmed().isEmpty() && outEmpty)
                    outEmpty->append(currentContext + "::" + currentSource);
            }
            else if (name == QLatin1String("context")) {
                inContext = false;
            }
        }
    }

    return !xml.hasError();
}

} // namespace

Theme* mayoTheme()
{
    return s_testTheme.get();
}

void TestAppWidgets::initTestCase()
{
    setGlobalSignalThreadHelper(std::make_unique<QtSignalThreadHelper>());
    TextId::addTranslatorFunction(&qtAppTranslate);

    s_tempSettingsDir = std::make_unique<QTemporaryDir>();
    QVERIFY(s_tempSettingsDir->isValid());
    const QString iniPath = s_tempSettingsDir->filePath("mayo-test.ini");
    AppModule::get()->settings()->setStorage(std::make_unique<QSettingsStorage>(iniPath, QSettings::IniFormat));
    AppModule::get()->settings()->resetAll();

    s_testTheme.reset(createTheme("dark"));
    QVERIFY(s_testTheme != nullptr);
    s_testTheme->setup();

    const QColor bkgStart = mayoTheme()->color(Theme::Color::View3d_BackgroundGradientStart);
    const QColor bkgEnd = mayoTheme()->color(Theme::Color::View3d_BackgroundGradientEnd);
    GuiDocument::setDefaultGradientBackground({
        QtGuiUtils::toPreferredColorSpace(bkgStart),
        QtGuiUtils::toPreferredColorSpace(bkgEnd),
        Aspect_GFM_VER
    });

    WidgetModelTree::addPrototypeBuilder(std::make_unique<WidgetModelTreeBuilder_Mesh>());
    WidgetModelTree::addPrototypeBuilder(std::make_unique<WidgetModelTreeBuilder_Xde>());

    setFunctionCreateGraphicsDriver(&QWidgetOccView::createCompatibleGraphicsDriver);
    IWidgetOccView::setCreator(&QWidgetOccView::create);
#if OCC_VERSION_HEX >= 0x070600
    const QString strGlVersion = QString::fromStdString(queryGlVersionString());
    const QVersionNumber glVersion = QVersionNumber::fromString(strGlVersion);
    if (!glVersion.isNull() && glVersion.majorVersion() >= 2) {
        setFunctionCreateGraphicsDriver(&QOpenGLWidgetOccView::createCompatibleGraphicsDriver);
        IWidgetOccView::setCreator(&QOpenGLWidgetOccView::create);
    }
#endif

    IO::System* ioSystem = AppModule::get()->ioSystem();
    if (ioSystem->readerFormats().empty()) {
        ioSystem->addFactoryReader(std::make_unique<IO::OccFactoryReader>());
        IO::addPredefinedFormatProbes(ioSystem);
        AppModule::get()->properties()->IO_bindParameters(ioSystem);
        AppModule::get()->settings()->resetAll();
    }
}

void TestAppWidgets::cleanupTestCase()
{
    s_testTheme.reset();
    s_tempSettingsDir.reset();
}

void TestAppWidgets::ShortcutGuard_test()
{
    QWidget mainWin;
    auto* layout = new QVBoxLayout(&mainWin);

    auto* lineEdit = new QLineEdit(&mainWin);
    auto* plainEdit = new QPlainTextEdit(&mainWin);
    auto* textEdit = new QTextEdit(&mainWin);
    auto* spinBox = new QSpinBox(&mainWin);
    auto* doubleSpinBox = new QDoubleSpinBox(&mainWin);
    auto* comboEditable = new QComboBox(&mainWin);
    comboEditable->setEditable(true);
    auto* comboReadOnly = new QComboBox(&mainWin);
    comboReadOnly->setEditable(false);
    auto* keySeqEdit = new QKeySequenceEdit(&mainWin);
    auto* button = new QPushButton("Button", &mainWin);
    auto* tree = new QTreeWidget(&mainWin);
    auto* treeItem = new QTreeWidgetItem(tree, QStringList{"Node1"});
    treeItem->setFlags(treeItem->flags() | Qt::ItemIsEditable);

    layout->addWidget(lineEdit);
    layout->addWidget(plainEdit);
    layout->addWidget(textEdit);
    layout->addWidget(spinBox);
    layout->addWidget(doubleSpinBox);
    layout->addWidget(comboEditable);
    layout->addWidget(comboReadOnly);
    layout->addWidget(keySeqEdit);
    layout->addWidget(button);
    layout->addWidget(tree);

    mainWin.show();
    QVERIFY(QTest::qWaitForWindowActive(&mainWin));

    // Direct widget classification
    QVERIFY(ShortcutGuard::isTextInputWidget(lineEdit));
    QVERIFY(ShortcutGuard::isTextInputWidget(plainEdit));
    QVERIFY(ShortcutGuard::isTextInputWidget(textEdit));
    QVERIFY(ShortcutGuard::isTextInputWidget(spinBox));
    QVERIFY(ShortcutGuard::isTextInputWidget(doubleSpinBox));
    QLineEdit* dspinInnerEdit = doubleSpinBox->findChild<QLineEdit*>();
    QVERIFY(dspinInnerEdit != nullptr);
    QVERIFY(ShortcutGuard::isTextInputWidget(dspinInnerEdit));
    QVERIFY(ShortcutGuard::isTextInputWidget(comboEditable));
    QVERIFY(ShortcutGuard::isTextInputWidget(comboEditable->lineEdit()));
    QVERIFY(!ShortcutGuard::isTextInputWidget(comboReadOnly));
    QVERIFY(ShortcutGuard::isTextInputWidget(keySeqEdit));
    QVERIFY(!ShortcutGuard::isTextInputWidget(button));
    QVERIFY(!ShortcutGuard::isTextInputWidget(tree));

    // Focus checks on non-input vs text-input widgets
    button->setFocus();
    QApplication::processEvents();
    QVERIFY(!ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin));

    const QWidget* textWidgets[] = { lineEdit, plainEdit, textEdit, dspinInnerEdit, comboEditable->lineEdit(), keySeqEdit };
    for (const QWidget* w : textWidgets) {
        const_cast<QWidget*>(w)->setFocus();
        QApplication::processEvents();
        QVERIFY(ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin));
    }

    // QTreeWidget: browsing (NoState) -> false; EditingState -> true
    tree->setFocus();
    tree->setCurrentItem(treeItem);
    QApplication::processEvents();
    QVERIFY(!ShortcutGuard::isTextInputWidget(tree));
    QVERIFY(!ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin));

    tree->editItem(treeItem, 0);
    QApplication::processEvents();
    QVERIFY(ShortcutGuard::isTextInputWidget(tree));
    QVERIFY(ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin));
    if (QWidget* editor = QApplication::focusWidget())
        QTest::keyClick(editor, Qt::Key_Escape);
    QApplication::processEvents();

    button->setFocus();
    QApplication::processEvents();
    QVERIFY(!ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin));

    // QMenu popup active -> bypass true
    {
        QMenu menu(&mainWin);
        menu.addAction("Action 1");
        menu.popup(mainWin.mapToGlobal(QPoint(10, 10)));
        QApplication::processEvents();
        QVERIFY(QApplication::activePopupWidget() == &menu);
        QVERIFY(ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin));
        menu.close();
        QApplication::processEvents();
    }

    // Non-modal child QDialog active -> bypass true
    {
        QDialog childDlg(&mainWin);
        childDlg.resize(200, 100);
        childDlg.show();
        childDlg.activateWindow();
        QVERIFY(QTest::qWaitFor([&]{ return QApplication::activeWindow() == &childDlg; }, 1000));
        QVERIFY(ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin));
        childDlg.close();
        QApplication::processEvents();
    }

    // Modal QDialog active -> bypass true
    {
        mainWin.activateWindow();
        QVERIFY(QTest::qWaitFor([&]{ return QApplication::activeWindow() == &mainWin; }, 1000));
        QDialog modalDlg(&mainWin);
        modalDlg.setModal(true);
        bool checkedInsideModal = false;
        bool bypassInsideModal = false;
        QTimer::singleShot(30, &modalDlg, [&] {
            checkedInsideModal = (QApplication::activeModalWidget() == &modalDlg);
            bypassInsideModal = ShortcutGuard::shouldBypassSingleKeyShortcut(&mainWin);
            modalDlg.accept();
        });
        modalDlg.exec();
        QVERIFY(checkedInsideModal);
        QVERIFY(bypassInsideModal);
    }
}

void TestAppWidgets::SolidWorksShortcutFilter_test()
{
    QWidget mainWin;
    auto* layout = new QVBoxLayout(&mainWin);
    auto* viewportPlaceholder = new QWidget(&mainWin);
    viewportPlaceholder->setFocusPolicy(Qt::StrongFocus);
    auto* lineEdit = new QLineEdit(&mainWin);
    auto* doubleSpin = new QDoubleSpinBox(&mainWin);
    layout->addWidget(viewportPlaceholder);
    layout->addWidget(lineEdit);
    layout->addWidget(doubleSpin);
    mainWin.show();
    QVERIFY(QTest::qWaitForWindowActive(&mainWin));

    int countMeasure = 0;
    int countHide = 0;
    int countShadedEdges = 0;
    int countWireframe = 0;
    int countNormalTo = 0;
    bool docsActive = false;

    SolidWorksShortcutFilter filter(
        nullptr,
        &mainWin,
        {
            [&] { return docsActive; },
            [&] { ++countMeasure; },
            [&] { ++countHide; },
            [&] { ++countShadedEdges; },
            [&] { ++countWireframe; },
            [&] { ++countNormalTo; }
        }
    );
    qApp->installEventFilter(&filter);
    auto resetCounts = [&] {
        countMeasure = countHide = countShadedEdges = countWireframe = countNormalTo = 0;
    };

    viewportPlaceholder->setFocus();
    QApplication::processEvents();

    // 1. Not on Documents page -> none trigger
    QTest::keyClick(viewportPlaceholder, Qt::Key_F, Qt::ControlModifier);
    QTest::keyClick(viewportPlaceholder, Qt::Key_H);
    QTest::keyClick(viewportPlaceholder, Qt::Key_X);
    QTest::keyClick(viewportPlaceholder, Qt::Key_Z);
    QTest::keyClick(viewportPlaceholder, Qt::Key_Space);
    QCOMPARE(countMeasure + countHide + countShadedEdges + countWireframe + countNormalTo, 0);

    // 2. Active on Documents page -> exact shortcuts trigger
    docsActive = true;
    QTest::keyClick(viewportPlaceholder, Qt::Key_F, Qt::ControlModifier);
    QTest::keyClick(viewportPlaceholder, Qt::Key_H);
    QTest::keyClick(viewportPlaceholder, Qt::Key_X);
    QTest::keyClick(viewportPlaceholder, Qt::Key_Z);
    QTest::keyClick(viewportPlaceholder, Qt::Key_Space);
    QCOMPARE(countMeasure, 1);
    QCOMPARE(countHide, 1);
    QCOMPARE(countShadedEdges, 1);
    QCOMPARE(countWireframe, 1);
    QCOMPARE(countNormalTo, 1);
    resetCounts();

    // 3. Modifier rejections: Shift+H, Ctrl+Z, Alt+X, Ctrl+H, Shift+Space, Ctrl+Shift+F
    QTest::keyClick(viewportPlaceholder, Qt::Key_H, Qt::ShiftModifier);
    QTest::keyClick(viewportPlaceholder, Qt::Key_Z, Qt::ControlModifier);
    QTest::keyClick(viewportPlaceholder, Qt::Key_X, Qt::AltModifier);
    QTest::keyClick(viewportPlaceholder, Qt::Key_H, Qt::ControlModifier);
    QTest::keyClick(viewportPlaceholder, Qt::Key_Space, Qt::ShiftModifier);
    QTest::keyClick(viewportPlaceholder, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(countMeasure + countHide + countShadedEdges + countWireframe + countNormalTo, 0);

    // 4. Auto-repeat suppression (swallowed without triggering callbacks)
    {
        QKeyEvent repH(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier, "h", true);
        QKeyEvent repSpace(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ", true);
        QKeyEvent repCtrlF(QEvent::KeyPress, Qt::Key_F, Qt::ControlModifier, QString{}, true);
        QVERIFY(QApplication::sendEvent(viewportPlaceholder, &repH));
        QVERIFY(QApplication::sendEvent(viewportPlaceholder, &repSpace));
        QVERIFY(QApplication::sendEvent(viewportPlaceholder, &repCtrlF));
        QCOMPARE(countMeasure + countHide + countNormalTo, 0);
    }

    // 5. Text input bypass (QLineEdit & QDoubleSpinBox receive h, x, z, space)
    lineEdit->setFocus();
    QApplication::processEvents();
    QTest::keyClicks(lineEdit, "hxz ");
    QCOMPARE(lineEdit->text(), QStringLiteral("hxz "));
    QCOMPARE(countHide + countShadedEdges + countWireframe + countNormalTo, 0);

    QLineEdit* spinEdit = doubleSpin->findChild<QLineEdit*>();
    QVERIFY(spinEdit != nullptr);
    spinEdit->setFocus();
    QApplication::processEvents();
    QTest::keyClick(spinEdit, Qt::Key_H);
    QTest::keyClick(spinEdit, Qt::Key_X);
    QTest::keyClick(spinEdit, Qt::Key_Z);
    QTest::keyClick(spinEdit, Qt::Key_Space);
    QCOMPARE(countHide + countShadedEdges + countWireframe + countNormalTo, 0);

    // 6. Non-modal child dialog bypass (both single keys and Ctrl+F blocked)
    {
        QDialog childDlg(&mainWin);
        childDlg.resize(200, 100);
        childDlg.show();
        childDlg.activateWindow();
        QVERIFY(QTest::qWaitFor([&]{ return QApplication::activeWindow() == &childDlg; }, 1000));
        QTest::keyClick(&childDlg, Qt::Key_F, Qt::ControlModifier);
        QTest::keyClick(&childDlg, Qt::Key_H);
        QTest::keyClick(&childDlg, Qt::Key_X);
        QTest::keyClick(&childDlg, Qt::Key_Z);
        QTest::keyClick(&childDlg, Qt::Key_Space);
        QCOMPARE(countMeasure + countHide + countShadedEdges + countWireframe + countNormalTo, 0);
        childDlg.close();
    }

    // 7. Modal dialog bypass (both single keys and Ctrl+F blocked)
    {
        mainWin.activateWindow();
        QVERIFY(QTest::qWaitFor([&]{ return QApplication::activeWindow() == &mainWin; }, 1000));
        QDialog modalDlg(&mainWin);
        modalDlg.setModal(true);
        QTimer::singleShot(30, &modalDlg, [&] {
            QTest::keyClick(&modalDlg, Qt::Key_F, Qt::ControlModifier);
            QTest::keyClick(&modalDlg, Qt::Key_H);
            QTest::keyClick(&modalDlg, Qt::Key_Space);
            modalDlg.accept();
        });
        modalDlg.exec();
        QCOMPARE(countMeasure + countHide + countNormalTo, 0);
    }

    // 8. Configurable shortcut presets & custom key bindings
    {
        auto* props = AppModule::get()->properties();
        props->applyShortcutPreset(ShortcutPreset::StandardSolidWorks);
        QCOMPARE(props->shortcutPreset.value(), ShortcutPreset::StandardSolidWorks);
        QCOMPARE(props->shortcutMeasure.value(), std::string("M"));
        QCOMPARE(props->shortcutNormalTo.value(), std::string("Ctrl+8"));
        QCOMPARE(props->shortcutFitAll.value(), std::string("F"));

        int countFitAll = 0;
        SolidWorksShortcutFilter customFilter(
            nullptr,
            &mainWin,
            {
                [&]{ return true; },
                [&]{ ++countMeasure; },
                [&]{ ++countHide; },
                [&]{ ++countShadedEdges; },
                [&]{ ++countWireframe; },
                [&]{ ++countNormalTo; },
                {},
                {},
                {},
                {},
                [&]{ ++countFitAll; }
            }
        );
        customFilter.setBindings(SolidWorksShortcutFilter::bindingsFromProperties(*props));
        qApp->removeEventFilter(&filter);
        qApp->installEventFilter(&customFilter);

        mainWin.activateWindow();
        QVERIFY(QTest::qWaitFor([&]{ return QApplication::activeWindow() == &mainWin; }, 1000));
        viewportPlaceholder->setFocus();
        QApplication::processEvents();

        QTest::keyClick(viewportPlaceholder, Qt::Key_F);
        QTest::keyClick(viewportPlaceholder, Qt::Key_M);
        QTest::keyClick(viewportPlaceholder, Qt::Key_8, Qt::ControlModifier);
        QCOMPARE(countFitAll, 1);
        QCOMPARE(countMeasure, 1);
        QCOMPARE(countNormalTo, 1);

        // Editing any binding switches preset to Custom
        props->shortcutFitAll.setValue("G");
        QCOMPARE(props->shortcutPreset.value(), ShortcutPreset::Custom);

        // Restore default Solidworks2Mayo preset
        props->applyShortcutPreset(ShortcutPreset::Solidworks2Mayo);
        QCOMPARE(props->shortcutPreset.value(), ShortcutPreset::Solidworks2Mayo);
        QCOMPARE(props->shortcutMeasure.value(), std::string("Ctrl+F"));
        QCOMPARE(props->shortcutNormalTo.value(), std::string("Space"));

        qApp->removeEventFilter(&customFilter);
        qApp->installEventFilter(&filter);
    }

    qApp->removeEventFilter(&filter);
}

void TestAppWidgets::MainWindowIntegration_test()
{
    const QString stepPath = resolveRepoPath("tests/inputs/test_sw_assembly.step");
    QVERIFY2(!stepPath.isEmpty(), "Missing tests/inputs/test_sw_assembly.step");

    GuiApplication guiApp(AppModule::get()->application());
    auto shapeDriver = makeOccHandle<GraphicsShapeObjectDriver>();
    auto meshDriver = makeOccHandle<GraphicsMeshObjectDriver>();
    guiApp.addGraphicsObjectDriver(shapeDriver);
    guiApp.addGraphicsObjectDriver(meshDriver);
    guiApp.addGraphicsObjectDriver(makeOccHandle<GraphicsPointCloudObjectDriver>());

    MainWindow mainWindow(&guiApp);
    mainWindow.resize(1024, 768);
    mainWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&mainWindow));
    QVERIFY(QTest::qWaitForWindowActive(&mainWindow));

    // Import STEP assembly into a document synchronously for deterministic test execution
    DocumentPtr doc = AppModule::get()->application()->newDocument();
    const bool okImport = AppModule::get()->ioSystem()->importInDocument()
        .targetDocument(doc)
        .withFilepath(filepathFrom(stepPath))
        .execute();
    QVERIFY(okImport);
    QApplication::processEvents();

    auto* widgetMainCtrl = mainWindow.findChild<WidgetMainControl*>();
    QVERIFY(widgetMainCtrl != nullptr);
    WidgetGuiDocument* widgetDoc = widgetMainCtrl->currentWidgetGuiDocument();
    QVERIFY(widgetDoc != nullptr);
    GuiDocument* guiDoc = widgetDoc->guiDocument();
    QVERIFY(guiDoc != nullptr);
    QVERIFY(widgetDoc->view() != nullptr && widgetDoc->view()->widget() != nullptr);
    widgetDoc->view()->widget()->update();
    QTest::qWait(80);
    QApplication::processEvents();

    // Locate child component tree nodes under root assembly
    const TreeNodeId rootNode = doc->firstEntityNodeId();
    std::vector<TreeNodeId> childNodes;
    for (TreeNodeId id = doc->modelTree().nodeChildFirst(rootNode);
         id != 0;
         id = doc->modelTree().nodeSiblingNext(id))
    {
        childNodes.push_back(id);
    }
    QVERIFY(childNodes.size() >= 2);
    const TreeNodeId nodeBase = childNodes[0];
    const TreeNodeId nodeOther = childNodes[1];

    // 1. H with empty selection must NOT trigger Show All
    guiDoc->setNodeVisible(nodeBase, false);
    guiApp.selectionModel()->clear();
    QApplication::processEvents();
    QTest::keyClick(&mainWindow, Qt::Key_H);
    QCOMPARE(guiDoc->nodeVisibleState(nodeBase), CheckState::Off);
    guiDoc->setNodeVisible(nodeBase, true);

    // 2. H toggles visible -> hidden -> visible
    guiApp.selectionModel()->add(ApplicationItem(DocumentTreeNode(doc, nodeBase)));
    QApplication::processEvents();
    QTest::keyClick(&mainWindow, Qt::Key_H);
    QCOMPARE(guiDoc->nodeVisibleState(nodeBase), CheckState::Off);
    QTest::keyClick(&mainWindow, Qt::Key_H);
    QCOMPARE(guiDoc->nodeVisibleState(nodeBase), CheckState::On);

    // 3. H with mixed selection (one hidden, one visible) hides all first, then shows all
    guiDoc->setNodeVisible(nodeBase, false);
    guiApp.selectionModel()->add(ApplicationItem(DocumentTreeNode(doc, nodeOther)));
    QApplication::processEvents();
    QTest::keyClick(&mainWindow, Qt::Key_H);
    QCOMPARE(guiDoc->nodeVisibleState(nodeBase), CheckState::Off);
    QCOMPARE(guiDoc->nodeVisibleState(nodeOther), CheckState::Off);
    QTest::keyClick(&mainWindow, Qt::Key_H);
    QCOMPARE(guiDoc->nodeVisibleState(nodeBase), CheckState::On);
    QCOMPARE(guiDoc->nodeVisibleState(nodeOther), CheckState::On);
    guiApp.selectionModel()->clear();

    // 4. Z -> Wireframe, X -> ShadedWithFaceBoundary (and mesh fallback Shaded)
    QTest::keyClick(&mainWindow, Qt::Key_Z);
    QCOMPARE(guiDoc->activeDisplayMode(shapeDriver), int(GraphicsShapeObjectDriver::DisplayMode_Wireframe));
    QCOMPARE(guiDoc->activeDisplayMode(meshDriver), int(GraphicsMeshObjectDriver::DisplayMode_Wireframe));

    QTest::keyClick(&mainWindow, Qt::Key_X);
    QCOMPARE(guiDoc->activeDisplayMode(shapeDriver), int(GraphicsShapeObjectDriver::DisplayMode_ShadedWithFaceBoundary));
    QCOMPARE(guiDoc->activeDisplayMode(meshDriver), int(GraphicsMeshObjectDriver::DisplayMode_Shaded));

    // 5. Ctrl+F toggles Measure panel
    QVERIFY(!widgetDoc->isMeasureOn());
    QTest::keyClick(&mainWindow, Qt::Key_F, Qt::ControlModifier);
    QApplication::processEvents();
    QVERIFY(widgetDoc->isMeasureOn());
    QTest::keyClick(&mainWindow, Qt::Key_F, Qt::ControlModifier);
    QApplication::processEvents();
    QVERIFY(!widgetDoc->isMeasureOn());

    // 6. Space never triggers DynamicAction::InstantZoom (press, hold/auto-repeat, release)
    QWidget* viewWidget = widgetDoc->view()->widget();
    WidgetOccViewController* viewCtrl = widgetDoc->controller();
    QVERIFY(viewWidget != nullptr && viewCtrl != nullptr);
    viewWidget->setFocus();
    QApplication::processEvents();
    {
        QKeyEvent evPress(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ", false);
        QKeyEvent evRepeat(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ", true);
        QKeyEvent evRelease(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, " ", false);
        QApplication::sendEvent(viewWidget, &evPress);
        QVERIFY(viewCtrl->currentDynamicAction() != V3dViewController::DynamicAction::InstantZoom);
        QApplication::sendEvent(viewWidget, &evRepeat);
        QVERIFY(viewCtrl->currentDynamicAction() != V3dViewController::DynamicAction::InstantZoom);
        QApplication::sendEvent(viewWidget, &evRelease);
        QVERIFY(viewCtrl->currentDynamicAction() != V3dViewController::DynamicAction::InstantZoom);
    }

    // 7. Clicking a face + Space aligns normal, repeat Space flips 180 deg, H invalidates picked face
    const OccHandle<V3d_View>& v3dView = guiDoc->v3dView();
    QVERIFY(!v3dView->Window().IsNull() && v3dView->IfWindow());

    guiDoc->setViewCameraOrientation(V3d_XposYnegZpos, GuiDocument::ViewOrientationFlag_FitAll);
    QVERIFY(QTest::qWaitFor([&]{ return !guiDoc->viewCameraAnimation()->isRunning(); }, 2000));
    v3dView->SetProj(-1., -1., 1.5);
    v3dView->FitAll(0.05, false);
    widgetDoc->view()->redraw();
    viewWidget->update();
    QTest::qWait(80);
    QApplication::processEvents();

    // Point (10, 10, 15) lies on the unobstructed top planar face of BaseBlock (normal = +Z)
    Standard_Integer px = 0;
    Standard_Integer py = 0;
    v3dView->Convert(10., 10., 15., px, py);
    const double dpr = widgetDoc->devicePixelRatioF();
    const QPoint clickPos(std::lround(px / dpr), std::lround(py / dpr));
    QVERIFY(viewWidget->rect().contains(clickPos));

    QMouseEvent moveEv(
        QEvent::MouseMove,
        QPointF(clickPos),
        viewWidget->mapToGlobal(clickPos),
        Qt::NoButton,
        Qt::NoButton,
        Qt::NoModifier
    );
    QApplication::sendEvent(viewWidget, &moveEv);
    QApplication::processEvents();
    QTest::mouseClick(viewWidget, Qt::LeftButton, Qt::NoModifier, clickPos);
    QApplication::processEvents();
    QCOMPARE(guiDoc->graphicsScene()->selectedCount(), 1);

    QTest::keyClick(&mainWindow, Qt::Key_Space);
    QVERIFY(QTest::qWaitFor([&]{ return !guiDoc->viewCameraAnimation()->isRunning(); }, 2000));
    const gp_Dir eye1 = v3dView->Camera()->Direction().Reversed();
    QVERIFY(eye1.Angle(gp_Dir(0., 0., 1.)) < (2.5 * MathConst::pi / 180.));

    // Repeat Space flips 180 degrees
    QTest::keyClick(&mainWindow, Qt::Key_Space);
    QVERIFY(QTest::qWaitFor([&]{ return !guiDoc->viewCameraAnimation()->isRunning(); }, 2000));
    const gp_Dir eye2 = v3dView->Camera()->Direction().Reversed();
    QVERIFY(eye2.Angle(gp_Dir(0., 0., -1.)) < (2.5 * MathConst::pi / 180.));

    // H hides the selected part, invalidating NormalTo onto that hidden part
    QTest::keyClick(&mainWindow, Qt::Key_H);
    QApplication::processEvents();
    QCOMPARE(guiDoc->nodeVisibleState(nodeBase), CheckState::Off);

    v3dView->SetProj(0.85, 0.15, 0.25);
    QTest::keyClick(&mainWindow, Qt::Key_Space);
    QVERIFY(QTest::qWaitFor([&]{ return !guiDoc->viewCameraAnimation()->isRunning(); }, 2000));
    const gp_Dir eyeFallback = v3dView->Camera()->Direction().Reversed();
    QVERIFY(eyeFallback.Angle(gp_Dir(1., 0., 0.)) < (2.5 * MathConst::pi / 180.));

    // Restore visibility
    guiDoc->setNodeVisible(nodeBase, true);

    // 8. Empty selection Space aligns to nearest orthogonal standard view
    guiApp.selectionModel()->clear();
    QApplication::processEvents();
    v3dView->SetProj(0.15, 0.90, -0.10);
    QTest::keyClick(&mainWindow, Qt::Key_Space);
    QVERIFY(QTest::qWaitFor([&]{ return !guiDoc->viewCameraAnimation()->isRunning(); }, 2000));
    const gp_Dir eyeNearest = v3dView->Camera()->Direction().Reversed();
    QVERIFY(eyeNearest.Angle(gp_Dir(0., 1., 0.)) < (2.5 * MathConst::pi / 180.));

    AppModule::get()->application()->closeDocument(doc);

    // 9. Regression: WidgetOccViewController safety when m_actionMatcher is null or before setNavigationStyle()
    {
        QWidget host;
        auto gfxDriver = graphicsCreateDriver();
        auto viewer = makeOccHandle<V3d_Viewer>(gfxDriver);
        auto view = viewer->CreateView();
        IWidgetOccView* occView = IWidgetOccView::create(view, &host);
        auto* ctrl = new WidgetOccViewController(occView);
        QVERIFY(occView != nullptr && occView->widget() != nullptr && ctrl != nullptr);

        auto sendLifecycleEvents = [&] {
            QEvent evEnter(QEvent::Enter);
            QEvent evLeave(QEvent::Leave);
            QFocusEvent evFocusOut(QEvent::FocusOut);
            QApplication::sendEvent(occView->widget(), &evEnter);
            QApplication::sendEvent(occView->widget(), &evLeave);
            QApplication::sendEvent(occView->widget(), &evFocusOut);
        };

        // Before setNavigationStyle()
        sendLifecycleEvents();

        // With invalid navigation style (forces createActionMatcher() fallback / null handling)
        ctrl->setNavigationStyle(static_cast<View3dNavigationStyle>(-1));
        sendLifecycleEvents();
    }
}

void TestAppWidgets::LocalizationZh_test()
{
    // 1. Runtime QTranslator verification for :/i18n/mayo_zh.qm
    QTranslator zhTranslator;
    QVERIFY2(zhTranslator.load(QStringLiteral(":/i18n/mayo_zh.qm")), "Failed to load :/i18n/mayo_zh.qm");

    auto checkTr = [&](const char* context, const char* source) {
        const QString translated = zhTranslator.translate(context, source);
        QVERIFY2(!translated.isEmpty(), qPrintable(QString("Empty translation for %1::%2").arg(context, source)));
        QVERIFY2(translated != QLatin1String(source), qPrintable(QString("Untranslated entry %1::%2").arg(context, source)));
    };

    checkTr("Mayo::Command", "Orthographic");
    checkTr("Mayo::Command", "Mode");
    checkTr("Mayo::Command", "Normal to");
    checkTr("Mayo::Command", "Toggle measure");
    checkTr("Mayo::Command", "Show/hide selection");
    checkTr("Mayo::WidgetHomeFiles", "Open Document(s)");
    checkTr("Mayo::WidgetHomeFiles", "\n\nSelect files to load and open as distinct documents");
    checkTr("Mayo::GraphicsShapeObjectDriver", "ShadedWithFaceBoundary");
    checkTr("Mayo::GraphicsShapeObjectDriver", "Wireframe");
    checkTr("Mayo::WidgetGuiDocument", "Fit All");
    checkTr("Mayo::WidgetGuiDocument", "Measure shapes");
    checkTr("Mayo::MainWindow", "&File");
    checkTr("Mayo::MainWindow", "&Display");

    // 2. Source TS completeness verification: mayo_zh.ts vs mayo_en.ts
    const QString zhTsPath = resolveRepoPath("i18n/mayo_zh.ts");
    const QString enTsPath = resolveRepoPath("i18n/mayo_en.ts");
    if (zhTsPath.isEmpty() || enTsPath.isEmpty())
        QSKIP("i18n/*.ts files not accessible from current test directory");

    TsMap zhEntries;
    QStringList unfinishedList;
    QStringList emptyList;
    QVERIFY(parseTsFile(zhTsPath, &zhEntries, &unfinishedList, &emptyList));
    QVERIFY2(unfinishedList.isEmpty(), qPrintable("Unfinished entries in mayo_zh.ts: " + unfinishedList.join(", ")));
    QVERIFY2(emptyList.isEmpty(), qPrintable("Empty translations in mayo_zh.ts: " + emptyList.join(", ")));

    TsMap enEntries;
    QVERIFY(parseTsFile(enTsPath, &enEntries, nullptr, nullptr));
    QStringList missingKeys;
    for (auto it = enEntries.cbegin(); it != enEntries.cend(); ++it) {
        if (it->second.type == QLatin1String("vanished") || it->second.type == QLatin1String("obsolete"))
            continue;

        const QPair<QString, QString>& key = it->first;
        if (zhEntries.find(key) == zhEntries.cend()) {
            const QPair<QString, QString> trimmedKey{ key.first, key.second.trimmed() };
            if (zhEntries.find(trimmedKey) == zhEntries.cend())
                missingKeys.append(key.first + "::" + key.second);
        }
    }
    QVERIFY2(missingKeys.isEmpty(), qPrintable("Missing active en->zh entries: " + missingKeys.join(", ")));
}

namespace {

struct WindowFixture {
    std::unique_ptr<GuiApplication> guiApp;
    std::unique_ptr<MainWindow> mainWindow;
    DocumentPtr doc;
    WidgetMainControl* widgetMainCtrl = nullptr;
    WidgetGuiDocument* widgetDoc = nullptr;
    GuiDocument* guiDoc = nullptr;

    ~WindowFixture()
    {
        if (doc && AppModule::get() && AppModule::get()->application())
            AppModule::get()->application()->closeDocument(doc);
    }
};

bool initWindowFixture(WindowFixture& fx, const QString& relStepPath)
{
    const QString stepPath = resolveRepoPath(relStepPath);
    if (stepPath.isEmpty())
        return false;

    fx.guiApp = std::make_unique<GuiApplication>(AppModule::get()->application());
    fx.guiApp->addGraphicsObjectDriver(makeOccHandle<GraphicsShapeObjectDriver>());
    fx.guiApp->addGraphicsObjectDriver(makeOccHandle<GraphicsMeshObjectDriver>());
    fx.guiApp->addGraphicsObjectDriver(makeOccHandle<GraphicsPointCloudObjectDriver>());

    fx.mainWindow = std::make_unique<MainWindow>(fx.guiApp.get());
    fx.mainWindow->resize(1024, 768);
    fx.mainWindow->show();
    if (!QTest::qWaitForWindowExposed(fx.mainWindow.get()) || !QTest::qWaitForWindowActive(fx.mainWindow.get()))
        return false;

    fx.doc = AppModule::get()->application()->newDocument();
    if (!AppModule::get()->ioSystem()->importInDocument()
            .targetDocument(fx.doc)
            .withFilepath(filepathFrom(stepPath))
            .withParametersProvider(AppModule::get())
            .withEntityPostProcess([](TDF_Label labelEntity, TaskProgress* progress) {
                AppModule::get()->computeBRepMesh(labelEntity, progress);
            })
            .withEntityPostProcessRequiredIf(&IO::formatProvidesBRep)
            .execute())
    {
        return false;
    }

    QApplication::processEvents();
    fx.widgetMainCtrl = fx.mainWindow->findChild<WidgetMainControl*>();
    if (!fx.widgetMainCtrl)
        return false;

    fx.widgetDoc = fx.widgetMainCtrl->currentWidgetGuiDocument();
    if (!fx.widgetDoc)
        return false;

    fx.guiDoc = fx.widgetDoc->guiDocument();
    if (!fx.guiDoc || !fx.widgetDoc->view() || !fx.widgetDoc->view()->widget())
        return false;

    fx.widgetDoc->view()->widget()->update();
    QTest::qWait(80);
    QApplication::processEvents();
    return true;
}

std::vector<TreeNodeId> childNodesOf(const DocumentPtr& doc, TreeNodeId parentId)
{
    std::vector<TreeNodeId> children;
    for (TreeNodeId id = doc->modelTree().nodeChildFirst(parentId);
         id != 0;
         id = doc->modelTree().nodeSiblingNext(id))
    {
        children.push_back(id);
    }
    return children;
}

TreeNodeId findNodeByName(const DocumentPtr& doc, const QString& name)
{
    TreeNodeId found = 0;
    traverseTree(doc->modelTree(), [&](TreeNodeId id) {
        if (found != 0)
            return;
        const TDF_Label lbl = doc->modelTreeNodeLabel(id);
        QString nodeName = to_QString(CafUtils::labelAttrStdName(lbl)).trimmed();
        if (XCaf::isShapeReference(lbl) && (nodeName.isEmpty() || nodeName.startsWith(QLatin1String("NAUO"))))
            nodeName = to_QString(CafUtils::labelAttrStdName(XCaf::shapeReferred(lbl))).trimmed();
        if (nodeName == name)
            found = id;
    });
    return found;
}

std::optional<gp_Pnt> findPlanarFaceWorldCentroid(
    const DocumentPtr& doc,
    TreeNodeId nodeId,
    const gp_Dir& targetNormal,
    double minNormalDot = 0.99
)
{
    const TopoDS_Shape worldShape = BRepMassProperties::worldShapeForNode(doc, nodeId);
    if (worldShape.IsNull())
        return std::nullopt;

    std::optional<gp_Pnt> bestCentroid;
    double bestExtent = -1.0;
    BRepUtils::forEachSubFace(worldShape, [&](const TopoDS_Face& face) {
        if (!BRepUtils::isGeometric(face))
            return;
        const BRepAdaptor_Surface surf(face);
        if (surf.GetType() != GeomAbs_Plane)
            return;
        gp_Dir n = surf.Plane().Axis().Direction();
        if (face.Orientation() == TopAbs_REVERSED)
            n.Reverse();
        if (n.Dot(targetNormal) < minNormalDot)
            return;

        GProp_GProps props;
        BRepGProp::SurfaceProperties(face, props);
        if (props.Mass() > bestExtent) {
            bestExtent = props.Mass();
            bestCentroid = props.CentreOfMass();
        }
    });
    return bestCentroid;
}

} // namespace

void TestAppWidgets::NavigationAndCamera_test()
{
    WindowFixture fx;
    QVERIFY(initWindowFixture(fx, QStringLiteral("tests/inputs/test_eval_assembly.step")));

    GuiDocument* guiDoc = fx.guiDoc;
    WidgetGuiDocument* widgetDoc = fx.widgetDoc;
    WidgetOccViewController* ctrl = widgetDoc->controller();
    QWidget* viewWidget = widgetDoc->view()->widget();
    const OccHandle<V3d_View>& v3dView = guiDoc->v3dView();
    const double dpr = widgetDoc->devicePixelRatioF();

    // 1. Ctrl+1..Ctrl+7 Standard Views
    struct StdViewCase {
        Qt::Key key;
        gp_Dir expectedEyeDir;
    };
    const StdViewCase viewCases[] = {
        { Qt::Key_1, gp_Dir(0., -1., 0.) },
        { Qt::Key_2, gp_Dir(0.,  1., 0.) },
        { Qt::Key_3, gp_Dir(-1., 0., 0.) },
        { Qt::Key_4, gp_Dir( 1., 0., 0.) },
        { Qt::Key_5, gp_Dir(0.,  0., 1.) },
        { Qt::Key_6, gp_Dir(0.,  0., -1.) },
        { Qt::Key_7, gp_Dir(1., -1., 1.) }
    };
    for (const StdViewCase& vc : viewCases) {
        QTest::keyClick(fx.mainWindow.get(), vc.key, Qt::ControlModifier);
        QVERIFY(QTest::qWaitFor([&] { return !guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
        const gp_Dir actualEyeDir = v3dView->Camera()->Direction().Reversed();
        QVERIFY2(
            actualEyeDir.Angle(vc.expectedEyeDir) < (2.5 * MathConst::pi / 180.),
            qPrintable(QString("Key_%1 eye dir mismatch").arg(vc.key))
        );
    }

    // 2. Double-click MMB triggers signalFitAllRequested & resets camera without firing click pivot
    QTest::keyClick(fx.mainWindow.get(), Qt::Key_5, Qt::ControlModifier);
    QVERIFY(QTest::qWaitFor([&] { return !guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
    ctrl->zoomIn();
    ctrl->zoomIn();
    v3dView->Pan(120, 80);
    widgetDoc->view()->redraw();
    const double scaleBeforeFit = v3dView->Scale();

    int fitAllCount = 0;
    int middleClickCount = 0;
    auto connFit = ctrl->signalFitAllRequested.connectSlot([&] { ++fitAllCount; });
    auto connMid = ctrl->signalMouseButtonClickedAt.connectSlot([&](Aspect_VKeyMouse btn, int, int) {
        if (btn == Aspect_VKeyMouse_MiddleButton)
            ++middleClickCount;
    });

    const QPoint centerPos = viewWidget->rect().center();
    QMouseEvent evDbl(
        QEvent::MouseButtonDblClick,
        QPointF(centerPos),
        viewWidget->mapToGlobal(centerPos),
        Qt::MiddleButton,
        Qt::MiddleButton,
        Qt::NoModifier
    );
    QMouseEvent evRel(
        QEvent::MouseButtonRelease,
        QPointF(centerPos),
        viewWidget->mapToGlobal(centerPos),
        Qt::MiddleButton,
        Qt::NoButton,
        Qt::NoModifier
    );
    QApplication::sendEvent(viewWidget, &evDbl);
    QApplication::sendEvent(viewWidget, &evRel);
    QVERIFY(QTest::qWaitFor([&] { return !guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
    QCOMPARE(fitAllCount, 1);
    QCOMPARE(middleClickCount, 0);
    QVERIFY(!ctrl->rotationPivot().has_value());
    QVERIFY(std::abs(v3dView->Scale() - scaleBeforeFit) > 1e-6);
    connFit.disconnect();
    connMid.disconnect();

    // 3. MMB click on model sets rotationPivot() & drag preserves projected pixel <= 1px
    const TreeNodeId wedgeNode = findNodeByName(fx.doc, QStringLiteral("Separated_ObliqueWedge"));
    QVERIFY(wedgeNode != 0);
    const std::optional<gp_Pnt> topCenter = findPlanarFaceWorldCentroid(fx.doc, wedgeNode, gp_Dir(0., 0., 1.));
    QVERIFY(topCenter.has_value());

    QTest::keyClick(fx.mainWindow.get(), Qt::Key_7, Qt::ControlModifier);
    QVERIFY(QTest::qWaitFor([&] { return !guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
    widgetDoc->view()->redraw();
    viewWidget->update();
    QTest::qWait(60);
    QApplication::processEvents();

    Standard_Integer pxModel = 0;
    Standard_Integer pyModel = 0;
    v3dView->Convert(topCenter->X(), topCenter->Y(), topCenter->Z(), pxModel, pyModel);
    const QPoint modelClickPos(std::lround(pxModel / dpr), std::lround(pyModel / dpr));
    QVERIFY(viewWidget->rect().contains(modelClickPos));

    QMouseEvent pressMidModel(
        QEvent::MouseButtonPress,
        QPointF(modelClickPos),
        viewWidget->mapToGlobal(modelClickPos),
        Qt::MiddleButton,
        Qt::MiddleButton,
        Qt::NoModifier
    );
    QMouseEvent releaseMidModel(
        QEvent::MouseButtonRelease,
        QPointF(modelClickPos),
        viewWidget->mapToGlobal(modelClickPos),
        Qt::MiddleButton,
        Qt::NoButton,
        Qt::NoModifier
    );
    QApplication::sendEvent(viewWidget, &pressMidModel);
    QApplication::sendEvent(viewWidget, &releaseMidModel);
    QApplication::processEvents();
    QVERIFY(ctrl->rotationPivot().has_value());
    const gp_Pnt pivot = *ctrl->rotationPivot();

    Standard_Integer pxPivotBefore = 0;
    Standard_Integer pyPivotBefore = 0;
    v3dView->Convert(pivot.X(), pivot.Y(), pivot.Z(), pxPivotBefore, pyPivotBefore);

    // Switch to SolidWorks nav style so MMB drag rotates
    AppModule::get()->properties()->navigationStyle.setValue(View3dNavigationStyle::SolidWorks);
    QApplication::processEvents();

    const gp_Dir camDirBeforeOrbit = v3dView->Camera()->Direction();
    const QPoint dragStart = viewWidget->rect().center();
    QMouseEvent dragPress(
        QEvent::MouseButtonPress, QPointF(dragStart), viewWidget->mapToGlobal(dragStart),
        Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier
    );
    QApplication::sendEvent(viewWidget, &dragPress);
    for (int step = 1; step <= 4; ++step) {
        const QPoint pt = dragStart + QPoint(step * 15, step * 10);
        QMouseEvent dragMove(
            QEvent::MouseMove, QPointF(pt), viewWidget->mapToGlobal(pt),
            Qt::NoButton, Qt::MiddleButton, Qt::NoModifier
        );
        QApplication::sendEvent(viewWidget, &dragMove);
    }
    const QPoint dragEnd = dragStart + QPoint(60, 40);
    QMouseEvent dragRel(
        QEvent::MouseButtonRelease, QPointF(dragEnd), viewWidget->mapToGlobal(dragEnd),
        Qt::MiddleButton, Qt::NoButton, Qt::NoModifier
    );
    QApplication::sendEvent(viewWidget, &dragRel);
    QApplication::processEvents();

    QVERIFY(camDirBeforeOrbit.Angle(v3dView->Camera()->Direction()) > (4.0 * MathConst::pi / 180.));
    Standard_Integer pxPivotAfter = 0;
    Standard_Integer pyPivotAfter = 0;
    v3dView->Convert(pivot.X(), pivot.Y(), pivot.Z(), pxPivotAfter, pyPivotAfter);
    QVERIFY2(
        std::abs(pxPivotAfter - pxPivotBefore) <= 1 && std::abs(pyPivotAfter - pyPivotBefore) <= 1,
        qPrintable(QString("Pivot moved from (%1,%2) to (%3,%4)").arg(pxPivotBefore).arg(pyPivotBefore).arg(pxPivotAfter).arg(pyPivotAfter))
    );

    // MMB click on empty background clears pivot
    const QPoint bgPos(4, 4);
    QMouseEvent pressBg(
        QEvent::MouseButtonPress, QPointF(bgPos), viewWidget->mapToGlobal(bgPos),
        Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier
    );
    QMouseEvent releaseBg(
        QEvent::MouseButtonRelease, QPointF(bgPos), viewWidget->mapToGlobal(bgPos),
        Qt::MiddleButton, Qt::NoButton, Qt::NoModifier
    );
    QApplication::sendEvent(viewWidget, &pressBg);
    QApplication::sendEvent(viewWidget, &releaseBg);
    QApplication::processEvents();
    QVERIFY(!ctrl->rotationPivot().has_value());

    // 4. invertWheelZoom, zoomToCursor, rotationDamping propagation & behavior
    auto* props = AppModule::get()->properties();
    auto resetNavProps = gsl::finally([&] {
        props->invertWheelZoom.setValue(false);
        props->zoomToCursor.setValue(false);
        props->rotationDamping.setValue(0.0);
        props->navigationStyle.setValue(View3dNavigationStyle::Mayo);
    });

    // invertWheelZoom
    props->invertWheelZoom.setValue(true);
    QApplication::processEvents();
    QVERIFY(ctrl->invertWheelZoom());
    const double scaleBeforeInvWheel = v3dView->Scale();
    {
        const QPoint p = viewWidget->rect().center();
        QWheelEvent wheelEv(
            QPointF(p), QPointF(viewWidget->mapToGlobal(p)),
            QPoint{}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false
        );
        QApplication::sendEvent(viewWidget, &wheelEv);
        QApplication::processEvents();
    }
    QVERIFY(v3dView->Scale() < scaleBeforeInvWheel);
    props->invertWheelZoom.setValue(false);

    // zoomToCursor
    props->zoomToCursor.setValue(true);
    QApplication::processEvents();
    QVERIFY(ctrl->zoomToCursor());
    const QPoint cursorPos(viewWidget->width() / 4, viewWidget->height() / 4);
    const int physCursorX = std::lround(cursorPos.x() * dpr);
    const int physCursorY = std::lround(cursorPos.y() * dpr);
    const gp_Pnt worldAtCursor = GraphicsUtils::V3dView_to3dPosition(v3dView, physCursorX, physCursorY);
    const double scaleBeforeCursorZoom = v3dView->Scale();
    {
        QWheelEvent wheelEv(
            QPointF(cursorPos), QPointF(viewWidget->mapToGlobal(cursorPos)),
            QPoint{}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false
        );
        QApplication::sendEvent(viewWidget, &wheelEv);
        QApplication::processEvents();
    }
    QVERIFY(v3dView->Scale() > scaleBeforeCursorZoom);
    Standard_Integer pxAnchorAfter = 0;
    Standard_Integer pyAnchorAfter = 0;
    v3dView->Convert(worldAtCursor.X(), worldAtCursor.Y(), worldAtCursor.Z(), pxAnchorAfter, pyAnchorAfter);
    QVERIFY(std::abs(pxAnchorAfter - physCursorX) <= 2);
    QVERIFY(std::abs(pyAnchorAfter - physCursorY) <= 2);
    props->zoomToCursor.setValue(false);

    // rotationDamping
    props->rotationDamping.setValue(0.85);
    QApplication::processEvents();
    QVERIFY(std::abs(ctrl->rotationDamping() - 0.85) < 1e-6);
    {
        const QPoint p0 = viewWidget->rect().center();
        const QPoint p1 = p0 + QPoint(50, 30);
        QMouseEvent evP(QEvent::MouseButtonPress, QPointF(p0), viewWidget->mapToGlobal(p0), Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
        QMouseEvent evM(QEvent::MouseMove, QPointF(p1), viewWidget->mapToGlobal(p1), Qt::NoButton, Qt::MiddleButton, Qt::NoModifier);
        QMouseEvent evR(QEvent::MouseButtonRelease, QPointF(p1), viewWidget->mapToGlobal(p1), Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewWidget, &evP);
        QApplication::sendEvent(viewWidget, &evM);
        QApplication::sendEvent(viewWidget, &evR);
    }
    const gp_Dir dirAtRelease = v3dView->Camera()->Direction();
    QTest::qWait(100);
    QApplication::processEvents();
    QVERIFY(dirAtRelease.Angle(v3dView->Camera()->Direction()) > 1e-4);
}

void TestAppWidgets::AssemblyInspectionAndContextMenu_test()
{
    {
        WindowFixture fx;
        QVERIFY(initWindowFixture(fx, QStringLiteral("tests/inputs/test_eval_assembly.step")));

        GuiDocument* guiDoc = fx.guiDoc;
        const TreeNodeId rootNode = fx.doc->firstEntityNodeId();
        const std::vector<TreeNodeId> children = childNodesOf(fx.doc, rootNode);
        QCOMPARE(children.size(), size_t(4));
        const TreeNodeId n0 = children[0];
        const TreeNodeId n1 = children[1];
        const TreeNodeId n2 = children[2];
        const TreeNodeId n3 = children[3];

        // 1. Isolate -> second isolate -> exitIsolate restores mixed On/Off/Partially states
        guiDoc->setNodeVisible(n1, false);
        guiDoc->setNodeVisible(n3, false);
        QCOMPARE(guiDoc->nodeVisibleState(rootNode), CheckState::Partially);

        const TreeNodeId iso1[] = { n1 };
        guiDoc->isolateNodes(iso1);
        QVERIFY(guiDoc->isIsolateActive());
        QCOMPARE(guiDoc->nodeVisibleState(n0), CheckState::Off);
        QCOMPARE(guiDoc->nodeVisibleState(n1), CheckState::On);
        QCOMPARE(guiDoc->nodeVisibleState(n2), CheckState::Off);
        QCOMPARE(guiDoc->nodeVisibleState(n3), CheckState::Off);

        const TreeNodeId iso2[] = { n2 };
        guiDoc->isolateNodes(iso2);
        QVERIFY(guiDoc->isIsolateActive());
        QCOMPARE(guiDoc->nodeVisibleState(n1), CheckState::Off);
        QCOMPARE(guiDoc->nodeVisibleState(n2), CheckState::On);

        guiDoc->exitIsolate();
        QVERIFY(!guiDoc->isIsolateActive());
        QCOMPARE(guiDoc->nodeVisibleState(n0), CheckState::On);
        QCOMPARE(guiDoc->nodeVisibleState(n1), CheckState::Off);
        QCOMPARE(guiDoc->nodeVisibleState(n2), CheckState::On);
        QCOMPARE(guiDoc->nodeVisibleState(n3), CheckState::Off);
        QCOMPARE(guiDoc->nodeVisibleState(rootNode), CheckState::Partially);

        // 2. Shift+H shows all hidden
        QTest::keyClick(fx.mainWindow.get(), Qt::Key_H, Qt::ShiftModifier);
        QApplication::processEvents();
        for (TreeNodeId id : children)
            QCOMPARE(guiDoc->nodeVisibleState(id), CheckState::On);

        // 3. Per-part transparency
        guiDoc->setNodeTransparency(n0, 0.5);
        QVERIFY(std::abs(guiDoc->nodeTransparency(n0) - 0.5) < 1e-6);
        QVERIFY(std::abs(guiDoc->nodeTransparency(n1) - 0.0) < 1e-6);
        bool checkedObj0 = false;
        bool checkedObj1 = false;
        guiDoc->foreachGraphicsObject(n0, [&](GraphicsObjectPtr obj) {
            checkedObj0 = true;
            QVERIFY(obj->IsTransparent() || obj->Transparency() >= 0.49);
        });
        guiDoc->foreachGraphicsObject(n1, [&](GraphicsObjectPtr obj) {
            checkedObj1 = true;
            QVERIFY(!obj->IsTransparent() && obj->Transparency() < 0.01);
        });
        QVERIFY(checkedObj0 && checkedObj1);
        guiDoc->setNodeTransparency(n0, 0.0);
        QVERIFY(std::abs(guiDoc->nodeTransparency(n0) - 0.0) < 1e-6);

        // 4. Auto part coloring preserves XCAF original colors after toggle off
        GraphicsObjectPtr obj0Before;
        guiDoc->foreachGraphicsObject(n0, [&](GraphicsObjectPtr obj) { obj0Before = obj; });
        QVERIFY(obj0Before);
        const bool hadColorBefore = obj0Before->HasColor();
        Quantity_Color colorBefore;
        if (hadColorBefore)
            obj0Before->Color(colorBefore);

        guiDoc->setAutoPartColoring(true);
        QVERIFY(guiDoc->isAutoPartColoringOn());
        GraphicsObjectPtr obj0Auto;
        GraphicsObjectPtr obj1Auto;
        guiDoc->foreachGraphicsObject(n0, [&](GraphicsObjectPtr obj) { obj0Auto = obj; });
        guiDoc->foreachGraphicsObject(n1, [&](GraphicsObjectPtr obj) { obj1Auto = obj; });
        QVERIFY(obj0Auto && obj1Auto);
        QVERIFY(obj0Auto->HasColor() && obj1Auto->HasColor());
        Quantity_Color autoC0, autoC1;
        obj0Auto->Color(autoC0);
        obj1Auto->Color(autoC1);
        QVERIFY(!autoC0.IsEqual(autoC1));

        guiDoc->setAutoPartColoring(false);
        QVERIFY(!guiDoc->isAutoPartColoringOn());
        GraphicsObjectPtr obj0After;
        guiDoc->foreachGraphicsObject(n0, [&](GraphicsObjectPtr obj) { obj0After = obj; });
        QVERIFY(obj0After);
        QCOMPARE(obj0After->HasColor(), hadColorBefore);
        if (hadColorBefore) {
            Quantity_Color colorAfter;
            obj0After->Color(colorAfter);
            QVERIFY(colorAfter.IsEqual(colorBefore));
        }

        // Clearing transparency while Auto Color Parts is active must leave CustomAspectsMap opaque after toggle off
        guiDoc->setNodeTransparency(n0, 0.5);
        QVERIFY(std::abs(guiDoc->nodeTransparency(n0) - 0.5) < 1e-6);
        guiDoc->setAutoPartColoring(true);
        guiDoc->setNodeTransparency(n0, 0.0);
        guiDoc->setAutoPartColoring(false);
        QVERIFY(std::abs(guiDoc->nodeTransparency(n0) - 0.0) < 1e-6);
        bool checkedClearedObj = false;
        guiDoc->foreachGraphicsObject(n0, [&](GraphicsObjectPtr obj) {
            checkedClearedObj = true;
            QVERIFY(!obj->IsTransparent() && obj->Transparency() <= 0.001);
            if (auto coloredShape = OccHandle<AIS_ColoredShape>::DownCast(obj)) {
                for (AIS_DataMapOfShapeDrawer::Iterator it(coloredShape->CustomAspectsMap()); it.More(); it.Next()) {
                    if (const OccHandle<AIS_ColoredDrawer>& drw = it.Value()) {
                        QVERIFY(!drw->HasOwnTransparency());
                        if (drw->HasOwnShadingAspect())
                            QVERIFY(drw->ShadingAspect()->Transparency() <= 0.001);
                    }
                }
            }
        });
        QVERIFY(checkedClearedObj);

        // 5. WidgetModelTree search filter + ShortcutGuard bypass in search box
        auto* modelTree = fx.mainWindow->findChild<WidgetModelTree*>();
        QVERIFY(modelTree != nullptr);
        auto* searchEdit = modelTree->findChild<QLineEdit*>();
        auto* treeWidget = modelTree->findChild<QTreeWidget*>();
        QVERIFY(searchEdit != nullptr && treeWidget != nullptr);

        // Ensure XDE tree displays Product names (matching default AppModule reset in main.cpp)
        {
            const WidgetModelTree_UserActions treeActions = modelTree->createUserActions(modelTree);
            for (QAction* act : treeActions.items) {
                if (act && act->data().toByteArray() == QByteArrayLiteral("Product")) {
                    act->trigger();
                    break;
                }
            }
            QApplication::processEvents();
        }

        modelTree->setFilterText(QStringLiteral("Hole16"));
        QApplication::processEvents();
        bool sawHole16Visible = false;
        bool sawObliqueHidden = false;
        for (QTreeWidgetItemIterator it(treeWidget); *it; ++it) {
            const QString text = (*it)->text(0);
            if (text.contains(QStringLiteral("Block_Hole16_Overlap"))) {
                sawHole16Visible = !(*it)->isHidden();
                QVERIFY((*it)->parent() && !(*it)->parent()->isHidden() && (*it)->parent()->isExpanded());
            }
            else if (text.contains(QStringLiteral("Separated_ObliqueWedge"))) {
                sawObliqueHidden = (*it)->isHidden();
            }
        }
        QVERIFY(sawHole16Visible);
        QVERIFY(sawObliqueHidden);

        searchEdit->setFocus();
        QApplication::processEvents();
        QVERIFY(ShortcutGuard::shouldBypassSingleKeyShortcut(fx.mainWindow.get()));
        guiDoc->setNodeVisible(n0, false);
        QTest::keyClicks(searchEdit, QStringLiteral("hxz s"));
        QTest::keyClick(searchEdit, Qt::Key_H, Qt::ShiftModifier);
        QTest::keyClick(searchEdit, Qt::Key_Space);
        QApplication::processEvents();
        QCOMPARE(searchEdit->text().toLower(), QStringLiteral("hole16hxz sh "));
        QCOMPARE(guiDoc->nodeVisibleState(n0), CheckState::Off);
        modelTree->clearFilter();
        guiDoc->setNodeVisible(n0, true);

        // 6. Context menu helper builds expected actions & executes callbacks
        int cntToggle = 0, cntIso = 0, cntExitIso = 0, cntZoom = 0, cntLocate = 0, cntShowAll = 0, cntSection = 0, cntMass = 0;
        double transpVal = -1.0;
        bool autoColorVal = false;
        AssemblyContextMenuActions menuActions;
        menuActions.hasSelection = true;
        menuActions.anySelectedVisible = true;
        menuActions.isIsolateActive = true;
        menuActions.hasPlanarFaceSelected = true;
        menuActions.toggleVisibility = [&] { ++cntToggle; };
        menuActions.isolateSelection = [&] { ++cntIso; };
        menuActions.exitIsolate = [&] { ++cntExitIso; };
        menuActions.setTransparency = [&](double v) { transpVal = v; };
        menuActions.zoomToSelected = [&] { ++cntZoom; };
        menuActions.locateInModelTree = [&] { ++cntLocate; };
        menuActions.showAllHidden = [&] { ++cntShowAll; };
        menuActions.setAutoPartColoring = [&](bool on) { autoColorVal = on; };
        menuActions.sectionFromSelectedFace = [&] { ++cntSection; };
        menuActions.openMassProperties = [&] { ++cntMass; };

        std::unique_ptr<QMenu> ctxMenu(createAssemblyContextMenu(menuActions, fx.mainWindow.get()));
        QVERIFY(ctxMenu != nullptr);
        QVERIFY(!ctxMenu->actions().isEmpty());
        QAction* actExitIso = nullptr;
        QAction* actShowAll = nullptr;
        QAction* actAutoColor = nullptr;
        QAction* actTransp50 = nullptr;
        for (QAction* act : ctxMenu->actions()) {
            if (act->text() == QObject::tr("Exit Isolate"))
                actExitIso = act;
            else if (act->text() == QObject::tr("Show All Hidden"))
                actShowAll = act;
            else if (act->text() == QObject::tr("Auto Color Parts"))
                actAutoColor = act;
            if (act->menu()) {
                for (QAction* sub : act->menu()->actions()) {
                    if (sub->text().contains(QStringLiteral("50%")))
                        actTransp50 = sub;
                }
            }
        }
        QVERIFY(actExitIso && actShowAll && actAutoColor && actTransp50);
        actExitIso->trigger();
        actShowAll->trigger();
        actAutoColor->trigger();
        actTransp50->trigger();
        QCOMPARE(cntExitIso, 1);
        QCOMPARE(cntShowAll, 1);
        QVERIFY(autoColorVal);
        QVERIFY(std::abs(transpVal - 0.5) < 1e-6);
    }

    // Verify sibling instance independence on test_sw_assembly.step (AIS_ConnectedInteractive)
    {
        WindowFixture swFx;
        QVERIFY(initWindowFixture(swFx, QStringLiteral("tests/inputs/test_sw_assembly.step")));
        std::vector<TreeNodeId> leafIds;
        traverseTree(swFx.doc->modelTree(), [&](TreeNodeId id) {
            if (swFx.doc->modelTree().nodeIsLeaf(id))
                leafIds.push_back(id);
        });
        QVERIFY(leafIds.size() >= 2);
        swFx.guiDoc->setNodeTransparency(leafIds[0], 0.5);
        QVERIFY(std::abs(swFx.guiDoc->nodeTransparency(leafIds[0]) - 0.5) < 1e-6);
        QVERIFY(std::abs(swFx.guiDoc->nodeTransparency(leafIds[1]) - 0.0) < 1e-6);
        bool siblingOpaque = true;
        swFx.guiDoc->foreachGraphicsObject(leafIds[1], [&](GraphicsObjectPtr obj) {
            if (obj->IsTransparent() || obj->Transparency() >= 0.01)
                siblingOpaque = false;
        });
        QVERIFY(siblingOpaque);
    }

    // Verify CommandToggleAutoPartColoring syncs pre-existing GuiDocument and disconnects cleanly on MainWindow destruction
    {
        const QString stepPath = resolveRepoPath(QStringLiteral("tests/inputs/test_eval_assembly.step"));
        QVERIFY(!stepPath.isEmpty());

        GuiApplication guiApp(AppModule::get()->application());
        guiApp.addGraphicsObjectDriver(makeOccHandle<GraphicsShapeObjectDriver>());
        guiApp.addGraphicsObjectDriver(makeOccHandle<GraphicsMeshObjectDriver>());
        guiApp.addGraphicsObjectDriver(makeOccHandle<GraphicsPointCloudObjectDriver>());

        DocumentPtr doc1 = AppModule::get()->application()->newDocument();
        QVERIFY(AppModule::get()->ioSystem()->importInDocument()
                .targetDocument(doc1)
                .withFilepath(filepathFrom(stepPath))
                .withParametersProvider(AppModule::get())
                .execute());
        GuiDocument* guiDoc1 = guiApp.findGuiDocument(doc1);
        QVERIFY(guiDoc1 != nullptr);

        auto mw = std::make_unique<MainWindow>(&guiApp);
        mw->resize(800, 600);
        mw->show();
        QVERIFY(QTest::qWaitForWindowExposed(mw.get()));
        QApplication::processEvents();

        QAction* actAutoColorCmd = nullptr;
        for (QAction* act : mw->findChildren<QAction*>()) {
            if (act && act->isCheckable() && act->text() == QObject::tr("Auto Color Parts")) {
                actAutoColorCmd = act;
                break;
            }
        }
        QVERIFY(actAutoColorCmd != nullptr);
        QVERIFY(!actAutoColorCmd->isChecked());

        guiDoc1->setAutoPartColoring(true);
        QVERIFY(actAutoColorCmd->isChecked());
        guiDoc1->setAutoPartColoring(false);
        QVERIFY(!actAutoColorCmd->isChecked());

        // Destroy MainWindow (and CommandToggleAutoPartColoring) while GuiApplication stays alive
        mw.reset();
        QApplication::processEvents();

        DocumentPtr doc2 = AppModule::get()->application()->newDocument();
        QVERIFY(AppModule::get()->ioSystem()->importInDocument()
                .targetDocument(doc2)
                .withFilepath(filepathFrom(stepPath))
                .withParametersProvider(AppModule::get())
                .execute());
        GuiDocument* guiDoc2 = guiApp.findGuiDocument(doc2);
        QVERIFY(guiDoc2 != nullptr);

        guiDoc1->setAutoPartColoring(true);
        guiDoc2->setAutoPartColoring(true);
        AppModule::get()->application()->closeDocument(doc2);
        AppModule::get()->application()->closeDocument(doc1);
    }
}

void TestAppWidgets::EngineeringEvaluationUi_test()
{
    WindowFixture fx;
    QVERIFY(initWindowFixture(fx, QStringLiteral("tests/inputs/test_eval_assembly.step")));

    GuiDocument* guiDoc = fx.guiDoc;
    WidgetGuiDocument* widgetDoc = fx.widgetDoc;
    QWidget* viewWidget = widgetDoc->view()->widget();
    const OccHandle<V3d_View>& v3dView = guiDoc->v3dView();
    const double dpr = widgetDoc->devicePixelRatioF();

    const TreeNodeId wedgeNode = findNodeByName(fx.doc, QStringLiteral("Separated_ObliqueWedge"));
    const TreeNodeId plateNode = findNodeByName(fx.doc, QStringLiteral("Plate_Hole10_Overlap"));
    QVERIFY(wedgeNode != 0 && plateNode != 0);

    // 1. WidgetMeasure Copy button + Esc exits measure
    widgetDoc->setMeasureOn(true);
    QApplication::processEvents();
    QVERIFY(widgetDoc->isMeasureOn());

    auto* widgetMeasure = widgetDoc->findChild<WidgetMeasure*>();
    QVERIFY(widgetMeasure != nullptr);
    auto* comboType = widgetMeasure->findChild<QComboBox*>(QStringLiteral("combo_MeasureType"));
    auto* btnCopy = widgetMeasure->findChild<QPushButton*>(QStringLiteral("btn_Copy"));
    QVERIFY(comboType != nullptr && btnCopy != nullptr);
    QVERIFY(!btnCopy->isEnabled());

    comboType->setCurrentIndex(7); // MeasureType::Area
    QApplication::processEvents();

    QTest::keyClick(fx.mainWindow.get(), Qt::Key_5, Qt::ControlModifier); // Top (+Z)
    QVERIFY(QTest::qWaitFor([&] { return !guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
    widgetDoc->view()->redraw();
    viewWidget->update();
    QTest::qWait(60);

    const std::optional<gp_Pnt> topWedgeCenter = findPlanarFaceWorldCentroid(fx.doc, wedgeNode, gp_Dir(0., 0., 1.));
    QVERIFY(topWedgeCenter.has_value());
    Standard_Integer pxTop = 0, pyTop = 0;
    v3dView->Convert(topWedgeCenter->X(), topWedgeCenter->Y(), topWedgeCenter->Z(), pxTop, pyTop);
    const QPoint clickTop(std::lround(pxTop / dpr), std::lround(pyTop / dpr));
    QMouseEvent moveTop(QEvent::MouseMove, QPointF(clickTop), viewWidget->mapToGlobal(clickTop), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(viewWidget, &moveTop);
    QApplication::processEvents();
    QTest::mouseClick(viewWidget, Qt::LeftButton, Qt::NoModifier, clickTop);
    QApplication::processEvents();

    QVERIFY(!widgetMeasure->copyableText().isEmpty());
    QVERIFY(btnCopy->isEnabled());
    btnCopy->click();
    QApplication::processEvents();
    QCOMPARE(QApplication::clipboard()->text(), widgetMeasure->copyableText());

    QTest::keyClick(fx.mainWindow.get(), Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(!widgetDoc->isMeasureOn());

    // 2. Section view from +Z and -Z planar faces (isReversedStandardDir sign check) + flip + S shortcut
    QApplication::sendEvent(viewWidget, &moveTop);
    QApplication::processEvents();
    QTest::mouseClick(viewWidget, Qt::LeftButton, Qt::NoModifier, clickTop);
    QApplication::processEvents();
    QCOMPARE(guiDoc->graphicsScene()->selectedCount(), 1);
    widgetDoc->sectionFromSelectedFace();
    QApplication::processEvents();

    QVERIFY(widgetDoc->isClipPlanesOn());
    auto* clipPlanes = widgetDoc->findChild<WidgetClipPlanes*>();
    QVERIFY(clipPlanes != nullptr);
    QVERIFY(clipPlanes->isAnyPlaneActive());
    auto* spinDirZ = clipPlanes->findChild<QDoubleSpinBox*>(QStringLiteral("spin_CustomDirZ"));
    auto* widgetCustom = clipPlanes->findChild<QWidget*>(QStringLiteral("widget_Custom"));
    QVERIFY(spinDirZ != nullptr && widgetCustom != nullptr);
    auto* spinCustomPos = widgetCustom->findChild<QDoubleSpinBox*>({}, Qt::FindDirectChildrenOnly);
    QVERIFY(spinCustomPos != nullptr);
    QVERIFY(spinDirZ->value() > 0.99);
    QVERIFY(std::abs(spinCustomPos->value() - topWedgeCenter->Z()) < 1e-2);

    widgetDoc->flipSectionDirection();
    QApplication::processEvents();
    QVERIFY(spinDirZ->value() < -0.99);

    // S shortcut toggles sectioning OFF
    QTest::keyClick(fx.mainWindow.get(), Qt::Key_S);
    QApplication::processEvents();
    QVERIFY(!clipPlanes->isAnyPlaneActive());
    QVERIFY(!widgetDoc->isClipPlanesOn());

    // Test -Z planar face (Bottom view Ctrl+6) at non-zero or known Z
    const std::optional<gp_Pnt> bottomWedgeCenter = findPlanarFaceWorldCentroid(fx.doc, wedgeNode, gp_Dir(0., 0., -1.));
    QVERIFY(bottomWedgeCenter.has_value());
    QTest::keyClick(fx.mainWindow.get(), Qt::Key_6, Qt::ControlModifier);
    QVERIFY(QTest::qWaitFor([&] { return !guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
    widgetDoc->view()->redraw();
    QTest::qWait(60);

    Standard_Integer pxBot = 0, pyBot = 0;
    v3dView->Convert(bottomWedgeCenter->X(), bottomWedgeCenter->Y(), bottomWedgeCenter->Z(), pxBot, pyBot);
    const QPoint clickBot(std::lround(pxBot / dpr), std::lround(pyBot / dpr));
    QMouseEvent moveBot(QEvent::MouseMove, QPointF(clickBot), viewWidget->mapToGlobal(clickBot), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(viewWidget, &moveBot);
    QApplication::processEvents();
    QTest::mouseClick(viewWidget, Qt::LeftButton, Qt::NoModifier, clickBot);
    QApplication::processEvents();

    widgetDoc->sectionFromSelectedFace();
    QApplication::processEvents();
    QVERIFY(clipPlanes->isAnyPlaneActive());
    QVERIFY(spinDirZ->value() < -0.99);
    QVERIFY(std::abs(spinCustomPos->value() - bottomWedgeCenter->Z()) < 1e-2);

    // S toggles OFF, S toggles ON again
    QTest::keyClick(fx.mainWindow.get(), Qt::Key_S);
    QApplication::processEvents();
    QVERIFY(!clipPlanes->isAnyPlaneActive());
    QTest::keyClick(fx.mainWindow.get(), Qt::Key_S);
    QApplication::processEvents();
    QVERIFY(clipPlanes->isAnyPlaneActive());
    QTest::keyClick(fx.mainWindow.get(), Qt::Key_S);
    QApplication::processEvents();

    // 3. DialogMassProperties & DialogInterference smoke tests
    {
        fx.guiApp->selectionModel()->clear();
        DialogMassProperties dlgMass(guiDoc, fx.mainWindow.get());
        QVERIFY(dlgMass.result().isValid);
        QVERIFY(dlgMass.result().hasSolidVolume);
        QVERIFY((dlgMass.result().volume / Quantity_CubicMillimeter) > 1000.0);

        auto* comboPreset = dlgMass.findChild<QComboBox*>();
        QVERIFY(comboPreset != nullptr);
        comboPreset->setCurrentIndex(2); // Steel45 (7.85)
        QApplication::processEvents();
        QVERIFY(std::abs((dlgMass.result().density / Quantity_GramPerCubicCentimeter) - 7.85) < 1e-3);

        auto* btnBox = dlgMass.findChild<QDialogButtonBox*>();
        QVERIFY(btnBox != nullptr);
        QPushButton* copyBtn = nullptr;
        for (QAbstractButton* btn : btnBox->buttons()) {
            if (btnBox->buttonRole(btn) == QDialogButtonBox::ActionRole)
                copyBtn = qobject_cast<QPushButton*>(btn);
        }
        QVERIFY(copyBtn != nullptr);
        copyBtn->click();
        QApplication::processEvents();
        QCOMPARE(QApplication::clipboard()->text(), dlgMass.formattedSummaryText());
    }

    {
        DialogInterference dlgInter(guiDoc, nullptr, fx.mainWindow.get());
        dlgInter.show();
        QVERIFY(QTest::qWaitFor([&] { return dlgInter.results().size() == 1; }, 4000));
        QVERIFY(std::abs(dlgInter.results().front().volumeMm3 - 3000.0) < 1e-1);
        auto* table = dlgInter.findChild<QTableWidget*>();
        QVERIFY(table != nullptr && table->rowCount() == 1);
        dlgInter.clearHighlights();
        dlgInter.close();
        QApplication::processEvents();
    }
}

void TestAppWidgets::ExternalToolsHotReloadAndScreenshot_test()
{
    // 1. Single-part STEP and high-precision binary STL export
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    {
        WindowFixture fx;
        QVERIFY(initWindowFixture(fx, QStringLiteral("tests/inputs/test_eval_assembly.step")));

        const TreeNodeId plateNode = findNodeByName(fx.doc, QStringLiteral("Plate_Hole10_Overlap"));
        QVERIFY(plateNode != 0);

        const FilePath stepOut = filepathFrom(tempDir.filePath(QStringLiteral("plate_part.step")));
        const TreeNodeId exportNodes[] = { plateNode };
        QVERIFY(ExternalTools::exportNodesToStep(fx.doc, exportNodes, stepOut));
        QVERIFY(QFileInfo(filepathTo<QString>(stepOut)).size() > 100);

        DocumentPtr reimportDoc = AppModule::get()->application()->newDocument();
        QVERIFY(AppModule::get()->ioSystem()->importInDocument().targetDocument(reimportDoc).withFilepath(stepOut).execute());
        QCOMPARE(reimportDoc->entityCount(), 1);
        AppModule::get()->application()->closeDocument(reimportDoc);

        const TopoDS_Shape plateShape = BRepMassProperties::worldShapeForNode(fx.doc, plateNode);
        QVERIFY(!plateShape.IsNull());
        const FilePath stlOut = filepathFrom(tempDir.filePath(QStringLiteral("plate_high.stl")));
        QVERIFY(ExternalTools::exportShapeToHighPrecisionStl(plateShape, stlOut));
        QVERIFY(QFileInfo(filepathTo<QString>(stlOut)).size() > 84);

        // 2. Clean viewport screenshot (White + Transparent background)
        fx.guiDoc->setViewTrihedronMode(GuiDocument::ViewTrihedronMode::AisViewCube);
        QTest::keyClick(fx.mainWindow.get(), Qt::Key_5, Qt::ControlModifier);
        QVERIFY(QTest::qWaitFor([&] { return !fx.guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
        fx.widgetDoc->view()->redraw();
        QTest::qWait(60);

        QVERIFY(ViewportScreenshot::captureCleanToClipboard(fx.guiDoc, ViewportScreenshotBackground::White));
        QApplication::processEvents();
        const QImage imgWhite = QApplication::clipboard()->image();
        QVERIFY(!imgWhite.isNull());
        QVERIFY(imgWhite.width() > 100 && imgWhite.height() > 100);
        const QRgb cornerWhite = imgWhite.pixel(2, 2);
        QCOMPARE(qRed(cornerWhite), 255);
        QCOMPARE(qGreen(cornerWhite), 255);
        QCOMPARE(qBlue(cornerWhite), 255);
        QCOMPARE(qAlpha(cornerWhite), 255);

        // Allow Windows clipboard handle (and any clipboard observer) to settle before second write
        QTest::qWait(250);
        const QImage imgTranspDirect = ViewportScreenshot::captureCleanImage(fx.guiDoc, ViewportScreenshotBackground::Transparent);
        QVERIFY(!imgTranspDirect.isNull());
        QVERIFY(imgTranspDirect.hasAlphaChannel());
        QCOMPARE(qAlpha(imgTranspDirect.pixel(2, 2)), 0);

        // Use solid face on Separated_ObliqueWedge (no hole at centroid) for opaque geometry pixel check
        const TreeNodeId wedgeNode = findNodeByName(fx.doc, QStringLiteral("Separated_ObliqueWedge"));
        QVERIFY(wedgeNode != 0);
        const std::optional<gp_Pnt> wedgeCenter = findPlanarFaceWorldCentroid(fx.doc, wedgeNode, gp_Dir(0., 0., 1.));
        QVERIFY(wedgeCenter.has_value());
        Standard_Integer pxGeom = 0, pyGeom = 0;
        fx.guiDoc->v3dView()->Convert(wedgeCenter->X(), wedgeCenter->Y(), wedgeCenter->Z(), pxGeom, pyGeom);
        QVERIFY(pxGeom >= 0 && pxGeom < imgTranspDirect.width() && pyGeom >= 0 && pyGeom < imgTranspDirect.height());
        QCOMPARE(qAlpha(imgTranspDirect.pixel(pxGeom, pyGeom)), 255);

        bool okTranspClipboard = false;
        for (int attempt = 0; attempt < 6 && !okTranspClipboard; ++attempt) {
            if (ViewportScreenshot::captureCleanToClipboard(fx.guiDoc, ViewportScreenshotBackground::Transparent)) {
                QApplication::processEvents();
                if (!QApplication::clipboard()->image().isNull())
                    okTranspClipboard = true;
            }
            if (!okTranspClipboard)
                QTest::qWait(100);
        }
        QVERIFY(okTranspClipboard);
        const QImage imgTransp = QApplication::clipboard()->image();
        QVERIFY(!imgTransp.isNull());
        QVERIFY(imgTransp.hasAlphaChannel());
        QCOMPARE(qAlpha(imgTransp.pixel(2, 2)), 0);
        QCOMPARE(qAlpha(imgTransp.pixel(pxGeom, pyGeom)), 255);

        const QMimeData* mime = QApplication::clipboard()->mimeData();
        QVERIFY(mime != nullptr && mime->hasFormat(QStringLiteral("PNG")));
    }

    // 3. Hot-reload preserves camera pose, zoom, and part visibility
    {
        const QString srcStep = resolveRepoPath(QStringLiteral("tests/inputs/test_eval_assembly.step"));
        QVERIFY(!srcStep.isEmpty());
        const QString watchedPath = tempDir.filePath(QStringLiteral("watched_eval.step"));
        QVERIFY(QFile::copy(srcStep, watchedPath));

        GuiApplication guiApp(AppModule::get()->application());
        guiApp.addGraphicsObjectDriver(makeOccHandle<GraphicsShapeObjectDriver>());
        guiApp.addGraphicsObjectDriver(makeOccHandle<GraphicsMeshObjectDriver>());
        guiApp.addGraphicsObjectDriver(makeOccHandle<GraphicsPointCloudObjectDriver>());

        MainWindow mainWindow(&guiApp);
        mainWindow.resize(1024, 768);
        mainWindow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&mainWindow));
        QVERIFY(QTest::qWaitForWindowActive(&mainWindow));

        const FilePath fpWatched = filepathFrom(watchedPath);
        const FilePath watchedFiles[] = { fpWatched };
        mainWindow.openDocumentsFromList(watchedFiles);
        auto* widgetMainCtrl = mainWindow.findChild<WidgetMainControl*>();
        QVERIFY(widgetMainCtrl != nullptr);
        QVERIFY(QTest::qWaitFor([&] {
            WidgetGuiDocument* w = widgetMainCtrl->currentWidgetGuiDocument();
            return w && w->guiDocument()
                && w->guiDocument()->document()->entityCount() == 1
                && !w->guiDocument()->graphicsBoundingBox().IsVoid();
        }, 5000));
        QTest::qWait(150);
        QApplication::processEvents();

        WidgetGuiDocument* widgetDoc = widgetMainCtrl->currentWidgetGuiDocument();
        GuiDocument* guiDoc = widgetDoc->guiDocument();
        DocumentPtr doc = guiDoc->document();

        const TreeNodeId plateNodeBefore = findNodeByName(doc, QStringLiteral("Plate_Hole10_Overlap"));
        const TreeNodeId wedgeNodeBefore = findNodeByName(doc, QStringLiteral("Separated_ObliqueWedge"));
        QVERIFY(plateNodeBefore != 0 && wedgeNodeBefore != 0);
        guiDoc->setNodeVisible(plateNodeBefore, false);
        QCOMPARE(guiDoc->nodeVisibleState(plateNodeBefore), CheckState::Off);

        const OccHandle<V3d_View>& v3dView = guiDoc->v3dView();
        v3dView->SetProj(0.4, -0.8, 0.5);
        v3dView->SetScale(0.025);
        widgetDoc->view()->redraw();
        QTest::qWait(80);
        const GuiDocument::CameraState camBefore = guiDoc->captureCameraState();
        QVERIFY(camBefore.isValid);

        bool sawDestroyed = false;
        bool sawAdded = false;
        auto connDes = doc->signalEntityAboutToBeDestroyed.connectSlot([&](TreeNodeId) { sawDestroyed = true; });
        auto connAdd = doc->signalEntityAdded.connectSlot([&](TreeNodeId) { sawAdded = true; });

        // Atomic file replacement on disk
        QFile inFile(watchedPath);
        QVERIFY(inFile.open(QIODevice::ReadOnly));
        QByteArray stepBytes = inFile.readAll();
        inFile.close();
        stepBytes.append("\n/* hot-reload marker */\n");

        const QString tmpReplace = watchedPath + QStringLiteral(".tmp");
        QFile outFile(tmpReplace);
        QVERIFY(outFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(outFile.write(stepBytes), qint64(stepBytes.size()));
        outFile.flush();
        outFile.close();
        QVERIFY(QFile::remove(watchedPath));
        QVERIFY(QFile::rename(tmpReplace, watchedPath));

        QVERIFY(QTest::qWaitFor([&] {
            return sawDestroyed && sawAdded && !guiDoc->skipFitAllOnEntityAdded();
        }, 6000));
        QTest::qWait(100);
        QApplication::processEvents();
        connDes.disconnect();
        connAdd.disconnect();

        const GuiDocument::CameraState camAfter = guiDoc->captureCameraState();
        QVERIFY(camAfter.isValid);
        QVERIFY(camAfter.eye.Distance(camBefore.eye) < 1e-3);
        QVERIFY(camAfter.center.Distance(camBefore.center) < 1e-3);
        QVERIFY(camAfter.up.Angle(camBefore.up) < 1e-3);
        QVERIFY(std::abs(camAfter.scale - camBefore.scale) < 1e-5);

        const TreeNodeId plateNodeAfter = findNodeByName(doc, QStringLiteral("Plate_Hole10_Overlap"));
        const TreeNodeId wedgeNodeAfter = findNodeByName(doc, QStringLiteral("Separated_ObliqueWedge"));
        QVERIFY(plateNodeAfter != 0 && wedgeNodeAfter != 0);
        QCOMPARE(guiDoc->nodeVisibleState(plateNodeAfter), CheckState::Off);
        QCOMPARE(guiDoc->nodeVisibleState(wedgeNodeAfter), CheckState::On);

        AppModule::get()->application()->closeDocument(doc);
    }

    // 4. Zero hardcoded personal paths in src/ and tests/
#ifdef MAYO_SOURCE_DIR
    const QStringList forbiddenPatterns = {
        QStringLiteral("F:\\SW ") + QStringLiteral("2025"),
        QStringLiteral("F:/SW ") + QStringLiteral("2025"),
        QStringLiteral("D:\\Bambu ") + QStringLiteral("Studio"),
        QStringLiteral("D:/Bambu ") + QStringLiteral("Studio"),
        QStringLiteral("C:\\Users\\") + QStringLiteral("Administrator"),
        QStringLiteral("C:/Users/") + QStringLiteral("Administrator")
    };
    const QString repoRoot = QStringLiteral(MAYO_SOURCE_DIR);
    for (const QString& subDir : { QStringLiteral("src"), QStringLiteral("tests") }) {
        QDirIterator it(QDir(repoRoot).filePath(subDir), { QStringLiteral("*.h"), QStringLiteral("*.cpp") }, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString filePath = it.next();
            QFile f(filePath);
            QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
            const QString content = QString::fromUtf8(f.readAll());
            for (const QString& pat : forbiddenPatterns) {
                QVERIFY2(
                    !content.contains(pat, Qt::CaseInsensitive),
                    qPrintable(QString("Hardcoded personal path '%1' found in %2").arg(pat, filePath))
                );
            }
        }
    }
#endif
}

namespace {

class DummyPaletteAppContext : public IAppContext {
public:
    explicit DummyPaletteAppContext(GuiApplication* guiApp)
        : m_guiApp(guiApp)
    {}

    GuiApplication* guiApp() const override { return m_guiApp; }
    TaskManager* taskMgr() const override { return nullptr; }
    V3dViewController* v3dViewController(const GuiDocument*) const override { return nullptr; }
    QWidget* widgetMain() const override { return nullptr; }
    QWidget* widgetPage(Page) const override { return nullptr; }
    Page currentPage() const override { return Page::Documents; }
    void setCurrentPage(Page) override {}
    Document::Identifier currentDocument() const override { return -1; }
    void setCurrentDocument(Document::Identifier) override {}
    int findDocumentIndex(Document::Identifier) const override { return -1; }
    Document::Identifier findDocumentFromIndex(int) const override { return -1; }
    void updateControlsEnabledStatus() override {}

private:
    GuiApplication* m_guiApp = nullptr;
};

template<int Tag>
class DummyPaletteCommand : public Command {
public:
    static inline constexpr std::string_view Name =
        Tag == 0 ? "test.palette.measure"
                 : (Tag == 1 ? "test.palette.wireframe" : "test.palette.disabled");

    DummyPaletteCommand(
        IAppContext* context,
        const QString& text,
        const QKeySequence& shortcut,
        bool enabled,
        int* triggerCount
    )
        : Command(context),
          m_enabled(enabled),
          m_triggerCount(triggerCount)
    {
        QAction* act = this->createAction();
        act->setText(text);
        if (!shortcut.isEmpty())
            act->setShortcut(shortcut);
        act->setEnabled(enabled);
    }

    bool getEnabledStatus() const override { return m_enabled; }

    void execute() override
    {
        if (m_triggerCount)
            ++(*m_triggerCount);
    }

private:
    bool m_enabled = true;
    int* m_triggerCount = nullptr;
};

} // namespace

void TestAppWidgets::V120_UiAndDesktop_test()
{
    // 1. WidgetMouseGesture: 4-sector and 8-sector angular hit-testing & deadzone
    {
        QWidget host;
        host.resize(400, 400);
        WidgetMouseGesture wheel(&host);
        QVERIFY(!wheel.isGestureActive());
        QCOMPARE(wheel.activationRadius(), 28);
        QCOMPARE(wheel.activeSectorIndex(), -1);
        QVERIFY(wheel.activeCommandId().isEmpty());

        const QPoint center(200, 200);

        // 4-sector mode: Up(0), Right(1), Down(2), Left(3)
        wheel.setSectors({
            { QStringLiteral("Top"), QStringLiteral("view.top") },
            { QStringLiteral("Right"), QStringLiteral("view.right") },
            { QStringLiteral("Bottom"), QStringLiteral("view.bottom") },
            { QStringLiteral("Left"), QStringLiteral("view.left") }
        });
        wheel.beginGesture(center);
        QVERIFY(wheel.isGestureActive());
        QCOMPARE(wheel.activeSectorIndex(), -1);

        // Inside deadzone (< 28px)
        wheel.updateCursor(QPoint(200, 200 - 20));
        QCOMPARE(wheel.activeSectorIndex(), -1);
        QVERIFY(wheel.activeCommandId().isEmpty());

        // Exact deadzone threshold (>= 28px North)
        wheel.updateCursor(QPoint(200, 200 - 28));
        QCOMPARE(wheel.activeSectorIndex(), 0);
        QCOMPARE(wheel.activeCommandId(), QStringLiteral("view.top"));

        // Cardinal directions
        wheel.updateCursor(QPoint(200 + 60, 200));
        QCOMPARE(wheel.activeSectorIndex(), 1);
        QCOMPARE(wheel.activeCommandId(), QStringLiteral("view.right"));

        wheel.updateCursor(QPoint(200, 200 + 60));
        QCOMPARE(wheel.activeSectorIndex(), 2);
        QCOMPARE(wheel.activeCommandId(), QStringLiteral("view.bottom"));

        wheel.updateCursor(QPoint(200 - 60, 200));
        QCOMPARE(wheel.activeSectorIndex(), 3);
        QCOMPARE(wheel.activeCommandId(), QStringLiteral("view.left"));

        // Return inside deadzone
        wheel.updateCursor(QPoint(204, 196));
        QCOMPARE(wheel.activeSectorIndex(), -1);
        QVERIFY(wheel.activeCommandId().isEmpty());

        wheel.endGesture();
        QVERIFY(!wheel.isGestureActive());
        QCOMPARE(wheel.activeSectorIndex(), -1);
        QVERIFY(!wheel.isVisible());

        // 8-sector mode: Up(0), Up-Right(1), Right(2), Down-Right(3), Down(4), Down-Left(5), Left(6), Up-Left(7)
        wheel.setSectors({
            { QStringLiteral("N"), QStringLiteral("dir.n") },
            { QStringLiteral("NE"), QStringLiteral("dir.ne") },
            { QStringLiteral("E"), QStringLiteral("dir.e") },
            { QStringLiteral("SE"), QStringLiteral("dir.se") },
            { QStringLiteral("S"), QStringLiteral("dir.s") },
            { QStringLiteral("SW"), QStringLiteral("dir.sw") },
            { QStringLiteral("W"), QStringLiteral("dir.w") },
            { QStringLiteral("NW"), QStringLiteral("dir.nw") }
        });
        wheel.beginGesture(center);

        const struct DirectionSample {
            QPoint offset;
            int expectedIndex;
            const char* expectedCmd;
        } samples[] = {
            { QPoint(0, -60), 0, "dir.n" },
            { QPoint(45, -45), 1, "dir.ne" },
            { QPoint(60, 0), 2, "dir.e" },
            { QPoint(45, 45), 3, "dir.se" },
            { QPoint(0, 60), 4, "dir.s" },
            { QPoint(-45, 45), 5, "dir.sw" },
            { QPoint(-60, 0), 6, "dir.w" },
            { QPoint(-45, -45), 7, "dir.nw" }
        };
        for (const DirectionSample& s : samples) {
            wheel.updateCursor(center + s.offset);
            QCOMPARE(wheel.activeSectorIndex(), s.expectedIndex);
            QCOMPARE(wheel.activeCommandId(), QLatin1String(s.expectedCmd));
        }

        // Verify painting succeeds cleanly
        const QPixmap rendered = wheel.grab();
        QVERIFY(!rendered.isNull());

        wheel.endGesture();
        QVERIFY(!wheel.isGestureActive());
    }

    // 2. DefaultPropertyEditorFactory: visual QKeySequenceEdit, preset sync, and live conflict check
    {
        AppModuleProperties* props = AppModule::get()->properties();
        QVERIFY(props != nullptr);
        auto restoreShortcuts = gsl::finally([props] {
            props->applyShortcutPreset(ShortcutPreset::Solidworks2Mayo);
        });
        props->applyShortcutPreset(ShortcutPreset::Solidworks2Mayo);

        DefaultPropertyEditorFactory factory;
        QWidget host;

        QWidget* editorMeasure = factory.createEditor(&props->shortcutMeasure, &host);
        QWidget* editorPalette = factory.createEditor(&props->shortcutCommandPalette, &host);
        QWidget* editorVisibility = factory.createEditor(&props->shortcutToggleVisibility, &host);
        QWidget* editorPlain = factory.createEditor(&props->lastSelectedFormatFilter, &host);
        QVERIFY(editorMeasure && editorPalette && editorVisibility && editorPlain);

        // Shortcut properties use composite QKeySequenceEdit widget (not plain QLineEdit)
        QVERIFY(qobject_cast<QLineEdit*>(editorMeasure) == nullptr);
        QVERIFY(qobject_cast<QLineEdit*>(editorPalette) == nullptr);
        QVERIFY(qobject_cast<QLineEdit*>(editorPlain) != nullptr);
        QVERIFY(editorPlain->findChild<QKeySequenceEdit*>() == nullptr);

        auto* keyEditMeasure = editorMeasure->findChild<QKeySequenceEdit*>();
        auto* keyEditPalette = editorPalette->findChild<QKeySequenceEdit*>();
        auto* keyEditVisibility = editorVisibility->findChild<QKeySequenceEdit*>();
        auto* btnClearMeasure = editorMeasure->findChild<QToolButton*>();
        QVERIFY(keyEditMeasure && keyEditPalette && keyEditVisibility && btnClearMeasure);

        QCOMPARE(keyEditMeasure->keySequence(), QKeySequence(QStringLiteral("Ctrl+F")));
        QCOMPARE(keyEditPalette->keySequence(), QKeySequence(QStringLiteral("Ctrl+K")));
        QCOMPARE(keyEditVisibility->keySequence(), QKeySequence(QStringLiteral("H")));
        QVERIFY(keyEditMeasure->toolTip().isEmpty());
        QVERIFY(keyEditVisibility->toolTip().isEmpty());

        // Switching preset updates editors on syncEditorWithProperty()
        props->applyShortcutPreset(ShortcutPreset::StandardSolidWorks);
        factory.syncEditorWithProperty(editorMeasure);
        factory.syncEditorWithProperty(editorPalette);
        QCOMPARE(keyEditMeasure->keySequence(), QKeySequence(QStringLiteral("M")));
        QCOMPARE(keyEditPalette->keySequence(), QKeySequence(QStringLiteral("Ctrl+K")));

        // Setting duplicate shortcut triggers red border + conflict tooltip on BOTH editors
        keyEditMeasure->setKeySequence(QKeySequence(QStringLiteral("H")));
        QApplication::processEvents();
        QCOMPARE(to_QString(props->shortcutMeasure.value()), QStringLiteral("H"));
        QVERIFY(!keyEditMeasure->styleSheet().isEmpty());
        QVERIFY(!keyEditMeasure->toolTip().isEmpty());
        QVERIFY(!keyEditVisibility->styleSheet().isEmpty());
        QVERIFY(!keyEditVisibility->toolTip().isEmpty());

        // Clearing via "×" button clears property and resolves conflict on both editors
        btnClearMeasure->click();
        QApplication::processEvents();
        QVERIFY(props->shortcutMeasure.value().empty());
        QVERIFY(keyEditMeasure->keySequence().isEmpty());
        QVERIFY(keyEditMeasure->styleSheet().isEmpty());
        QVERIFY(keyEditMeasure->toolTip().isEmpty());
        QVERIFY(keyEditVisibility->styleSheet().isEmpty());
        QVERIFY(keyEditVisibility->toolTip().isEmpty());
    }

    // 3. SingleInstanceGuard: primary/secondary Win32 named-pipe IPC
#ifdef Q_OS_WIN
    {
        const QString uniqueKey = QStringLiteral("Solidworks2Mayo_TestIPC_%1_%2")
            .arg(QCoreApplication::applicationPid())
            .arg(QDateTime::currentMSecsSinceEpoch());

        SingleInstanceGuard primary(uniqueKey);
        QVERIFY(primary.tryAcquirePrimary());
        QVERIFY(primary.isPrimary());

        QStringList receivedFiles;
        int signalCount = 0;
        QObject::connect(
            &primary, &SingleInstanceGuard::openFilesRequested,
            [&](const QStringList& files) {
                receivedFiles = files;
                ++signalCount;
            }
        );

        SingleInstanceGuard secondary(uniqueKey);
        QVERIFY(!secondary.tryAcquirePrimary());
        QVERIFY(!secondary.isPrimary());

        const QStringList expectedFiles = {
            QStringLiteral("C:/a.step"),
            QStringLiteral("C:/b.step")
        };
        QVERIFY(secondary.sendOpenFilesToPrimary(expectedFiles, 2000));
        QVERIFY(QTest::qWaitFor([&] {
            return signalCount == 1
                && receivedFiles.size() == expectedFiles.size()
                && receivedFiles.at(0) == expectedFiles.at(0)
                && receivedFiles.at(1) == expectedFiles.at(1);
        }, 3000));

        // Empty list sends wake-up token and still delivers openFilesRequested({})
        QVERIFY(secondary.sendOpenFilesToPrimary({}, 2000));
        QVERIFY(QTest::qWaitFor([&] { return signalCount == 2 && receivedFiles.isEmpty(); }, 3000));
    }
#endif

    // 4-7. Scene-backed widget tests on test_eval_assembly.step
    WindowFixture fx;
    QVERIFY(initWindowFixture(fx, QStringLiteral("tests/inputs/test_eval_assembly.step")));

    GuiDocument* guiDoc = fx.guiDoc;
    WidgetGuiDocument* widgetDoc = fx.widgetDoc;
    QWidget* viewWidget = widgetDoc->view()->widget();
    const OccHandle<V3d_View>& v3dView = guiDoc->v3dView();
    const double dpr = widgetDoc->devicePixelRatioF();

    const TreeNodeId wedgeNode = findNodeByName(fx.doc, QStringLiteral("Separated_ObliqueWedge"));
    QVERIFY(wedgeNode != 0);

    // 4. DialogCommandPalette: command + assembly part filtering, keyboard navigation, Enter & partSelected
    {
        DummyPaletteAppContext dummyCtx(fx.guiApp.get());
        CommandContainer cmdContainer(&dummyCtx);
        int measureTriggered = 0;
        int wireframeTriggered = 0;
        int disabledTriggered = 0;
        cmdContainer.addNamedCommand<DummyPaletteCommand<0>>(
            QStringLiteral("&Measure Geometry"), QKeySequence(QStringLiteral("Ctrl+F")), true, &measureTriggered
        );
        cmdContainer.addNamedCommand<DummyPaletteCommand<1>>(
            QStringLiteral("&Wireframe Display"), QKeySequence(QStringLiteral("Z")), true, &wireframeTriggered
        );
        cmdContainer.addNamedCommand<DummyPaletteCommand<2>>(
            QStringLiteral("Disabled Command"), QKeySequence(), false, &disabledTriggered
        );

        // Command search + mnemonic stripping + Enter execution
        {
            DialogCommandPalette palette(&cmdContainer, guiDoc, fx.mainWindow.get());
            QVERIFY(palette.resultsList()->count() >= 2);

            // Disabled command must be skipped
            palette.setFilterText(QStringLiteral("Disabled Command"));
            QCOMPARE(palette.resultsList()->count(), 0);

            // Filter for Wireframe command and trigger via Enter
            palette.setFilterText(QStringLiteral("wireframe display"));
            QCOMPARE(palette.resultsList()->count(), 1);
            QCOMPARE(palette.resultsList()->item(0)->text(), QStringLiteral("Wireframe Display"));

            QTest::keyClick(palette.searchEdit(), Qt::Key_Return);
            QApplication::processEvents();
            QCOMPARE(wireframeTriggered, 1);
            QCOMPARE(measureTriggered, 0);
            QCOMPARE(disabledTriggered, 0);
        }

        // Assembly part search + partSelected(TreeNodeId) signal
        {
            DialogCommandPalette palette(&cmdContainer, guiDoc, fx.mainWindow.get());
            TreeNodeId selectedNode = 0;
            QObject::connect(&palette, &DialogCommandPalette::partSelected, [&](TreeNodeId nodeId) {
                selectedNode = nodeId;
            });

            palette.setFilterText(QStringLiteral("ObliqueWedge"));
            QVERIFY(palette.resultsList()->count() >= 1);
            const QString partItemText = palette.resultsList()->item(0)->text();
            QVERIFY(partItemText.contains(QStringLiteral("[Part]")));
            QVERIFY(partItemText.contains(QStringLiteral("Separated_ObliqueWedge")));

            QTest::keyClick(palette.searchEdit(), Qt::Key_Return);
            QApplication::processEvents();
            QCOMPARE(selectedNode, wedgeNode);
        }

        // Up/Down list navigation while focus stays in searchEdit + Esc closes
        {
            DialogCommandPalette palette(&cmdContainer, guiDoc, fx.mainWindow.get());
            QVERIFY(palette.resultsList()->count() >= 2);
            QCOMPARE(palette.resultsList()->currentRow(), 0);

            QSignalSpy spyRejected(&palette, &QDialog::rejected);
            QTest::keyClick(palette.searchEdit(), Qt::Key_Down);
            QCOMPARE(palette.resultsList()->currentRow(), 1);
            QTest::keyClick(palette.searchEdit(), Qt::Key_Up);
            QCOMPARE(palette.resultsList()->currentRow(), 0);
            QTest::keyClick(palette.searchEdit(), Qt::Key_Escape);
            QCOMPARE(spyRejected.count(), 1);
            QCOMPARE(palette.result(), static_cast<int>(QDialog::Rejected));
        }
    }

    // 5. GuiDocument PBR shading & Dynamic LOD (MSAA save/restore)
    {
        bool pbrSignalLast = false;
        int pbrSignalCount = 0;
        auto connPbr = guiDoc->signalPbrShadingChanged.connectSlot([&](bool on) {
            pbrSignalLast = on;
            ++pbrSignalCount;
        });

        QVERIFY(!guiDoc->isPbrShadingOn());
        guiDoc->setPbrShadingOn(true);
        QVERIFY(guiDoc->isPbrShadingOn());
        QCOMPARE(pbrSignalCount, 1);
        QVERIFY(pbrSignalLast);
#if OCC_VERSION_HEX >= 0x070400
        QCOMPARE(v3dView->ShadingModel(), Graphic3d_TypeOfShadingModel_Pbr);
#endif

        guiDoc->setPbrShadingOn(false);
        QVERIFY(!guiDoc->isPbrShadingOn());
        QCOMPARE(pbrSignalCount, 2);
        QVERIFY(!pbrSignalLast);
#if OCC_VERSION_HEX >= 0x070400
        QCOMPARE(v3dView->ShadingModel(), Graphic3d_TypeOfShadingModel_Phong);
#endif
        connPbr.disconnect();

        // Dynamic LOD
        QVERIFY(guiDoc->graphicsObjectCount() >= 1);
        const Standard_Integer origMsaa = v3dView->ChangeRenderingParams().NbMsaaSamples;
        const Standard_Boolean origAA = v3dView->ChangeRenderingParams().IsAntialiasingEnabled;
        const size_t origThreshold = guiDoc->dynamicLodObjectThreshold();
        auto restoreLod = gsl::finally([&] {
            guiDoc->setDynamicLodActive(false);
            guiDoc->setDynamicLodObjectThreshold(origThreshold);
            guiDoc->setDynamicLodEnabled(true);
            v3dView->ChangeRenderingParams().NbMsaaSamples = origMsaa;
            v3dView->ChangeRenderingParams().IsAntialiasingEnabled = origAA;
        });

        v3dView->ChangeRenderingParams().NbMsaaSamples = 4;
        v3dView->ChangeRenderingParams().IsAntialiasingEnabled = Standard_True;

        guiDoc->setDynamicLodEnabled(true);
        guiDoc->setDynamicLodObjectThreshold(1);
        guiDoc->setDynamicLodActive(true);
        QVERIFY(guiDoc->isDynamicLodActive());
        QCOMPARE(v3dView->ChangeRenderingParams().NbMsaaSamples, 0);
        QCOMPARE(v3dView->ChangeRenderingParams().IsAntialiasingEnabled, Standard_False);
        QCOMPARE(v3dView->ChangeRenderingParams().ToEnableDepthPrepass, Standard_True);

        guiDoc->setDynamicLodActive(false);
        QVERIFY(!guiDoc->isDynamicLodActive());
        QCOMPARE(v3dView->ChangeRenderingParams().NbMsaaSamples, 4);
        QCOMPARE(v3dView->ChangeRenderingParams().IsAntialiasingEnabled, Standard_True);

        // Threshold above object count prevents activation
        guiDoc->setDynamicLodObjectThreshold(guiDoc->graphicsObjectCount() + 100);
        guiDoc->setDynamicLodActive(true);
        QVERIFY(!guiDoc->isDynamicLodActive());
    }

    // 6. WidgetMeasure PMI pinning (pinCurrentMeasurement persists across setMeasureOn(false), clearPinnedMeasurements resets)
    {
        auto countDisplayed = [&]() -> int {
            int count = 0;
            guiDoc->graphicsScene()->foreachDisplayedObject([&](const GraphicsObjectPtr&) { ++count; });
            return count;
        };

        widgetDoc->setMeasureOn(true);
        QApplication::processEvents();
        QVERIFY(widgetDoc->isMeasureOn());

        auto* widgetMeasure = widgetDoc->findChild<WidgetMeasure*>();
        QVERIFY(widgetMeasure != nullptr);
        auto* comboType = widgetMeasure->findChild<QComboBox*>(QStringLiteral("combo_MeasureType"));
        auto* btnPin = widgetMeasure->findChild<QPushButton*>(QStringLiteral("btn_Pin"));
        auto* btnClearPinned = widgetMeasure->findChild<QPushButton*>(QStringLiteral("btn_ClearPinned"));
        QVERIFY(comboType && btnPin && btnClearPinned);
        QCOMPARE(widgetMeasure->pinnedMeasurementCount(), 0);
        QVERIFY(!btnPin->isEnabled());
        QVERIFY(!btnClearPinned->isEnabled());

        comboType->setCurrentIndex(7); // MeasureType::Area
        QApplication::processEvents();

        guiDoc->setViewCameraOrientation(V3d_Zpos, GuiDocument::ViewOrientationFlag_FitAll);
        QVERIFY(QTest::qWaitFor([&] { return !guiDoc->viewCameraAnimation()->isRunning(); }, 2500));
        widgetDoc->view()->redraw();
        viewWidget->update();
        QTest::qWait(60);

        const int displayedBaseline = countDisplayed();
        const std::optional<gp_Pnt> topWedgeCenter = findPlanarFaceWorldCentroid(fx.doc, wedgeNode, gp_Dir(0., 0., 1.));
        QVERIFY(topWedgeCenter.has_value());
        Standard_Integer pxTop = 0, pyTop = 0;
        v3dView->Convert(topWedgeCenter->X(), topWedgeCenter->Y(), topWedgeCenter->Z(), pxTop, pyTop);
        const QPoint clickTop(std::lround(pxTop / dpr), std::lround(pyTop / dpr));
        QMouseEvent moveTop(QEvent::MouseMove, QPointF(clickTop), viewWidget->mapToGlobal(clickTop), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewWidget, &moveTop);
        QApplication::processEvents();
        QTest::mouseClick(viewWidget, Qt::LeftButton, Qt::NoModifier, clickTop);
        QApplication::processEvents();

        QVERIFY(!widgetMeasure->copyableText().isEmpty());
        QVERIFY(btnPin->isEnabled());
        const int displayedWithActive = countDisplayed();
        QVERIFY(displayedWithActive > displayedBaseline);

        // Pin active measurement to 3D
        widgetMeasure->pinCurrentMeasurement();
        QApplication::processEvents();
        QCOMPARE(widgetMeasure->pinnedMeasurementCount(), 1);
        QVERIFY(!btnPin->isEnabled());
        QVERIFY(btnClearPinned->isEnabled());
        QVERIFY(btnClearPinned->text().contains(QStringLiteral("(1)")));
        QCOMPARE(countDisplayed(), displayedWithActive);

        // Closing/exiting Measure mode must keep pinned 3D annotation visible
        widgetDoc->setMeasureOn(false);
        QApplication::processEvents();
        QVERIFY(!widgetDoc->isMeasureOn());
        QCOMPARE(widgetMeasure->pinnedMeasurementCount(), 1);
        QCOMPARE(countDisplayed(), displayedWithActive);

        // Clearing pinned removes AIS display and resets count to 0
        widgetMeasure->clearPinnedMeasurements();
        QApplication::processEvents();
        QCOMPARE(widgetMeasure->pinnedMeasurementCount(), 0);
        QVERIFY(!btnClearPinned->isEnabled());
        QCOMPARE(countDisplayed(), displayedBaseline);
    }

    // 7. DialogInterference translucent clash X-ray (0.75 transparency on clash parts, restored on clearHighlights/close)
    {
        fx.guiApp->selectionModel()->clear();
        QApplication::processEvents();

        DialogInterference dlgInter(guiDoc, nullptr, fx.mainWindow.get());
        dlgInter.show();
        QVERIFY(QTest::qWaitFor([&] { return dlgInter.results().size() == 1; }, 4000));

        const TreeNodeId clashNodeA = dlgInter.results().front().nodeIdA;
        const TreeNodeId clashNodeB = dlgInter.results().front().nodeIdB;
        QVERIFY(clashNodeA != 0 && clashNodeB != 0);

        auto* checkTranslucent = dlgInter.findChild<QCheckBox*>();
        QVERIFY(checkTranslucent != nullptr);
        QVERIFY(checkTranslucent->isChecked());

        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeA) - 0.75) < 1e-3);
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeB) - 0.75) < 1e-3);

        // Unchecking restores 0.0; rechecking re-applies 0.75
        checkTranslucent->setChecked(false);
        QApplication::processEvents();
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeA) - 0.0) < 1e-3);
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeB) - 0.0) < 1e-3);

        checkTranslucent->setChecked(true);
        QApplication::processEvents();
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeA) - 0.75) < 1e-3);
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeB) - 0.75) < 1e-3);

        // clearHighlights() restores transparency to 0.0
        dlgInter.clearHighlights();
        QApplication::processEvents();
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeA) - 0.0) < 1e-3);
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeB) - 0.0) < 1e-3);

        // Re-apply via toggle off/on and verify close() also restores transparency to 0.0
        checkTranslucent->setChecked(false);
        checkTranslucent->setChecked(true);
        QApplication::processEvents();
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeA) - 0.75) < 1e-3);
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeB) - 0.75) < 1e-3);

        dlgInter.close();
        QApplication::processEvents();
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeA) - 0.0) < 1e-3);
        QVERIFY(std::abs(guiDoc->nodeTransparency(clashNodeB) - 0.0) < 1e-3);
    }
}

} // namespace Mayo

int main(int argc, char* argv[])
{
    Mayo::QtOpenGlUtils::platformSetup(argc, argv);
    QApplication app(argc, argv);
    Mayo::TestAppWidgets tc;
    return QTest::qExec(&tc, argc, argv);
}
