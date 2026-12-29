/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "test_measure.h"

#include "qttest_utils.h"
#include "../src/base/application.h"
#include "../src/base/brep_utils.h"
#include "../src/base/caf_utils.h"
#include "../src/base/geom_utils.h"
#include "../src/base/io_system.h"
#include "../src/base/math_const.h"
#include "../src/base/task_manager.h"
#include "../src/base/task_progress.h"
#include "../src/base/unit_system.h"
#include "../src/base/xcaf.h"
#include "../src/io_occ/io_occ.h"
#include "../src/io_occ/io_occ_stl.h"
#include "../src/measure/bom_exporter.h"
#include "../src/measure/geometry_diff.h"
#include "../src/measure/interference_detector.h"
#include "../src/measure/measure_display.h"
#include "../src/measure/measure_mass_properties.h"
#include "../src/measure/measure_tool_brep.h"
#include "../src/measure/print_dfm_analyzer.h"
#include "../qtcommon/qstring_conv.h"

#include <AIS_Shape.hxx>
#include <BRep_Builder.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <Bnd_Box.hxx>
#include <Geom_BSplineCurve.hxx>
#include <GeomConvert_ApproxCurve.hxx>
#include <GC_MakeCircle.hxx>
#include <GC_MakeEllipse.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Pln.hxx>

#include <QtCore/QStringList>
#include <QtCore/QtDebug>
#include <cmath>

