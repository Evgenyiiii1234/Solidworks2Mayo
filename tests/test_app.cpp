/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

// Avoid MSVC conflicts with M_E, M_LOG2, ...
#if defined(_MSC_VER) && !defined(_USE_MATH_DEFINES)
#  define _USE_MATH_DEFINES
#endif

#include "test_app.h"

#include "../src/app/app_module.h"
#include "../src/app/document_files_watcher.h"
#include "../src/app/external_tools_detect.h"
#include "../src/app/qstring_utils.h"
#include "../src/app/qtgui_utils.h"
#include "../src/app/recent_files.h"
#include "../src/base/application.h"
#include "../src/base/brep_utils.h"
#include "../src/base/caf_utils.h"
#include "../src/base/document.h"
#include "../src/base/io_system.h"
#include "../src/io_occ/io_occ.h"
#include "../src/qtcommon/filepath_conv.h"
#include "../src/qtcommon/qstring_conv.h"
#include "../src/qtcommon/qtcore_utils.h"

#include <BRepAdaptor_Surface.hxx>
#include <GeomAbs_SurfaceType.hxx>

#include <QtCore/QtDebug>
#include <QtCore/QDataStream>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTemporaryFile>
#include <QtCore/QVariant>

#include <map>
#include <set>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtTest/QSignalSpy>

