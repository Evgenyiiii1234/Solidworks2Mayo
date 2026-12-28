/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "test_graphics.h"

#include "../src/base/application.h"
#include "../src/base/brep_utils.h"
#include "../src/base/document.h"
#include "../src/base/math_const.h"
#include "../src/base/mesh_utils.h"
#include "../src/graphics/graphics_scene.h"
#include "../src/graphics/graphics_shape_object_driver.h"
#include "../src/gui/normal_to_utils.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Tool.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_BezierSurface.hxx>
#include <Graphic3d_Camera.hxx>
#include <Poly_Triangulation.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Ax2.hxx>
#include <gp_Lin.hxx>
#include <gp_Trsf.hxx>

#include <QtTest/QtTest>

#include <cmath>
#include <vector>

Q_DECLARE_METATYPE(V3d_TypeOfOrientation)

namespace Mayo {

void TestGraphics::Regression_bugGitHub255_test()
{
    // SEE
    //   https://github.com/fougue/mayo/issues/255
    //   https://github.com/fougue/mayo/issues/376

    // OpenCascade by default triangulates the shapes to be displayed, even though they already have
    // precomputed triangulations
    // This test checks that displaying a shape with Mayo graphics doesn't affect the triangulation

    auto app = makeOccHandle<Application>();
    auto doc = app->newDocument();

    const TDF_Label shapeLabel = doc->newEntityShapeLabel();
    doc->xcaf().setShape(shapeLabel, BRepPrimAPI_MakeBox(25, 25, 25));
    doc->addEntityTreeNode(shapeLabel);
    QCOMPARE(doc->entityCount(), 1);
    QVERIFY(XCaf::isShape(shapeLabel));

    auto graphicsShapeDriver = makeOccHandle<GraphicsShapeObjectDriver>();
    auto graphicsShape = graphicsShapeDriver->createObject(doc->firstEntityNodeLabel());
    QVERIFY(!graphicsShape.IsNull());
    QCOMPARE(graphicsShape->GetOwner(), graphicsShapeDriver);

    GraphicsScene graphicsScene;
    graphicsScene.addObject(graphicsShape);

    BRepUtils::forEachSubFace(XCaf::shape(shapeLabel), [&](const TopoDS_Face& face) {
        TopLoc_Location loc;
        auto mesh = BRep_Tool::Triangulation(face, loc);
        QVERIFY(mesh.IsNull() || MeshUtils::triangles(mesh).IsEmpty());
    });
}

void TestGraphics::NormalToUtils_test()
{
    // 1. Planar faces (FORWARD and REVERSED)
    {
        const TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(0., 0., 0.), gp_Pnt(20., 30., 40.)).Shape();
        std::vector<gp_Dir> faceNormals;
        BRepUtils::forEachSubFace(box, [&](const TopoDS_Face& face) {
            const std::optional<gp_Dir> normal = NormalToUtils::computeFaceNormal(face);
            QVERIFY(normal.has_value());
            faceNormals.push_back(*normal);
        });
        QCOMPARE(faceNormals.size(), size_t{6});

        // Verify all 6 box normals (+X,-X,+Y,-Y,+Z,-Z) are present
        const gp_Dir expectedDirs[6] = {
            gp_Dir(1., 0., 0.), gp_Dir(-1., 0., 0.),
            gp_Dir(0., 1., 0.), gp_Dir(0., -1., 0.),
            gp_Dir(0., 0., 1.), gp_Dir(0., 0., -1.)
        };
        for (const gp_Dir& expDir : expectedDirs) {
            const bool found = std::any_of(
                faceNormals.cbegin(), faceNormals.cend(),
                [&](const gp_Dir& n) { return n.IsEqual(expDir, 1e-6); }
            );
            QVERIFY(found);
        }

        // Reversed face flips normal by 180 degrees
        TopExp_Explorer expl(box, TopAbs_FACE);
        const TopoDS_Face firstFace = TopoDS::Face(expl.Current());
        const TopoDS_Face revFace = TopoDS::Face(firstFace.Reversed());
        const auto n1 = NormalToUtils::computeFaceNormal(firstFace);
        const auto n2 = NormalToUtils::computeFaceNormal(revFace);
        QVERIFY(n1.has_value() && n2.has_value());
        QVERIFY(n1->IsOpposite(*n2, 1e-6));
    }