namespace Mayo {

namespace {

bool compareCircle(const gp_Circ& lhs, const gp_Circ& rhs, double tolerance = Precision::Confusion())
{
    return GeomUtils::equal(lhs.Location(), rhs.Location(), tolerance)
            && GeomUtils::equal(lhs.Axis().Direction(), rhs.Axis().Direction(), tolerance)
            && std::abs(lhs.Radius() - rhs.Radius()) < tolerance;
}

TopoDS_Edge makePolygonEdge(const TColgp_Array1OfPnt& points)
{
    TopoDS_Edge edge;
    BRep_Builder builder;
    builder.MakeEdge(edge, new Poly_Polygon3D(points));
    return edge;
}

// Builds a degree-3 BSpline edge whose 4 control poles are all collinear, ie an edge that is
// geometrically a straight segment from p0 to p1 but represented as a non-trivial BSpline curve
// (mimics artifacts produced by some CAD importers instead of a native Geom_Line)
TopoDS_Edge makeQuasiLinearBSplineEdge(const gp_Pnt& p0, const gp_Pnt& p1)
{
    constexpr int degree = 3;
    constexpr int nbPoles = 4;

    TColgp_Array1OfPnt poles(1, nbPoles);
    for (int i = 0; i < nbPoles; ++i) {
        const double t = static_cast<double>(i) / (nbPoles - 1);
        const gp_Pnt pnt{
            p0.X() + t * (p1.X() - p0.X()),
            p0.Y() + t * (p1.Y() - p0.Y()),
            p0.Z() + t * (p1.Z() - p0.Z())
        };
        poles.SetValue(i + 1, pnt);
    }

    // Clamped knot vector: single interior span, degree-3 curve, 4 poles
    TColStd_Array1OfReal knots(1, 2);
    knots.SetValue(1, 0.);
    knots.SetValue(2, 1.);
    TColStd_Array1OfInteger mults(1, 2);
    mults.SetValue(1, degree + 1);
    mults.SetValue(2, degree + 1);

    return BRepBuilderAPI_MakeEdge(makeOccHandle<Geom_BSplineCurve>(poles, knots, mults, degree));
}

} // namespace

void TestMeasure::BRepVertexPosition_test()
{
    const gp_Pnt pnt(154.5, 0.87, -487.64);
    const TopoDS_Vertex vertex = BRepBuilderAPI_MakeVertex(pnt);
    const gp_Pnt pntRes = MeasureToolBRep::brepVertexPosition(vertex);
    QVERIFY(GeomUtils::equal(pntRes, pnt));
}

void TestMeasure::BRepCircle_Regular_test()
{
    const gp_Pnt pntCenter{ 75.5, 0.8, 2548.16 };
    const gp_Dir dirNormal{ 1, 1, 1 };
    const double radius = 58.;
    const GC_MakeCircle makeCircle(gp_Ax2(pntCenter, dirNormal), radius);
    const TopoDS_Edge edge = BRepBuilderAPI_MakeEdge(makeCircle.Value(), 0, 1.57);
    const MeasureCircle circleRes = MeasureToolBRep::brepCircle(edge);
    QVERIFY(GeomUtils::equal(circleRes.pntAnchor, GeomUtils::d0(BRepAdaptor_Curve(edge), 0)));
    QVERIFY(circleRes.isArc);
    QVERIFY(compareCircle(circleRes.value, makeCircle.Value()->Circ()));
}

void TestMeasure::BRepCircle_Ellipse_test()
{
    const gp_Pnt pntCenter{ -57.4, 4487.56, 1.8 };
    const gp_Dir dirNormal{ 1, 0, 1 };
    const double radius = 95.;
    const GC_MakeEllipse makeEllipse(gp_Ax2(pntCenter, dirNormal), radius, radius);
    const TopoDS_Edge edge = BRepBuilderAPI_MakeEdge(makeEllipse.Value(), 0, 2.27);
    const MeasureCircle circleRes = MeasureToolBRep::brepCircle(edge);
    QVERIFY(GeomUtils::equal(circleRes.pntAnchor, GeomUtils::d0(BRepAdaptor_Curve(edge), 0)));
    QVERIFY(circleRes.isArc);
    QVERIFY(compareCircle(circleRes.value, gp_Circ(gp_Ax2(pntCenter, dirNormal), radius)));
}

void TestMeasure::BRepCircle_PseudoCircle_test()
{
    const gp_Pnt pntCenter{ 41.85, 1547.27, 45.89 };
    const gp_Dir dirNormal{ 0.5, 1.25, 0.8 };
    const double radius = 25.48;
    const GC_MakeCircle makeCircle(gp_Ax2(pntCenter, dirNormal), radius);
    GeomConvert_ApproxCurve approxCircle(makeCircle.Value(), Precision::Approximation(), GeomAbs_C1, 2048, 8);
    QVERIFY(approxCircle.IsDone());
    QVERIFY(approxCircle.HasResult());
    const TopoDS_Edge edge = BRepBuilderAPI_MakeEdge(approxCircle.Curve(), 0, 2.98);
    const MeasureCircle circleRes = MeasureToolBRep::brepCircle(edge);
    QVERIFY(GeomUtils::equal(circleRes.pntAnchor, GeomUtils::d0(BRepAdaptor_Curve(edge), 0)));
    QVERIFY(circleRes.isArc);
    QVERIFY(compareCircle(circleRes.value, makeCircle.Value()->Circ(), Precision::Approximation()));
}

void TestMeasure::BRepCircle_PolygonEdge_test()
{
    const gp_Pnt pntCenter{ 41.85, 1547.27, 45.89 };
    const double radius = 25.48;
    const int pntCount = 128;
    TColgp_Array1OfPnt points(1, pntCount);
    for (int i = 0; i < pntCount; ++i) {
        const double a = 1.5 * MathConst::pi * (static_cast<double>(i) / static_cast<double>(pntCount));
        const double x = radius * std::cos(a);
        const double y = radius * std::sin(a);
        points.ChangeValue(i + 1) = gp_Pnt{ pntCenter.X() + x, pntCenter.Y() + y, pntCenter.Z() };
    }

    const TopoDS_Edge edge = makePolygonEdge(points);
    const MeasureCircle circle = MeasureToolBRep::brepCircle(edge);
    const GC_MakeCircle makeGeomCircle(gp_Ax2(pntCenter, gp::DZ()), radius);
    QVERIFY(compareCircle(circle.value, makeGeomCircle.Value()->Circ()));
    QVERIFY(circle.isArc);
}

void TestMeasure::BRepMinDistance_TwoPoints_test()
{
    const gp_Pnt pnt1{ 41.85, 1547.27, 45.89 };
    const gp_Pnt pnt2{ -57.4, 4487.56, 1.8 };
    const TopoDS_Shape shape1 = BRepBuilderAPI_MakeVertex(pnt1);
    const TopoDS_Shape shape2 = BRepBuilderAPI_MakeVertex(pnt2);
    const MeasureDistance minDist = MeasureToolBRep::brepMinDistance(shape1, shape2);
    QVERIFY(GeomUtils::equal(minDist.pnt1, pnt1));
    QVERIFY(GeomUtils::equal(minDist.pnt2, pnt2));
    QCOMPARE(UnitSystem::millimeters(minDist.value).value, pnt1.Distance(pnt2));
}

void TestMeasure::BRepMinDistance_TwoBoxes_test()
{
    const gp_Pnt box1_min{ 5, 5, 5 };
    const gp_Pnt box1_max{ 20, 7, 7 };
    const gp_Pnt box2_min{ 40, 5, 5 };
    const gp_Pnt box2_max{ 55, 7, 7 };
    const TopoDS_Shape shape1 = BRepPrimAPI_MakeBox(box1_min, box1_max);
    const TopoDS_Shape shape2 = BRepPrimAPI_MakeBox(box2_min, box2_max);
    const MeasureDistance minDist = MeasureToolBRep::brepMinDistance(shape1, shape2);
    QCOMPARE(UnitSystem::millimeters(minDist.value).value, std::abs(box1_max.X() - box2_min.X()));
    QCOMPARE(UnitSystem::millimeters(minDist.value).value, minDist.pnt1.Distance(minDist.pnt2));
}

void TestMeasure::BRepMinDistance_TwoConfusedFaces_test()
{
    const TopoDS_Face face1 = BRepBuilderAPI_MakeFace(gp_Pln(gp::XOY()));
    const TopoDS_Face face2 = BRepBuilderAPI_MakeFace(gp_Pln(gp::XOY()));
    try {
        const MeasureDistance minDist = MeasureToolBRep::brepMinDistance(face1, face2);
        QCOMPARE(minDist.value.value(), 0.);
    } catch (const IMeasureError& err) {
        qDebug() << to_QString(err.message());
    }
}

void TestMeasure::BRepAngle_TwoLinesIntersect_test()
{
    const TopoDS_Shape shape1 = BRepBuilderAPI_MakeEdge(gp_Lin(gp::Origin(), gp::DX()));
    const TopoDS_Shape shape2 = BRepBuilderAPI_MakeEdge(gp_Lin(gp::Origin(), gp::DY()));
    const MeasureAngle angle = MeasureToolBRep::brepAngle(shape1, shape2);
    QVERIFY(GeomUtils::equal(angle.pntCenter, gp::Origin()));
    QCOMPARE(angle.value, 90. * Quantity_Degree);
}

void TestMeasure::BRepAngle_TwoLinesParallelError_test()
{
    const TopoDS_Shape shape1 = BRepBuilderAPI_MakeEdge(gp_Lin(gp::Origin(), gp::DX()));
    const TopoDS_Shape shape2 = BRepBuilderAPI_MakeEdge(gp_Lin({ 0, 5, 5 }, gp::DX()));
    MAYO_QVERIFY_THROWS_EXCEPTION(IMeasureError, MeasureToolBRep::brepAngle(shape1, shape2));
}

// edge1 along +X, edge2 at 45° in the XY plane -> expected angle = pi/4
void TestMeasure::BRepAngle_QuasiLinearBSpline45degrees_test()
{
    const TopoDS_Edge edge1 = makeQuasiLinearBSplineEdge(gp::Origin(), gp_Pnt(10., 0., 0.));
    const TopoDS_Edge edge2 = makeQuasiLinearBSplineEdge(gp::Origin(), gp_Pnt(10., 10., 0.));
    const MeasureAngle angle = MeasureToolBRep::brepAngle(edge1, edge2);
    QCOMPARE(static_cast<double>(UnitSystem::radians(angle.value)), MathConst::pi / 4.);
}

void TestMeasure::BRepLength_PolygonEdge_test()
{
    TColgp_Array1OfPnt points(1, 5);
    points.ChangeValue(1) = gp::Origin();
    points.ChangeValue(2) = gp_Pnt{0, 10, 0};
    points.ChangeValue(3) = gp_Pnt{0, 10, 5};
    points.ChangeValue(4) = gp_Pnt{7, 10, 5};
    points.ChangeValue(5) = gp_Pnt{7, 12, 5};
    const TopoDS_Edge edge = makePolygonEdge(points);
    const MeasureLength len = MeasureToolBRep::brepLength(edge);
    QCOMPARE(UnitSystem::millimeters(len.value).value, 24.);
}

void TestMeasure::BRepArea_TriangulationFace_test()
{
    auto progress = &TaskProgress::null();
    IO::OccStlReader reader;
    const bool okRead = reader.readFile("tests/inputs/face_trsf_scale_almost_1.stl", progress);
    QVERIFY(okRead);

    auto app = makeOccHandle<Application>();
    auto doc = app->newDocument();
    const TDF_LabelSequence seqLabel = reader.transfer(doc, progress);
    QCOMPARE(seqLabel.Size(), 1);
    const TopoDS_Shape shape = doc->xcaf().shape(seqLabel.First());
    const MeasureArea area = MeasureToolBRep::brepArea(shape);
    QVERIFY(std::abs(double(UnitSystem::squareMillimeters(area.value)) - 597.6224) < 0.0001);
}

void TestMeasure::BRepBoundingBox_Sphere_test()
{
    const double sphereRadius = 50.;
    const TopoDS_Shape sphereShape = BRepPrimAPI_MakeSphere(sphereRadius);
    const MeasureBoundingBox bndBox = MeasureToolBRep::brepBoundingBox(sphereShape);
    QVERIFY(GeomUtils::equal(bndBox.cornerMin, gp_Pnt{-sphereRadius, -sphereRadius, -sphereRadius}));
    QVERIFY(GeomUtils::equal(bndBox.cornerMax, gp_Pnt{sphereRadius, sphereRadius, sphereRadius}));
    QCOMPARE(double(UnitSystem::millimeters(bndBox.xLength)), 2 * sphereRadius);
    QCOMPARE(double(UnitSystem::millimeters(bndBox.yLength)), 2 * sphereRadius);
    QCOMPARE(double(UnitSystem::millimeters(bndBox.zLength)), 2 * sphereRadius);
    QCOMPARE(double(UnitSystem::cubicMillimeters(bndBox.volume)), 8 * sphereRadius * sphereRadius * sphereRadius);
}

void TestMeasure::BRepBoundingBox_NullShape_test()
{
    const TopoDS_Shape nullShape;
    MAYO_QVERIFY_THROWS_EXCEPTION(IMeasureError, MeasureToolBRep::brepBoundingBox(nullShape));
}

void TestMeasure::BRepMassProperties_test()
{
    // 1. Analytical 10x20x30 mm box
    const TopoDS_Shape boxShape = BRepPrimAPI_MakeBox(gp_Pnt(0., 0., 0.), gp_Pnt(10., 20., 30.));
    const double rhoAl = BRepMassProperties::presetDensityGPerCm3(MaterialPreset::Aluminum6061);
    QVERIFY(std::abs(rhoAl - 2.70) < 1e-6);

    const MassPropertiesResult boxRes = BRepMassProperties::compute(boxShape, rhoAl);
    QVERIFY(boxRes.isValid);
    QVERIFY(boxRes.hasSolidVolume);
    QVERIFY(GeomUtils::equal(boxRes.bndMin, gp_Pnt(0., 0., 0.), 1e-4));
    QVERIFY(GeomUtils::equal(boxRes.bndMax, gp_Pnt(10., 20., 30.), 1e-4));
    QVERIFY(std::abs((boxRes.lengthX / Quantity_Millimeter) - 10.0) < 1e-3);
    QVERIFY(std::abs((boxRes.lengthY / Quantity_Millimeter) - 20.0) < 1e-3);
    QVERIFY(std::abs((boxRes.lengthZ / Quantity_Millimeter) - 30.0) < 1e-3);
    QVERIFY(std::abs((boxRes.volume / Quantity_CubicMillimeter) - 6000.0) < 1e-2);
    QVERIFY(std::abs((boxRes.surfaceArea / Quantity_SquareMillimeter) - 2200.0) < 1e-2);
    QVERIFY(GeomUtils::equal(boxRes.centroid, gp_Pnt(5., 10., 15.), 1e-3));

    const double expectedMassGramsAl = 6000.0 * 2.70 * 1e-3; // 16.20 g
    QVERIFY(std::abs((boxRes.mass / Quantity_Gram) - expectedMassGramsAl) < 1e-3);
    QVERIFY(std::abs((boxRes.mass / Quantity_Kilogram) - (expectedMassGramsAl * 1e-3)) < 1e-6);

    // Analytical centroidal inertia tensor for a cuboid: Ixx = m*(dy^2+dz^2)/12, etc.
    QVERIFY(std::abs(boxRes.ixx - (expectedMassGramsAl * (20. * 20. + 30. * 30.) / 12.0)) < 1e-2);
    QVERIFY(std::abs(boxRes.iyy - (expectedMassGramsAl * (10. * 10. + 30. * 30.) / 12.0)) < 1e-2);
    QVERIFY(std::abs(boxRes.izz - (expectedMassGramsAl * (10. * 10. + 20. * 20.) / 12.0)) < 1e-2);
    QVERIFY(std::abs(boxRes.ixy) < 1e-3 && std::abs(boxRes.ixz) < 1e-3 && std::abs(boxRes.iyz) < 1e-3);

    // 2. All 6 material presets + rescaleDensity
    struct PresetCase {
        MaterialPreset preset;
        double expectedDensity;
    };
    const PresetCase presetCases[] = {
        { MaterialPreset::Aluminum6061,      2.70 },
        { MaterialPreset::StainlessSteel304, 7.93 },
        { MaterialPreset::Steel45,           7.85 },
        { MaterialPreset::PLA,               1.24 },
        { MaterialPreset::PETG,              1.27 },
        { MaterialPreset::CarbonPlate,       1.60 }
    };
    for (const PresetCase& pc : presetCases) {
        const double rho = BRepMassProperties::presetDensityGPerCm3(pc.preset);
        QVERIFY(std::abs(rho - pc.expectedDensity) < 1e-6);
        const MassPropertiesResult rescaled = BRepMassProperties::rescaleDensity(boxRes, rho);
        const double expectedMassG = 6.0 * pc.expectedDensity;
        QVERIFY(std::abs((rescaled.mass / Quantity_Gram) - expectedMassG) < 1e-3);
        QVERIFY(std::abs(rescaled.ixx - (expectedMassG * (400. + 900.) / 12.0)) < 1e-2);
    }

    // 2b. Rescale from zero density using preserved unit inertia tensor
    const MassPropertiesResult zeroDensityRes = BRepMassProperties::compute(boxShape, 0.0);
    QVERIFY(zeroDensityRes.isValid && zeroDensityRes.hasSolidVolume);
    QCOMPARE(zeroDensityRes.mass / Quantity_Gram, 0.);
    QCOMPARE(zeroDensityRes.ixx, 0.);
    QCOMPARE(zeroDensityRes.iyy, 0.);
    QCOMPARE(zeroDensityRes.izz, 0.);

    const MassPropertiesResult rescaledFromZero = BRepMassProperties::rescaleDensity(zeroDensityRes, rhoAl);
    QVERIFY(std::abs((rescaledFromZero.mass / Quantity_Gram) - 16.20) < 1e-3);
    QVERIFY(std::abs(rescaledFromZero.ixx - 1755.0) < 1e-2);
    QVERIFY(std::abs(rescaledFromZero.iyy - 1350.0) < 1e-2);
    QVERIFY(std::abs(rescaledFromZero.izz - 675.0) < 1e-2);
    QVERIFY(std::abs(rescaledFromZero.ixy) < 1e-3 && std::abs(rescaledFromZero.ixz) < 1e-3 && std::abs(rescaledFromZero.iyz) < 1e-3);

    // 3. Open-shell / non-solid fallback
    const TopoDS_Face openFace = BRepBuilderAPI_MakeFace(gp_Pln(gp::XOY()), 0., 10., 0., 20.);
    const MassPropertiesResult openRes = BRepMassProperties::compute(openFace, rhoAl);
    QVERIFY(openRes.isValid);
    QVERIFY(!openRes.hasSolidVolume);
    QCOMPARE(openRes.volume / Quantity_CubicMillimeter, 0.);
    QCOMPARE(openRes.mass / Quantity_Kilogram, 0.);
    QVERIFY(std::abs((openRes.surfaceArea / Quantity_SquareMillimeter) - 200.0) < 1e-3);
    QCOMPARE(openRes.ixx, 0.);
    QCOMPARE(openRes.iyy, 0.);
    QCOMPARE(openRes.izz, 0.);

    // 4. Ancestor/descendant deduplication on test_eval_assembly.step
    auto app = makeOccHandle<Application>();
    IO::System ioSys;
    ioSys.addFactoryReader(std::make_unique<IO::OccFactoryReader>());
    IO::addPredefinedFormatProbes(&ioSys);
    DocumentPtr doc = app->newDocument();
    QVERIFY(ioSys.importInDocument().targetDocument(doc).withFilepath("tests/inputs/test_eval_assembly.step").execute());

    const TreeNodeId rootId = doc->firstEntityNodeId();
    const TreeNodeId childId = doc->modelTree().nodeChildFirst(rootId);
    QVERIFY(rootId != 0 && childId != 0);

    const TreeNodeId rootOnly[] = { rootId };
    const TreeNodeId rootPlusChild[] = { rootId, childId };
    const MassPropertiesResult resRootOnly = BRepMassProperties::computeForNodes(doc, rootOnly, rhoAl);
    const MassPropertiesResult resDedup = BRepMassProperties::computeForNodes(doc, rootPlusChild, rhoAl);
    QVERIFY(resRootOnly.isValid && resRootOnly.hasSolidVolume);
    QVERIFY(std::abs((resDedup.volume / Quantity_CubicMillimeter) - (resRootOnly.volume / Quantity_CubicMillimeter)) < 1e-3);
    QVERIFY(std::abs((resDedup.mass / Quantity_Gram) - (resRootOnly.mass / Quantity_Gram)) < 1e-3);
}

void TestMeasure::MeasureToolBRep_HolesAndDeltas_test()
{
    MeasureToolBRep tool;
    const auto modesCenter = tool.selectionModes(MeasureType::CircleCenter);
    const auto modesDiam = tool.selectionModes(MeasureType::CircleDiameter);
    const int faceMode = AIS_Shape::SelectionMode(TopAbs_FACE);
    const int edgeMode = AIS_Shape::SelectionMode(TopAbs_EDGE);
    QVERIFY(std::find(modesCenter.begin(), modesCenter.end(), faceMode) != modesCenter.end());
    QVERIFY(std::find(modesCenter.begin(), modesCenter.end(), edgeMode) != modesCenter.end());
    QVERIFY(std::find(modesDiam.begin(), modesDiam.end(), faceMode) != modesDiam.end());
    QVERIFY(std::find(modesDiam.begin(), modesDiam.end(), edgeMode) != modesDiam.end());

    auto app = makeOccHandle<Application>();
    IO::System ioSys;
    ioSys.addFactoryReader(std::make_unique<IO::OccFactoryReader>());
    IO::addPredefinedFormatProbes(&ioSys);
    DocumentPtr doc = app->newDocument();
    QVERIFY(ioSys.importInDocument().targetDocument(doc).withFilepath("tests/inputs/test_eval_assembly.step").execute());

    TopoDS_Face faceHole10;
    TopoDS_Face faceHole16;
    traverseTree(doc->modelTree(), [&](TreeNodeId nodeId) {
        if (!doc->modelTree().nodeIsLeaf(nodeId))
            return;

        const TopoDS_Shape worldShape = BRepMassProperties::worldShapeForNode(doc, nodeId);
        BRepUtils::forEachSubFace(worldShape, [&](const TopoDS_Face& face) {
            if (!BRepUtils::isGeometric(face))
                return;
            const BRepAdaptor_Surface surf(face);
            if (surf.GetType() != GeomAbs_Cylinder)
                return;
            const double radius = surf.Cylinder().Radius();
            if (std::abs(radius - 5.0) < 1e-3 && faceHole10.IsNull())
                faceHole10 = face;
            else if (std::abs(radius - 8.0) < 1e-3 && faceHole16.IsNull())
                faceHole16 = face;
        });
    });
    QVERIFY(!faceHole10.IsNull());
    QVERIFY(!faceHole16.IsNull());

    const MeasureCircle circ10 = MeasureToolBRep::brepCircle(faceHole10);
    QVERIFY(!circ10.isArc);
    QVERIFY(std::abs(circ10.value.Radius() - 5.0) < 1e-3);
    QVERIFY(std::abs(circ10.pntAnchor.Distance(circ10.value.Location()) - 5.0) < 1e-3);

    const MeasureCircle circ16 = MeasureToolBRep::brepCircle(faceHole16);
    QVERIFY(!circ16.isArc);
    QVERIFY(std::abs(circ16.value.Radius() - 8.0) < 1e-3);

    const MeasureDistance holeDist = MeasureToolBRep::brepCenterDistance(faceHole10, faceHole16);
    QVERIFY(std::abs((holeDist.value / Quantity_Millimeter) - 65.0) < 1e-3);
    QVERIFY(std::abs((holeDist.deltaX / Quantity_Millimeter) - (holeDist.pnt2.X() - holeDist.pnt1.X())) < 1e-6);
    QVERIFY(std::abs((holeDist.deltaY / Quantity_Millimeter) - (holeDist.pnt2.Y() - holeDist.pnt1.Y())) < 1e-6);
    QVERIFY(std::abs((holeDist.deltaZ / Quantity_Millimeter) - (holeDist.pnt2.Z() - holeDist.pnt1.Z())) < 1e-6);
    QVERIFY(std::abs(std::abs(holeDist.deltaX / Quantity_Millimeter) - 60.0) < 1e-3);
    QVERIFY(std::abs(std::abs(holeDist.deltaY / Quantity_Millimeter) - 20.0) < 1e-3);
    QVERIFY(std::abs(std::abs(holeDist.deltaZ / Quantity_Millimeter) - 15.0) < 1e-3);
    QVERIFY(holeDist.hole1Diameter.has_value() && holeDist.hole2Diameter.has_value());
    QVERIFY(std::abs((*holeDist.hole1Diameter / Quantity_Millimeter) - 10.0) < 1e-3);
    QVERIFY(std::abs((*holeDist.hole2Diameter / Quantity_Millimeter) - 16.0) < 1e-3);

    // Formatting and sumAdd checks
    MeasureDisplayConfig cfg;
    MeasureDisplayDistance dispDist(holeDist);
    dispDist.update(cfg);
    const QString distText = to_QString(dispDist.text());
    QVERIFY(distText.contains(QStringLiteral("65mm")));
    QVERIFY(distText.contains(QStringLiteral("ΔX:")));
    QVERIFY(distText.contains(QStringLiteral("ΔY:")));
    QVERIFY(distText.contains(QStringLiteral("ΔZ:")));
    QVERIFY(distText.contains(QStringLiteral("Hole1: Φ10mm (R5mm)")));
    QVERIFY(distText.contains(QStringLiteral("Hole2: Φ16mm (R8mm)")));

    auto sumDist = BaseMeasureDisplay::createEmptySum(MeasureType::CenterDistance);
    QVERIFY(sumDist && sumDist->isSumSupported());
    sumDist->sumAdd(dispDist);
    sumDist->sumAdd(dispDist);
    sumDist->update(cfg);
    const QString sumText = to_QString(sumDist->text());
    QVERIFY(sumText.contains(QStringLiteral("Sum: 130mm")));
    QVERIFY(sumText.contains(QStringLiteral("ΔX:")));
    QVERIFY(!sumText.contains(QStringLiteral("Hole1:")));

    MeasureDisplayCircleDiameter dispDiam(circ10);
    dispDiam.update(cfg);
    const QString diamText = to_QString(dispDiam.text());
    QVERIFY(diamText.contains(QStringLiteral("Φ10mm")));
    QVERIFY(diamText.contains(QStringLiteral("R5mm")));
}

void TestMeasure::InterferenceDetector_test()
{
    auto app = makeOccHandle<Application>();
    IO::System ioSys;
    ioSys.addFactoryReader(std::make_unique<IO::OccFactoryReader>());
    IO::addPredefinedFormatProbes(&ioSys);
    DocumentPtr doc = app->newDocument();
    QVERIFY(ioSys.importInDocument().targetDocument(doc).withFilepath("tests/inputs/test_eval_assembly.step").execute());

    const TreeNodeId rootIds[] = { doc->firstEntityNodeId() };
    const std::vector<InterferencePartInput> parts = InterferenceDetector::collectPartsForNodes(doc, rootIds);
    QCOMPARE(parts.size(), size_t(4));

    const std::vector<InterferenceResult> results = InterferenceDetector::detect(parts);
    QCOMPARE(results.size(), size_t(1));

    const InterferenceResult& hit = results.front();
    const QString nameA = QString::fromStdString(hit.nameA);
    const QString nameB = QString::fromStdString(hit.nameB);
    const bool expectedPair =
        (nameA == QStringLiteral("Plate_Hole10_Overlap") && nameB == QStringLiteral("Block_Hole16_Overlap"))
        || (nameB == QStringLiteral("Plate_Hole10_Overlap") && nameA == QStringLiteral("Block_Hole16_Overlap"));
    QVERIFY2(expectedPair, qPrintable(QString("Unexpected pair: %1 vs %2").arg(nameA, nameB)));
    QVERIFY(std::abs(hit.volumeMm3 - 3000.0) < 1e-1);
    QVERIFY(!hit.intersectionShape.IsNull());
    QVERIFY(!hit.bndBox.IsVoid());
}

void TestMeasure::InterferenceDetector_parallel_test()
{
    // Build 6 solid boxes yielding 7 broad-phase candidate pairs (6 volumetric clashes + 1 tangent zero-overlap pair)
    // All 6 overlap volumes are strictly distinct to validate deterministic descending-volume sorting across threads:
    //   (1,2): 10*20*20 = 4000 mm^3
    //   (2,3): 15*10*20 = 3000 mm^3
    //   (1,3):  5*10*20 = 1000 mm^3
    //   (3,4):  9*10*10 =  900 mm^3
    //   (2,4):  9* 2*10 =  180 mm^3
    //   (1,4):  2* 2*10 =   40 mm^3
    //   (5,6): face-touching at X=110 -> 0 mm^3 (must be excluded)
    std::vector<InterferencePartInput> parts;
    parts.push_back({ 1, "BoxA", BRepPrimAPI_MakeBox(gp_Pnt(0., 0., 0.),     gp_Pnt(20., 20., 20.)).Shape() });
    parts.push_back({ 2, "BoxB", BRepPrimAPI_MakeBox(gp_Pnt(10., 0., 0.),    gp_Pnt(30., 20., 20.)).Shape() });
    parts.push_back({ 3, "BoxC", BRepPrimAPI_MakeBox(gp_Pnt(15., 10., 0.),   gp_Pnt(35., 30., 20.)).Shape() });
    parts.push_back({ 4, "BoxD", BRepPrimAPI_MakeBox(gp_Pnt(18., 18., 0.),   gp_Pnt(27., 28., 10.)).Shape() });
    parts.push_back({ 5, "BoxE", BRepPrimAPI_MakeBox(gp_Pnt(100., 0., 0.),   gp_Pnt(110., 10., 10.)).Shape() });
    parts.push_back({ 6, "BoxF", BRepPrimAPI_MakeBox(gp_Pnt(110., 0., 0.),   gp_Pnt(120., 10., 10.)).Shape() });

    TaskManager taskMgr;
    std::vector<InterferenceResult> res1;
    const TaskId runTaskId = taskMgr.newTask([&](TaskProgress* taskProg) {
        res1 = InterferenceDetector::detect(parts, 1e-4, taskProg);
    });
    taskMgr.exec(runTaskId, TaskAutoDestroy::Off);
    const std::vector<InterferenceResult> res2 = InterferenceDetector::detect(parts, 1e-4, nullptr);
    QCOMPARE(taskMgr.progress(runTaskId), 100.0);
    QCOMPARE(res1.size(), size_t(6));
    QCOMPARE(res2.size(), size_t(6));

    struct ExpectedClash {
        TreeNodeId idA;
        TreeNodeId idB;
        double volumeMm3;
    };
    const ExpectedClash expected[] = {
        { 1, 2, 4000.0 },
        { 2, 3, 3000.0 },
        { 1, 3, 1000.0 },
        { 3, 4,  900.0 },
        { 2, 4,  180.0 },
        { 1, 4,   40.0 }
    };

    for (size_t i = 0; i < 6; ++i) {
        QCOMPARE(res1[i].nodeIdA, expected[i].idA);
        QCOMPARE(res1[i].nodeIdB, expected[i].idB);
        QVERIFY(std::abs(res1[i].volumeMm3 - expected[i].volumeMm3) < 1e-1);
        QVERIFY(!res1[i].intersectionShape.IsNull());
        QVERIFY(!res1[i].bndBox.IsVoid());

        // Determinism check across repeated parallel runs
        QCOMPARE(res2[i].nodeIdA, res1[i].nodeIdA);
        QCOMPARE(res2[i].nodeIdB, res1[i].nodeIdB);
        QVERIFY(std::abs(res2[i].volumeMm3 - res1[i].volumeMm3) < 1e-4);

        if (i > 0)
            QVERIFY(res1[i - 1].volumeMm3 > res1[i].volumeMm3);
    }

    // Verify TaskProgress abort stops detection cleanly
    std::vector<InterferenceResult> abortedResults;
    const TaskId abortTaskId = taskMgr.newTask([&](TaskProgress* taskProg) {
        abortedResults = InterferenceDetector::detect(parts, 1e-4, taskProg);
    });
    taskMgr.requestAbort(abortTaskId);
    taskMgr.exec(abortTaskId, TaskAutoDestroy::Off);
    QVERIFY(abortedResults.empty());
}

void TestMeasure::GeometryDiff_test()
{
    // 1. Null shape guard
    const TopoDS_Shape baseBox = BRepPrimAPI_MakeBox(gp_Pnt(0., 0., 0.), gp_Pnt(20., 10., 10.)).Shape();
    const GeometryDiffResult invalidRes = GeometryDiff::compare(TopoDS_Shape{}, baseBox);
    QVERIFY(!invalidRes.isValid);

    // 2. Identical solids -> isIdentical == true, zero added/removed
    const TopoDS_Shape sameBox = BRepPrimAPI_MakeBox(gp_Pnt(0., 0., 0.), gp_Pnt(20., 10., 10.)).Shape();
    const GeometryDiffResult identicalRes = GeometryDiff::compare(baseBox, sameBox);
    QVERIFY(identicalRes.isValid);
    QVERIFY(identicalRes.isIdentical);
    QVERIFY(std::abs(identicalRes.baseVolumeMm3 - 2000.0) < 1e-2);
    QVERIFY(std::abs(identicalRes.targetVolumeMm3 - 2000.0) < 1e-2);
    QVERIFY(identicalRes.addedVolumeMm3 < 1e-4);
    QVERIFY(identicalRes.removedVolumeMm3 < 1e-4);
    QVERIFY(std::abs(identicalRes.unchangedVolumeMm3 - 2000.0) < 1e-2);
    QVERIFY(std::abs(identicalRes.netDeltaVolumeMm3) < 1e-2);
    QVERIFY(identicalRes.centroidShiftMm < 1e-4);
    QVERIFY(identicalRes.addedShape.IsNull());
    QVERIFY(identicalRes.removedShape.IsNull());
    QVERIFY(!identicalRes.unchangedShape.IsNull());

    // 3. Shifted & extended box:
    //    base   = [0, 20] x [0, 10] x [0, 10]  -> vol 2000 mm^3, centroid (10, 5, 5)
    //    target = [5, 35] x [0, 10] x [0, 10]  -> vol 3000 mm^3, centroid (20, 5, 5)
    //    unchanged = [5, 20]  -> 1500 mm^3
    //    removed   = [0, 5]   ->  500 mm^3
    //    added     = [20, 35] -> 1500 mm^3
    //    netDelta  = +1000 mm^3, centroidShift = 10.0 mm
    const TopoDS_Shape modBox = BRepPrimAPI_MakeBox(gp_Pnt(5., 0., 0.), gp_Pnt(35., 10., 10.)).Shape();
    TaskManager taskMgr;
    GeometryDiffResult modRes;
    const TaskId diffTaskId = taskMgr.newTask([&](TaskProgress* taskProg) {
        modRes = GeometryDiff::compare(baseBox, modBox, 1e-4, taskProg);
    });
    taskMgr.exec(diffTaskId, TaskAutoDestroy::Off);
    QCOMPARE(taskMgr.progress(diffTaskId), 100.0);
    QVERIFY(modRes.isValid);
    QVERIFY(!modRes.isIdentical);
    QVERIFY(std::abs(modRes.baseVolumeMm3 - 2000.0) < 1e-2);
    QVERIFY(std::abs(modRes.targetVolumeMm3 - 3000.0) < 1e-2);
    QVERIFY(std::abs(modRes.addedVolumeMm3 - 1500.0) < 1e-2);
    QVERIFY(std::abs(modRes.removedVolumeMm3 - 500.0) < 1e-2);
    QVERIFY(std::abs(modRes.unchangedVolumeMm3 - 1500.0) < 1e-2);
    QVERIFY(std::abs(modRes.netDeltaVolumeMm3 - 1000.0) < 1e-2);
    QVERIFY(std::abs(modRes.centroidShiftMm - 10.0) < 1e-3);
    QVERIFY(GeomUtils::equal(modRes.baseCentroid, gp_Pnt(10., 5., 5.), 1e-3));
    QVERIFY(GeomUtils::equal(modRes.targetCentroid, gp_Pnt(20., 5., 5.), 1e-3));
    QVERIFY(!modRes.addedShape.IsNull());
    QVERIFY(!modRes.removedShape.IsNull());
    QVERIFY(!modRes.unchangedShape.IsNull());
}

void TestMeasure::BomExporter_test()
{
    auto app = makeOccHandle<Application>();
    IO::System ioSys;
    ioSys.addFactoryReader(std::make_unique<IO::OccFactoryReader>());
    IO::addPredefinedFormatProbes(&ioSys);
    DocumentPtr doc = app->newDocument();
    QVERIFY(ioSys.importInDocument().targetDocument(doc).withFilepath("tests/inputs/test_eval_assembly.step").execute());

    const double densityAl = 2.70;
    const BomTable bom = BomExporter::build(doc, densityAl);
    QCOMPARE(bom.totalUniqueParts, 4);
    QCOMPARE(bom.totalInstances, 4);
    QCOMPARE(bom.entries.size(), size_t(4));
    QVERIFY(std::abs(bom.densityGPerCm3 - densityAl) < 1e-6);
    QVERIFY(bom.totalVolumeCm3 > 0.0);
    QVERIFY(std::abs(bom.totalMassG - bom.totalVolumeCm3 * densityAl) < 1e-3);

    const std::vector<std::string> expectedPartNames = {
        "Block_Hole16_Overlap",
        "Plate_Hole10_Overlap",
        "Separated_ObliqueWedge",
        "TouchBlock_ZeroOverlap"
    };
    for (size_t i = 0; i < expectedPartNames.size(); ++i) {
        const BomEntry& e = bom.entries[i];
        QCOMPARE(QString::fromStdString(e.partName), QString::fromStdString(expectedPartNames[i]));
        QCOMPARE(e.quantity, 1);
        QVERIFY(e.hasSolidVolume);
        QVERIFY(e.lengthXmm > 0.0);
        QVERIFY(e.lengthYmm > 0.0);
        QVERIFY(e.lengthZmm > 0.0);
        QVERIFY(e.unitVolumeCm3 > 0.0);
        QVERIFY(std::abs(e.unitMassG - e.unitVolumeCm3 * densityAl) < 1e-4);
        QVERIFY(std::abs(e.totalMassG - e.unitMassG * e.quantity) < 1e-4);
        QCOMPARE(e.nodeIds.size(), size_t(1));
    }

    // Filtered BOM for a single part
    const BomTable singleBom = BomExporter::build(doc, densityAl, bom.entries.front().nodeIds);
    QCOMPARE(singleBom.totalUniqueParts, 1);
    QCOMPARE(singleBom.totalInstances, 1);
    QCOMPARE(QString::fromStdString(singleBom.entries.front().partName),
             QString::fromStdString(bom.entries.front().partName));

    // Rescale density to 45 Steel (7.85 g/cm^3)
    const double densitySteel = 7.85;
    const BomTable bomSteel = BomExporter::rescaleDensity(bom, densitySteel);
    QVERIFY(std::abs(bomSteel.densityGPerCm3 - densitySteel) < 1e-6);
    QCOMPARE(bomSteel.entries.size(), bom.entries.size());
    QVERIFY(std::abs(bomSteel.totalMassG - bom.totalVolumeCm3 * densitySteel) < 1e-3);
    for (size_t i = 0; i < bomSteel.entries.size(); ++i) {
        const double expectedUnitMass = bom.entries[i].unitVolumeCm3 * densitySteel;
        QVERIFY(std::abs(bomSteel.entries[i].unitMassG - expectedUnitMass) < 1e-4);
        QVERIFY(std::abs(bomSteel.entries[i].totalMassG - expectedUnitMass * bomSteel.entries[i].quantity) < 1e-4);
    }

    // CSV output with UTF-8 BOM
    const std::string csvWithBom = BomExporter::toCsvUtf8(bom, true);
    QVERIFY(csvWithBom.size() > 3);
    QCOMPARE(static_cast<unsigned char>(csvWithBom[0]), static_cast<unsigned char>(0xEF));
    QCOMPARE(static_cast<unsigned char>(csvWithBom[1]), static_cast<unsigned char>(0xBB));
    QCOMPARE(static_cast<unsigned char>(csvWithBom[2]), static_cast<unsigned char>(0xBF));
    QVERIFY(csvWithBom.find("Item,Part Name,Qty,") != std::string::npos);
    QVERIFY(csvWithBom.find("TOTAL,4 unique part(s),4,") != std::string::npos);
    for (const std::string& name : expectedPartNames)
        QVERIFY(csvWithBom.find(name) != std::string::npos);

    const std::string csvNoBom = BomExporter::toCsvUtf8(bom, false);
    QVERIFY(csvNoBom.rfind("Item,Part Name,Qty,", 0) == 0);

    // Markdown pipe table output
    const std::string md = BomExporter::toMarkdown(bom);
    QVERIFY(md.rfind("| # | Part Name | Qty |", 0) == 0);
    QVERIFY(md.find("| ---: | :--- | ---: |") != std::string::npos);
    QVERIFY(md.find("| **Total** |") != std::string::npos);
    for (const std::string& name : expectedPartNames)
        QVERIFY(md.find(name) != std::string::npos);

    const QStringList mdLines = QString::fromUtf8(md.c_str()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QCOMPARE(mdLines.size(), 7); // header + separator + 4 entries + total
    for (const QString& line : mdLines) {
        QVERIFY(line.startsWith(QLatin1Char('|')));
        QVERIFY(line.endsWith(QLatin1Char('|')));
    }
}

void TestMeasure::PrintDfmAnalyzer_test()
{
    const PrinterBuildVolume a1Mini = PrintDfmAnalyzer::presetBuildVolume(PrinterBuildPreset::BambuA1Mini);
    QCOMPARE(a1Mini.sizeXmm, 180.0);
    QCOMPARE(a1Mini.sizeYmm, 180.0);
    QCOMPARE(a1Mini.sizeZmm, 180.0);

    // 1. Plain box resting on Z=0 bed must report zero overhang (bottom bed-contacting face excluded)
    const TopoDS_Shape plainBox = BRepPrimAPI_MakeBox(gp_Pnt(0., 0., 0.), gp_Pnt(20., 20., 20.)).Shape();
    const PrintDfmResult plainRes = PrintDfmAnalyzer::analyze(plainBox, 45.0, a1Mini);
    QVERIFY(plainRes.isValid);
    QVERIFY(plainRes.fitsBuildVolume);
    QCOMPARE(plainRes.overhangTriangleCount, 0);
    QCOMPARE(plainRes.overhangAreaMm2, 0.0);
    QVERIFY(plainRes.overhangMeshShape.IsNull());

    // 2. Inverted-T stepped overhang solid:
    //    stem = [-10, 10] x [-10, 10] x [0, 20]   (bottom bed face at Z=0 has area 400 mm^2 -> NOT overhang)
    //    cap  = [-30, 30] x [-10, 10] x [20, 30]  (left & right shelves at Z=20 have area 2 * 20*20 = 800 mm^2 -> overhang)
    //    overall size: 60 x 20 x 30 mm
    const TopoDS_Shape stem = BRepPrimAPI_MakeBox(gp_Pnt(-10., -10., 0.), gp_Pnt(10., 10., 20.)).Shape();
    const TopoDS_Shape cap = BRepPrimAPI_MakeBox(gp_Pnt(-30., -10., 20.), gp_Pnt(30., 10., 30.)).Shape();
    BRepAlgoAPI_Fuse fuseOp(stem, cap);
    fuseOp.Build();
    QVERIFY(fuseOp.IsDone());
    const TopoDS_Shape invertedT = fuseOp.Shape();
    QVERIFY(!invertedT.IsNull());

    const PrintDfmResult resFits = PrintDfmAnalyzer::analyze(invertedT, 45.0, a1Mini);
    QVERIFY(resFits.isValid);
    QVERIFY(std::abs(resFits.lengthXmm - 60.0) < 1e-2);
    QVERIFY(std::abs(resFits.lengthYmm - 20.0) < 1e-2);
    QVERIFY(std::abs(resFits.lengthZmm - 30.0) < 1e-2);
    QVERIFY(resFits.fitsBuildVolume);
    QVERIFY(!resFits.exceedsX && !resFits.exceedsY && !resFits.exceedsZ);
    QVERIFY(resFits.overhangTriangleCount > 0);
    // Exact overhang shelf area is 800 mm^2 (confirms Z=0 bed face of 400 mm^2 was NOT flagged)
    QVERIFY(resFits.overhangAreaMm2 > 0.0);
    QVERIFY(std::abs(resFits.overhangAreaMm2 - 800.0) < 1.0);
    QVERIFY(resFits.overhangPercent > 0.0 && resFits.overhangPercent < 100.0);
    QVERIFY(!resFits.overhangMeshShape.IsNull());

    // 3. Exceeding build volume check (size 60x20x30 vs build box 50x25x25 -> exceeds X and Z, fits Y)
    const PrinterBuildVolume smallBed{ 50.0, 25.0, 25.0 };
    const PrintDfmResult resExceeds = PrintDfmAnalyzer::analyze(invertedT, 45.0, smallBed);
    QVERIFY(resExceeds.isValid);
    QVERIFY(!resExceeds.fitsBuildVolume);
    QVERIFY(resExceeds.exceedsX);
    QVERIFY(!resExceeds.exceedsY);
    QVERIFY(resExceeds.exceedsZ);

    // 4. Build volume wireframe must produce exactly 12 edges with matching dimensions
    const TopoDS_Shape wireframe = PrintDfmAnalyzer::createBuildVolumeWireframe(gp_Pnt(0., 0., 0.), a1Mini);
    QVERIFY(!wireframe.IsNull());
    int edgeCount = 0;
    for (TopExp_Explorer exp(wireframe, TopAbs_EDGE); exp.More(); exp.Next())
        ++edgeCount;
    QCOMPARE(edgeCount, 12);

    Bnd_Box wireBox;
    BRepBndLib::AddOptimal(wireframe, wireBox);
    double xmin = 0., ymin = 0., zmin = 0., xmax = 0., ymax = 0., zmax = 0.;
    wireBox.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    QVERIFY(std::abs((xmax - xmin) - 180.0) < 1e-3);
    QVERIFY(std::abs((ymax - ymin) - 180.0) < 1e-3);
    QVERIFY(std::abs((zmax - zmin) - 180.0) < 1e-3);
}

} // namespace Mayo