namespace Mayo {

namespace {

QPixmap createColorPixmap(const QColor& color, const QSize& size = {64, 64})
{
    QPixmap pix(size);
    QPainter painter(&pix);
    painter.fillRect(0, 0, size.width(), size.height(), color);
    return pix;
}

FilePath temporaryFilePath()
{
    QTemporaryFile file;
    return file.open() ? filepathFrom(QFileInfo(file)) : FilePath{};
}

RecentFile createRecentFile(const QPixmap& thumbnail)
{
    RecentFile rf;
    QTemporaryFile file;
    if (file.open()) {
        rf.filepath = filepathFrom(QFileInfo(file));
        rf.thumbnailTimestamp = RecentFile::timestampLastModified(rf.filepath);
    }

    rf.thumbnail.imageData = QtGuiUtils::toQByteArray(thumbnail);
    rf.thumbnail.imageCacheKey = thumbnail.cacheKey();
    return rf;
}

} // namespace

void TestApp::DocumentFilesWatcher_test()
{
    auto app = makeOccHandle<Application>();

    DocumentFilesWatcher docFilesWatcher(app);
    const int signalSendDelay_ms = 250;
    docFilesWatcher.setSignalSendDelay(signalSendDelay_ms * Quantity_Millisecond);
    docFilesWatcher.enable(true);
    Document::Identifier changedDocId = -1;
    int signalCallCount = 0;
    docFilesWatcher.signalDocumentFileChanged.connectSlot([&](DocumentPtr changedDoc) {
        changedDocId = changedDoc->identifier();
        ++signalCallCount;
    });

    const FilePath cadFilePath = "tests/outputs/temp-cube.ply";
    int writeCounter = 0;
    auto fnWriteModifiedCadFile = [&]{
        QFile inFile(QStringLiteral("tests/inputs/cube.ply"));
        QVERIFY(inFile.open(QIODevice::ReadOnly));
        QByteArray bytes = inFile.readAll();
        // Ensure distinct size/content on each write so Windows ReadDirectoryChangesW never coalesces identical overwrites
        bytes.append(QByteArray(++writeCounter, ' '));
        QFile outFile(filepathTo<QString>(cadFilePath));
        QVERIFY(outFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(outFile.write(bytes), qint64(bytes.size()));
        outFile.flush();
    };

    fnWriteModifiedCadFile();
    DocumentPtr doc = app->newDocument();
    doc->setFilePath(cadFilePath);

    // Check file change on document is caught
    bool okWait = false;
    this->runWithinEventLoop([&]{
        fnWriteModifiedCadFile();
        okWait = QTest::qWaitFor([&]{ return changedDocId != -1; });
    });
    QVERIFY(okWait);
    QCOMPARE(signalCallCount, 1);
    QCOMPARE(changedDocId, doc->identifier());

    // Check further file changes are not monitored until last one is acknowledged
    changedDocId = -1;
    signalCallCount = 0;
    this->runWithinEventLoop([&]{
        fnWriteModifiedCadFile();
        QTest::qWait(signalSendDelay_ms * 1.5);
    });
    QCOMPARE(changedDocId, -1);
    QCOMPARE(signalCallCount, 0);

    // Check closing document unmonitors file in DocumentFilesWatcher
    docFilesWatcher.acknowledgeDocumentFileChange(doc);
    app->closeDocument(doc);
    changedDocId = -1;
    this->runWithinEventLoop([&]{
        fnWriteModifiedCadFile();
        QTest::qWait(signalSendDelay_ms * 1.5);
     });
    QCOMPARE(changedDocId, -1);
    QCOMPARE(signalCallCount, 0);
}

void TestApp::DocumentFilesWatcher_atomicReplace_test()
{
    auto app = makeOccHandle<Application>();
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString targetPath = tempDir.filePath(QStringLiteral("atomic_watched.ply"));
    const FilePath targetFilePath = filepathFrom(targetPath);

    QFile srcFile(QStringLiteral("tests/inputs/cube.ply"));
    QVERIFY(srcFile.open(QIODevice::ReadOnly));
    const QByteArray baseBytes = srcFile.readAll();

    auto fnAtomicReplace = [&](int seq) {
        const QString tmpPath = targetPath + QStringLiteral(".tmp");
        QFile tmpFile(tmpPath);
        QVERIFY(tmpFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QByteArray data = baseBytes;
        data.append(QByteArray(seq, '\n'));
        QCOMPARE(tmpFile.write(data), qint64(data.size()));
        tmpFile.flush();
        tmpFile.close();
        if (QFile::exists(targetPath))
            QVERIFY(QFile::remove(targetPath));
        QVERIFY(QFile::rename(tmpPath, targetPath));
    };

    fnAtomicReplace(1);

    DocumentFilesWatcher docFilesWatcher(app);
    docFilesWatcher.setSignalSendDelay(120 * Quantity_Millisecond);
    docFilesWatcher.enable(true);

    int signalCallCount = 0;
    Document::Identifier lastDocId = -1;
    docFilesWatcher.signalDocumentFileChanged.connectSlot([&](DocumentPtr changedDoc) {
        lastDocId = changedDoc->identifier();
        ++signalCallCount;
    });

    DocumentPtr doc = app->newDocument();
    doc->setFilePath(targetFilePath);

    // 1st atomic delete+rename replacement
    bool ok1 = false;
    this->runWithinEventLoop([&]{
        fnAtomicReplace(2);
        ok1 = QTest::qWaitFor([&]{ return signalCallCount == 1; }, 4000);
    });
    QVERIFY(ok1);
    QCOMPARE(lastDocId, doc->identifier());

    // Acknowledge and perform 2nd atomic delete+rename replacement to ensure watch remains armed
    docFilesWatcher.acknowledgeDocumentFileChange(doc);
    bool ok2 = false;
    this->runWithinEventLoop([&]{
        fnAtomicReplace(3);
        ok2 = QTest::qWaitFor([&]{ return signalCallCount == 2; }, 4000);
    });
    QVERIFY(ok2);
    QCOMPARE(lastDocId, doc->identifier());

    app->closeDocument(doc);
}

void TestApp::FilePathConv_test()
{
    const char strTestPath[] = "../as1-oc-214 - 測試文件.stp";

    {
        const QByteArray testPathQt = strTestPath;
        const FilePath testPath = filepathFrom(testPathQt);
        QCOMPARE(filepathTo<QByteArray>(testPath), testPathQt);
    }

    {
        const QString testPathQt = strTestPath;
        const FilePath testPath = filepathFrom(testPathQt);
        QCOMPARE(filepathTo<QString>(testPath), testPathQt);
    }
}

void TestApp::QStringUtils_append_test()
{
    QFETCH(QString, strExpected);
    QFETCH(QString, str1);
    QFETCH(QString, str2);
    QFETCH(QLocale, locale);

    QString strActual = str1;
    QStringUtils::append(&strActual, str2, locale);
    QCOMPARE(strActual, strExpected);
}

void TestApp::QStringUtils_append_test_data()
{
    QTest::addColumn<QString>("strExpected");
    QTest::addColumn<QString>("str1");
    QTest::addColumn<QString>("str2");
    QTest::addColumn<QLocale>("locale");

    QTest::newRow("locale_c")
            << QString("1234")
            << QStringLiteral("12")
            << QStringLiteral("34")
            << QLocale::c();
    QTest::newRow("locale_fr")
            << QString("1234")
            << QStringLiteral("12")
            << QStringLiteral("34")
            << QLocale(QLocale::French);
    QTest::newRow("locale_arabic")
            << QString("3412")
            << QStringLiteral("12")
            << QStringLiteral("34")
            << QLocale(QLocale::Arabic);
    QTest::newRow("locale_syriac")
            << QString("3412")
            << QStringLiteral("12")
            << QStringLiteral("34")
            << QLocale(QLocale::Syriac);
}

void TestApp::QStringUtils_text_test()
{
    QFETCH(QString, strActual);
    QFETCH(QString, strExpected);
    QCOMPARE(strActual, strExpected);
}

void TestApp::QStringUtils_text_test_data()
{
    QTest::addColumn<QString>("strActual");
    QTest::addColumn<QString>("strExpected");

    const QStringUtils::TextOptions opts_c_si_2 = { QLocale::c(), UnitSystem::SI, 2 };
    const QStringUtils::TextOptions opts_fr_si_2 = {
        QLocale(QLocale::French, QLocale::France), UnitSystem::SI, 2 };
    QTest::newRow("c_0.1")
            << QStringUtils::text(0.1, opts_c_si_2)
            << QStringLiteral("0.1");
    QTest::newRow("c_0.155")
            << QStringUtils::text(0.155, opts_c_si_2)
            << QStringLiteral("0.15");
    QTest::newRow("c_0.159")
            << QStringUtils::text(0.159, opts_c_si_2)
            << QStringLiteral("0.16");
    QTest::newRow("fr_1.4995")
            << QStringUtils::text(1.4995, opts_fr_si_2)
            << QStringLiteral("1,5");
    QTest::newRow("c_pnt0.55,4.8977,15.1445")
            << QStringUtils::text(gp_Pnt(0.55, 4.8977, 15.1445), opts_c_si_2)
            << QStringLiteral("(0.55mm 4.9mm 15.14mm)");
}

void TestApp::RecentFiles_test()
{
    RecentFiles recentFiles;
    recentFiles.push_back(createRecentFile(createColorPixmap(Qt::blue)));
    recentFiles.push_back(createRecentFile(createColorPixmap(Qt::white)));
    recentFiles.push_back(createRecentFile(createColorPixmap(Qt::red)));

    RecentFiles recentFiles_read;
    {
        QByteArray data;
        QDataStream wstream(&data, QIODevice::WriteOnly);
        AppModule::writeRecentFiles(wstream, recentFiles);
        QDataStream rstream(&data, QIODevice::ReadOnly);
        AppModule::readRecentFiles(rstream, &recentFiles_read);
    }

    QCOMPARE(recentFiles.size(), recentFiles_read.size());
    for (RecentFiles::size_type i = 0; i < recentFiles.size(); ++i) {
        const RecentFile& lhs = recentFiles.at(i);
        const RecentFile& rhs = recentFiles_read.at(i);
        QCOMPARE(lhs.filepath, rhs.filepath);
        QVERIFY(lhs.thumbnailTimestamp != -1);
        QCOMPARE(lhs.thumbnailTimestamp, rhs.thumbnailTimestamp);
        QCOMPARE(lhs.thumbnail.imageData.size(), rhs.thumbnail.imageData.size());
        const QPixmap lhsPix = QtGuiUtils::toQPixmap(lhs.thumbnail.imageData);
        const QPixmap rhsPix = QtGuiUtils::toQPixmap(rhs.thumbnail.imageData);
        const QImage lhsImg = lhsPix.toImage();
        const QImage rhsImg = rhsPix.toImage();
        for (int x = 0; x < lhsPix.width(); ++x) {
            for (int y = 0; y < lhsPix.height(); ++y) {
                QCOMPARE(lhsImg.pixel(x, y), rhsImg.pixel(x, y));
            }
        } // endfor
    }
}

void TestApp::RecentFiles_QPixmap_test()
{
    QByteArray bytes;
    {
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream << uint32_t(1);
        stream << filepathTo<QString>(temporaryFilePath());
        stream << QPixmap();//createColorPixmap(Qt::blue);
        stream << qint64(1);
    }

    {
        RecentFiles recentFiles;
        QDataStream stream(bytes);
        // Should not crash
        AppModule::readRecentFiles(stream, &recentFiles);
    }
}

void TestApp::AppUiState_test()
{
    AppUiState uiState;
    // NOTE
    // This is the result of:
    //     QWidget widget;
    //     auto data = widget.saveGeometry();
    const uint8_t widgetSaveGeometry_data[] = {
        0x01, 0xD9, 0xD0, 0xCB, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x02, 0x7F, 0x00, 0x00, 0x01, 0xDF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x02, 0x7F, 0x00, 0x00, 0x01, 0xDF, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x7F, 0x00, 0x00, 0x01, 0xDF
    };
    uiState.set("mainWindowGeometry", AppUiState::Variant{widgetSaveGeometry_data});
    uiState.set("pageDocuments_isLeftSideBarVisible", true);
    const std::vector<uint8_t> blobSave = AppUiState::toBlob(uiState);

    bool ok = false;
    const auto uiState_read = AppUiState::fromBlob(blobSave, &ok);
    QVERIFY(ok);
    QCOMPARE(
        uiState.get("mainWindowGeometry"),
        uiState_read.get("mainWindowGeometry")
    );
    QCOMPARE(
        uiState.get("pageDocuments_isLeftSideBarVisible"),
        uiState_read.get("pageDocuments_isLeftSideBarVisible")
    );
 }

void TestApp::StringConv_test()
{
    const QString text = "test_éç²µ§_测试_Тест";
    QCOMPARE(to_QString(string_conv<TCollection_AsciiString>(text)), text);
    QCOMPARE(to_QString(to_OccHandleHAsciiString(text)), text);
    QCOMPARE(to_QString(to_stdString(text)), text);
    QCOMPARE(to_QString(to_OccExtString(text)), text);
}

void TestApp::QtGuiUtils_test()
{
    const QColor qtColor(51, 75, 128);
    const QColor qtColorA(51, 75, 128, 87);
    auto occColor = QtGuiUtils::toColor<Quantity_Color>(qtColor);
    auto occColorA = QtGuiUtils::toColor<Quantity_ColorRGBA>(qtColorA);
    QCOMPARE(QtGuiUtils::toQColor(occColor), qtColor);
    QCOMPARE(QtGuiUtils::toQColor(occColorA), qtColorA);
}

void TestApp::ImportSwAssembly_test()
{
    auto app = makeOccHandle<Application>();
    IO::System ioSystem;
    ioSystem.addFactoryReader(std::make_unique<IO::OccFactoryReader>());
    IO::addPredefinedFormatProbes(&ioSystem);

    const FilePath stepFilePath = "tests/inputs/test_sw_assembly.step";
    QCOMPARE(ioSystem.probeFormat(stepFilePath), IO::Format_STEP);

    DocumentPtr doc = app->newDocument();
    const bool okImport = ioSystem.importInDocument().targetDocument(doc).withFilepath(stepFilePath).execute();
    QVERIFY(okImport);
    QCOMPARE(doc->entityCount(), 1);

    const TDF_Label rootLabel = doc->firstEntityNodeLabel();
    QVERIFY(XCaf::isShapeAssembly(rootLabel));
    const TDF_LabelSequence rootComponents = XCaf::shapeComponents(rootLabel);
    QVERIFY(rootComponents.Size() >= 3);

    int planarFaceCount = 0;
    int curvedFaceCount = 0;
    int nonIdentityLocationCount = 0;
    traverseTree(doc->modelTree(), [&](TreeNodeId nodeId) {
        const TDF_Label lbl = doc->modelTree().nodeData(nodeId);
        if (XCaf::isShapeReference(lbl)) {
            if (!XCaf::shapeReferenceLocation(lbl).IsIdentity())
                ++nonIdentityLocationCount;
        }
        if (XCaf::isShapeSimple(lbl)) {
            const TopoDS_Shape shape = XCaf::shape(lbl);
            BRepUtils::forEachSubFace(shape, [&](const TopoDS_Face& face) {
                const GeomAbs_SurfaceType surfType = BRepAdaptor_Surface(face).GetType();
                if (surfType == GeomAbs_Plane)
                    ++planarFaceCount;
                else if (surfType == GeomAbs_Cylinder || surfType == GeomAbs_Cone || surfType == GeomAbs_Sphere || surfType == GeomAbs_BSplineSurface)
                    ++curvedFaceCount;
            });
        }
    });

    QVERIFY(nonIdentityLocationCount >= 2);
    QVERIFY(planarFaceCount >= 6);
    QVERIFY(curvedFaceCount >= 2);
}

void TestApp::ExternalToolsDetect_test()
{
    // Verify default AppModule properties contain zero hardcoded personal paths
    QVERIFY(AppModule::get()->properties()->solidWorksExePath.value().empty());
    QVERIFY(AppModule::get()->properties()->bambuStudioExePath.value().empty());

    struct MockStore {
        std::set<QString> files;
        std::map<QPair<QString, QString>, QString> regValues;
        std::map<QString, QStringList> regSubKeys;
        QStringList drives;
        std::map<QString, QString> envVars;
    };

    auto makeProbe = [](const MockStore* store) {
        ToolPathProbe probe;
        probe.fileExists = [store](const FilePath& fp) {
            const QString norm = QDir::cleanPath(filepathTo<QString>(fp)).toLower();
            return store->files.count(norm) != 0;
        };
        probe.readRegistryString = [store](const QString& key, const QString& valName) {
            auto it = store->regValues.find({ key, valName });
            return it != store->regValues.cend() ? it->second : QString{};
        };
        probe.listRegistrySubKeys = [store](const QString& key) {
            auto it = store->regSubKeys.find(key);
            return it != store->regSubKeys.cend() ? it->second : QStringList{};
        };
        probe.driveRoots = [store]() { return store->drives; };
        probe.envVar = [store](const char* name) {
            auto it = store->envVars.find(QString::fromLatin1(name));
            return it != store->envVars.cend() ? it->second : QString{};
        };
        return probe;
    };

    // 1. SolidWorks 2025 registry detection
    {
        MockStore store;
        const QString swFolder = QStringLiteral("X:/CAD/SOLIDWORKS 2025");
        const QString swExe = swFolder + QStringLiteral("/SLDWORKS.exe");
        store.files.insert(QDir::cleanPath(swExe).toLower());
        store.regValues[{
            QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\SolidWorks\\SOLIDWORKS 2025\\Setup"),
            QStringLiteral("SolidWorks Folder")
        }] = swFolder;

        const FilePath detected = detectSolidWorksExecutable(makeProbe(&store));
        QCOMPARE(QDir::cleanPath(filepathTo<QString>(detected)).toLower(), QDir::cleanPath(swExe).toLower());
    }

    // 2. SolidWorks standard drive fallback when registry is empty
    {
        MockStore store;
        store.drives = QStringList{ QStringLiteral("C:/"), QStringLiteral("E:/") };
        const QString swExe = QStringLiteral("E:/Program Files/SOLIDWORKS Corp/SOLIDWORKS 2025/SLDWORKS.exe");
        store.files.insert(QDir::cleanPath(swExe).toLower());

        const FilePath detected = detectSolidWorksExecutable(makeProbe(&store));
        QCOMPARE(QDir::cleanPath(filepathTo<QString>(detected)).toLower(), QDir::cleanPath(swExe).toLower());
    }

    // 3. Bambu Studio registry detection
    {
        MockStore store;
        const QString bambuExe = QStringLiteral("X:/Tools/Bambu Studio/bambu-studio.exe");
        store.files.insert(QDir::cleanPath(bambuExe).toLower());
        store.regValues[{
            QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\bambu-studio.exe"),
            QString()
        }] = QStringLiteral("\"") + bambuExe + QStringLiteral("\" \"%1\"");

        const FilePath detected = detectBambuStudioExecutable(makeProbe(&store));
        QCOMPARE(QDir::cleanPath(filepathTo<QString>(detected)).toLower(), QDir::cleanPath(bambuExe).toLower());
    }

    // 4. Bambu Studio LOCALAPPDATA / drive fallback
    {
        MockStore store;
        store.envVars[QStringLiteral("LOCALAPPDATA")] = QStringLiteral("C:/Users/TestUser/AppData/Local");
        const QString bambuExe = QStringLiteral("C:/Users/TestUser/AppData/Local/Programs/Bambu Studio/bambu-studio.exe");
        store.files.insert(QDir::cleanPath(bambuExe).toLower());

        const FilePath detected = detectBambuStudioExecutable(makeProbe(&store));
        QCOMPARE(QDir::cleanPath(filepathTo<QString>(detected)).toLower(), QDir::cleanPath(bambuExe).toLower());
    }

    // 5. resolveExecutablePath preference + missing fallback + both missing
    {
        MockStore store;
        const QString configuredExe = QStringLiteral("Z:/Custom/SLDWORKS.exe");
        const QString detectedExe = QStringLiteral("E:/Program Files/SOLIDWORKS Corp/SOLIDWORKS 2025/SLDWORKS.exe");
        store.files.insert(QDir::cleanPath(configuredExe).toLower());
        store.files.insert(QDir::cleanPath(detectedExe).toLower());
        const ToolPathProbe probe = makeProbe(&store);
        auto detector = [&] { return filepathFrom(detectedExe); };

        // Configured exists -> preferred over detector
        const FilePath resPreferred = resolveExecutablePath(filepathFrom(configuredExe), detector, probe);
        QCOMPARE(QDir::cleanPath(filepathTo<QString>(resPreferred)).toLower(), QDir::cleanPath(configuredExe).toLower());

        // Configured missing -> falls back to detector
        const FilePath missingExe = filepathFrom(QStringLiteral("Z:/Missing/SLDWORKS.exe"));
        const FilePath resFallback = resolveExecutablePath(missingExe, detector, probe);
        QCOMPARE(QDir::cleanPath(filepathTo<QString>(resFallback)).toLower(), QDir::cleanPath(detectedExe).toLower());

        // Both missing -> returns empty
        const FilePath resEmpty = resolveExecutablePath(missingExe, [] { return filepathFrom(QStringLiteral("Z:/NoSuch/SLDWORKS.exe")); }, probe);
        QVERIFY(resEmpty.empty());
    }
}

void TestApp::initTestCase()
{
    int argc = 0;
    m_app = new QGuiApplication(argc, nullptr);
}

void TestApp::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void TestApp::runWithinEventLoop(const std::function<void()>& fn, int delayMSec)
{
    QTimer::singleShot(delayMSec, m_app, [&]{
        fn();
        m_app->exit();
    });
    m_app->exec();
}

} // namespace Mayo