    // 2. Cylindrical, spherical, BSpline, and degenerate pole faces
    {
        const TopoDS_Shape cyl = BRepPrimAPI_MakeCylinder(10., 40.).Shape();
        int cylFaceCount = 0;
        BRepUtils::forEachSubFace(cyl, [&](const TopoDS_Face& face) {
            const BRepAdaptor_Surface surf(face);
            if (surf.GetType() == GeomAbs_Cylinder) {
                ++cylFaceCount;
                const auto normal = NormalToUtils::computeFaceNormal(face);
                QVERIFY(normal.has_value());
                // Radial normal on Z-aligned cylinder is orthogonal to Z
                QVERIFY(std::abs(normal->Z()) < 1e-6);
            }
        });
        QCOMPARE(cylFaceCount, 1);

        const TopoDS_Shape sphere = BRepPrimAPI_MakeSphere(15.).Shape();
        int sphereFaceCount = 0;
        BRepUtils::forEachSubFace(sphere, [&](const TopoDS_Face& face) {
            ++sphereFaceCount;
            const auto normal = NormalToUtils::computeFaceNormal(face);
            QVERIFY(normal.has_value());
            QVERIFY(std::isfinite(normal->X()) && std::isfinite(normal->Y()) && std::isfinite(normal->Z()));
        });
        QVERIFY(sphereFaceCount >= 1);

        // Cone with apex (radius2 = 0) tests pole/apex robustness
        const TopoDS_Shape cone = BRepPrimAPI_MakeCone(10., 0., 25.).Shape();
        BRepUtils::forEachSubFace(cone, [&](const TopoDS_Face& face) {
            const auto normal = NormalToUtils::computeFaceNormal(face);
            QVERIFY(normal.has_value());
        });

        // BSpline curved surface (2x2 -> converted or degree-2 Bezier/BSpline)
        TColgp_Array2OfPnt poles(1, 3, 1, 3);
        for (int i = 1; i <= 3; ++i) {
            for (int j = 1; j <= 3; ++j) {
                const double x = (i - 1) * 10.;
                const double y = (j - 1) * 10.;
                const double z = (i == 2 && j == 2) ? 6. : 0.;
                poles.SetValue(i, j, gp_Pnt(x, y, z));
            }
        }
        auto bezierSurf = makeOccHandle<Geom_BezierSurface>(poles);
        const TopoDS_Face bsplineFace = BRepBuilderAPI_MakeFace(bezierSurf, Precision::Confusion()).Face();
        const auto bsNormal = NormalToUtils::computeFaceNormal(bsplineFace);
        QVERIFY(bsNormal.has_value());
        QVERIFY(bsNormal->Z() > 0.9);
    }

    // 3. Triangulation-only face fallback
    {
        auto tri = makeOccHandle<Poly_Triangulation>(3, 1, false);
        MeshUtils::setNode(tri, 1, gp_Pnt(0., 0., 0.));
        MeshUtils::setNode(tri, 2, gp_Pnt(10., 0., 0.));
        MeshUtils::setNode(tri, 3, gp_Pnt(0., 10., 0.));
        MeshUtils::setTriangle(tri, 1, Poly_Triangle(1, 2, 3));
        const TopoDS_Face meshFace = BRepUtils::makeFace(tri);
        QVERIFY(!BRepUtils::isGeometric(meshFace));

        const auto nForward = NormalToUtils::computeFaceNormal(meshFace);
        QVERIFY(nForward.has_value());
        QVERIFY(nForward->IsEqual(gp_Dir(0., 0., 1.), 1e-6));

        const auto nReversed = NormalToUtils::computeFaceNormal(TopoDS::Face(meshFace.Reversed()));
        QVERIFY(nReversed.has_value());
        QVERIFY(nReversed->IsEqual(gp_Dir(0., 0., -1.), 1e-6));
    }

