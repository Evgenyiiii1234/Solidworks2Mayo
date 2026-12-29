/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "print_dfm_analyzer.h"

#include "../base/math_const.h"
#include "../base/tkernel_utils.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangulation.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Mayo {

PrinterBuildVolume PrintDfmAnalyzer::presetBuildVolume(PrinterBuildPreset preset)
{
    switch (preset) {
    case PrinterBuildPreset::BambuA1Mini:     return { 180., 180., 180. };
    case PrinterBuildPreset::BambuP1S_X1C_A1: return { 256., 256., 256. };
    case PrinterBuildPreset::BambuH2D:        return { 350., 320., 325. };
    case PrinterBuildPreset::PrusaMK4S:       return { 250., 210., 220. };
    case PrinterBuildPreset::Custom:          return { 256., 256., 256. };
    }
    return { 256., 256., 256. };
}

PrintDfmResult PrintDfmAnalyzer::analyze(
        const TopoDS_Shape& worldShape,
        double overhangThresholdDeg,
        const PrinterBuildVolume& buildVolume
    )
{
    PrintDfmResult res;
    res.overhangThresholdDeg = std::clamp(overhangThresholdDeg, 5., 89.);
    if (worldShape.IsNull())
        return res;

    Bnd_Box box;
    BRepBndLib::AddOptimal(worldShape, box);
    if (box.IsVoid())
        return res;

    double xmin = 0., ymin = 0., zmin = 0., xmax = 0., ymax = 0., zmax = 0.;
    box.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    res.bndMin = gp_Pnt(xmin, ymin, zmin);
    res.bndMax = gp_Pnt(xmax, ymax, zmax);
    res.lengthXmm = std::max(0., xmax - xmin);
    res.lengthYmm = std::max(0., ymax - ymin);
    res.lengthZmm = std::max(0., zmax - zmin);

    constexpr double fitEps = 1e-3;
    res.exceedsX = res.lengthXmm > buildVolume.sizeXmm + fitEps;
    res.exceedsY = res.lengthYmm > buildVolume.sizeYmm + fitEps;
    res.exceedsZ = res.lengthZmm > buildVolume.sizeZmm + fitEps;
    res.fitsBuildVolume = !res.exceedsX && !res.exceedsY && !res.exceedsZ;

    // Ensure triangulation exists on all faces
    bool hasAnyTri = false;
    for (TopExp_Explorer exp(worldShape, TopAbs_FACE); exp.More(); exp.Next()) {
        TopLoc_Location loc;
        if (!BRep_Tool::Triangulation(TopoDS::Face(exp.Current()), loc).IsNull()) {
            hasAnyTri = true;
            break;
        }
    }
    if (!hasAnyTri) {
        IMeshTools_Parameters meshParams;
        meshParams.Deflection = std::max(0.05, std::min(0.5, std::max({ res.lengthXmm, res.lengthYmm, res.lengthZmm }) * 0.002));
        meshParams.Angle = 0.35;
        meshParams.InParallel = Standard_True;
        BRepMesh_IncrementalMesh mesher(worldShape, meshParams);
    }

    // Overhang angle from vertical: vertical wall = 0 deg (nz = 0), horizontal downward ceiling = 90 deg (nz = -1)
    // A triangle is flagged when nz < -sin(thresholdDeg) AND it is not resting flat on the build bed (zmin)
    const double thresholdSin = std::sin(res.overhangThresholdDeg * MathConst::pi / 180.0);
    constexpr double bedContactTolMm = 0.08;

    struct OverhangTri {
        gp_Pnt p1, p2, p3;
    };
    std::vector<OverhangTri> overhangTris;

    for (TopExp_Explorer exp(worldShape, TopAbs_FACE); exp.More(); exp.Next()) {
        const TopoDS_Face face = TopoDS::Face(exp.Current());
        TopLoc_Location loc;
        const OccHandle<Poly_Triangulation> tri = BRep_Tool::Triangulation(face, loc);
        if (tri.IsNull() || tri->NbTriangles() == 0)
            continue;

        const gp_Trsf trsf = loc.Transformation();
        const bool isReversed = (face.Orientation() == TopAbs_REVERSED);
        const int nbTris = tri->NbTriangles();
        for (int t = 1; t <= nbTris; ++t) {
            int n1 = 0, n2 = 0, n3 = 0;
            tri->Triangle(t).Get(n1, n2, n3);
            if (isReversed)
                std::swap(n2, n3);

            const gp_Pnt p1 = tri->Node(n1).Transformed(trsf);
            const gp_Pnt p2 = tri->Node(n2).Transformed(trsf);
            const gp_Pnt p3 = tri->Node(n3).Transformed(trsf);

            const gp_Vec v12(p1, p2);
            const gp_Vec v13(p1, p3);
            const gp_Vec cross = v12.Crossed(v13);
            const double twiceArea = cross.Magnitude();
            if (twiceArea <= 1e-12)
                continue;

            const double area = 0.5 * twiceArea;
            res.totalSurfaceAreaMm2 += area;
            ++res.totalTriangleCount;

            const double nz = cross.Z() / twiceArea;
            if (nz < -thresholdSin) {
                // Skip bottom face triangles touching the print bed (do not require support)
                const double triMaxZ = std::max({ p1.Z(), p2.Z(), p3.Z() });
                if (triMaxZ <= zmin + bedContactTolMm)
                    continue;

                res.overhangAreaMm2 += area;
                ++res.overhangTriangleCount;
                overhangTris.push_back({ p1, p2, p3 });
            }
        }
    }

    if (res.totalSurfaceAreaMm2 > 0.)
        res.overhangPercent = 100.0 * (res.overhangAreaMm2 / res.totalSurfaceAreaMm2);

    if (!overhangTris.empty()) {
        const int nbOverTris = static_cast<int>(overhangTris.size());
        auto poly = makeOccHandle<Poly_Triangulation>(nbOverTris * 3, nbOverTris, Standard_False);
        for (int i = 0; i < nbOverTris; ++i) {
            const int baseNode = i * 3 + 1;
            poly->SetNode(baseNode,     overhangTris[static_cast<size_t>(i)].p1);
            poly->SetNode(baseNode + 1, overhangTris[static_cast<size_t>(i)].p2);
            poly->SetNode(baseNode + 2, overhangTris[static_cast<size_t>(i)].p3);
            poly->SetTriangle(i + 1, Poly_Triangle(baseNode, baseNode + 1, baseNode + 2));
        }

        TopoDS_Face meshFace;
        BRep_Builder builder;
        builder.MakeFace(meshFace);
        builder.UpdateFace(meshFace, poly);
        res.overhangMeshShape = meshFace;
    }

    res.isValid = (res.totalTriangleCount > 0);
    return res;
}