    // 4. Negative/mirrored and scaled gp_Trsf safety (must not throw OCCT exceptions)
    {
        const TopoDS_Face topFace = BRepBuilderAPI_MakeFace(gp_Pln(gp_Pnt(0., 0., 10.), gp::DZ()), 0., 20., 0., 20.).Face();

        gp_Trsf trsfMirrorZ;
        trsfMirrorZ.SetMirror(gp_Ax2(gp::Origin(), gp::DZ()));
        QVERIFY(trsfMirrorZ.IsNegative());
        const auto nMirror = NormalToUtils::computeFaceNormal(topFace, trsfMirrorZ);
        QVERIFY(nMirror.has_value());
        QVERIFY(nMirror->IsEqual(gp_Dir(0., 0., -1.), 1e-6));

        gp_Trsf trsfNegScale;
        trsfNegScale.SetScale(gp::Origin(), -2.5);
        QVERIFY(trsfNegScale.IsNegative());
        const auto nNegScale = NormalToUtils::computeFaceNormal(topFace, trsfNegScale);
        QVERIFY(nNegScale.has_value());
        QVERIFY(nNegScale->IsEqual(gp_Dir(0., 0., -1.), 1e-6));

        const Bnd_Box bndNegScale = NormalToUtils::computeFaceBoundingBox(topFace, trsfNegScale);
        QVERIFY(!bndNegScale.IsVoid());
        double xmin = 0., ymin = 0., zmin = 0., xmax = 0., ymax = 0., zmax = 0.;
        bndNegScale.Get(xmin, ymin, zmin, xmax, ymax, zmax);
        QVERIFY(std::abs(xmin - (-50.)) < 1e-4 && std::abs(xmax - 0.) < 1e-4);
        QVERIFY(std::abs(zmin - (-25.)) < 1e-4 && std::abs(zmax - (-25.)) < 1e-4);

        gp_Trsf trsfPosScale;
        trsfPosScale.SetScale(gp::Origin(), 3.0);
        const auto nPosScale = NormalToUtils::computeFaceNormal(topFace, trsfPosScale);
        QVERIFY(nPosScale.has_value());
        QVERIFY(nPosScale->IsEqual(gp_Dir(0., 0., 1.), 1e-6));
    }

    // 5. computeProjectedUp & findClosestUpDirection
    {
        const auto projUp = NormalToUtils::computeProjectedUp(gp_Dir(1., 0., 0.), gp_Dir(0.5, 0.2, 0.8));
        QVERIFY(projUp.has_value());
        QVERIFY(std::abs(projUp->Dot(gp_Dir(1., 0., 0.))) < 1e-9);
        QVERIFY(projUp->Z() > 0.9);

        const auto degenUp = NormalToUtils::computeProjectedUp(gp_Dir(0., 0., 1.), gp_Dir(0., 0., 1.));
        QVERIFY(!degenUp.has_value());

        auto camera = makeOccHandle<Graphic3d_Camera>();
        camera->SetEye(gp_Pnt(0., 0., 100.));
        camera->SetCenter(gp_Pnt(0., 0., 0.));
        camera->SetUp(gp_Dir(0., 1., 0.));
        const gp_Dir snappedRight = NormalToUtils::findClosestUpDirection(camera, gp_Dir(0.95, 0.2, 0.1));
        QVERIFY(snappedRight.IsEqual(gp_Dir(1., 0., 0.), 1e-6));

        const gp_Dir snappedDown = NormalToUtils::findClosestUpDirection(camera, gp_Dir(-0.1, -0.99, 0.));
        QVERIFY(snappedDown.IsEqual(gp_Dir(0., -1., 0.), 1e-6));
    }

    // 6. pickFaceAlongRay across [-inf, +inf] and 0-hit miss
    {
        const TopoDS_Shape box = BRepPrimAPI_MakeBox(20., 20., 20.).Shape();
        gp_Trsf trsf;
        trsf.SetTranslation(gp_Vec(100., 0., 0.));

        // Ray starting in front of box
        const gp_Lin rayFront(gp_Pnt(110., 10., -50.), gp_Dir(0., 0., 1.));
        const auto hitFront = NormalToUtils::pickFaceAlongRay(box, trsf, rayFront);
        QVERIFY(hitFront.has_value());
        const auto normalFront = NormalToUtils::computeFaceNormal(hitFront->localFace, hitFront->trsf);
        QVERIFY(normalFront.has_value());
        QVERIFY(normalFront->IsEqual(gp_Dir(0., 0., -1.), 1e-6));
        QVERIFY(std::abs(hitFront->rayParameter - 50.) < 1e-5);

        // Ray starting inside box (verifies [-inf, +inf] range picks smallest parameter face Z=0)
        const gp_Lin rayInside(gp_Pnt(110., 10., 10.), gp_Dir(0., 0., 1.));
        const auto hitInside = NormalToUtils::pickFaceAlongRay(box, trsf, rayInside);
        QVERIFY(hitInside.has_value());
        QVERIFY(std::abs(hitInside->rayParameter - (-10.)) < 1e-5);

        // Ray missing box
        const gp_Lin rayMiss(gp_Pnt(200., 10., -50.), gp_Dir(0., 0., 1.));
        const auto hitMiss = NormalToUtils::pickFaceAlongRay(box, trsf, rayMiss);
        QVERIFY(!hitMiss.has_value());
    }
}

void TestGraphics::NormalToUtils_nearestOrientation_test()
{
    QFETCH(double, dx);
    QFETCH(double, dy);
    QFETCH(double, dz);
    QFETCH(V3d_TypeOfOrientation, expectedOrientation);

    QCOMPARE(NormalToUtils::nearestStandardOrientation(gp_Dir(dx, dy, dz)), expectedOrientation);
}

void TestGraphics::NormalToUtils_nearestOrientation_test_data()
{
    QTest::addColumn<double>("dx");
    QTest::addColumn<double>("dy");
    QTest::addColumn<double>("dz");
    QTest::addColumn<V3d_TypeOfOrientation>("expectedOrientation");

    QTest::newRow("xpos_exact") << 1.0 << 0.0 << 0.0 << V3d_Xpos;
    QTest::newRow("xpos_tilted") << 0.85 << 0.35 << -0.35 << V3d_Xpos;
    QTest::newRow("xneg_exact") << -1.0 << 0.0 << 0.0 << V3d_Xneg;
    QTest::newRow("xneg_tilted") << -0.80 << -0.40 << 0.25 << V3d_Xneg;
    QTest::newRow("ypos_exact") << 0.0 << 1.0 << 0.0 << V3d_Ypos;
    QTest::newRow("ypos_tilted") << -0.30 << 0.90 << 0.20 << V3d_Ypos;
    QTest::newRow("yneg_exact") << 0.0 << -1.0 << 0.0 << V3d_Yneg;
    QTest::newRow("yneg_tilted") << 0.25 << -0.88 << -0.30 << V3d_Yneg;
    QTest::newRow("zpos_exact") << 0.0 << 0.0 << 1.0 << V3d_Zpos;
    QTest::newRow("zpos_tilted") << 0.30 << -0.20 << 0.92 << V3d_Zpos;
    QTest::newRow("zneg_exact") << 0.0 << 0.0 << -1.0 << V3d_Zneg;
    QTest::newRow("zneg_tilted") << -0.25 << 0.30 << -0.90 << V3d_Zneg;
}

} // namespace Mayo