TopoDS_Shape PrintDfmAnalyzer::createBuildVolumeWireframe(
        const gp_Pnt& baseCenterXYBottomZ,
        const PrinterBuildVolume& buildVolume
    )
{
    const double hx = std::max(1., buildVolume.sizeXmm) * 0.5;
    const double hy = std::max(1., buildVolume.sizeYmm) * 0.5;
    const double hz = std::max(1., buildVolume.sizeZmm);

    const double x0 = baseCenterXYBottomZ.X() - hx;
    const double x1 = baseCenterXYBottomZ.X() + hx;
    const double y0 = baseCenterXYBottomZ.Y() - hy;
    const double y1 = baseCenterXYBottomZ.Y() + hy;
    const double z0 = baseCenterXYBottomZ.Z();
    const double z1 = baseCenterXYBottomZ.Z() + hz;

    const gp_Pnt corners[8] = {
        { x0, y0, z0 }, { x1, y0, z0 }, { x1, y1, z0 }, { x0, y1, z0 },
        { x0, y0, z1 }, { x1, y0, z1 }, { x1, y1, z1 }, { x0, y1, z1 }
    };
    static constexpr int edges[12][2] = {
        { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, // Bottom bed perimeter
        { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, // Top perimeter
        { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }  // Vertical pillars
    };

    TopoDS_Compound compound;
    BRep_Builder builder;
    builder.MakeCompound(compound);
    for (const auto& e : edges)
        builder.Add(compound, BRepBuilderAPI_MakeEdge(corners[e[0]], corners[e[1]]).Edge());

    return compound;
}

} // namespace Mayo
