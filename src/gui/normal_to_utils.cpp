/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "normal_to_utils.h"

#include "../base/brep_utils.h"
#include "../base/math_const.h"
#include "../graphics/graphics_utils.h"

#include <AIS_ConnectedInteractive.hxx>
#include <AIS_Shape.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp_Face.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <GeomLProp_SLProps.hxx>
#include <Geom_Surface.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <Poly_Triangulation.hxx>
#include <Precision.hxx>
#include <TopLoc_Location.hxx>
#include <gp_Ax1.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>

namespace Mayo {

TopoDS_Shape NormalToUtils::extractLocalShape(const GraphicsObjectPtr& gfxObject)
{
    if (gfxObject.IsNull())
        return {};

    if (auto aisShape = OccHandle<AIS_Shape>::DownCast(gfxObject))
        return aisShape->Shape();

    if (auto aisConn = OccHandle<AIS_ConnectedInteractive>::DownCast(gfxObject)) {
        if (aisConn->HasConnection()) {
            if (auto aisShape = OccHandle<AIS_Shape>::DownCast(aisConn->ConnectedTo()))
                return aisShape->Shape();
        }
    }

    return {};
}

std::optional<NormalToUtils::FacePickResult> NormalToUtils::pickFaceAlongRay(
    const TopoDS_Shape& localShape,
    const gp_Trsf& objectTrsf,
    const gp_Lin& worldRay
)
{
    if (localShape.IsNull())
        return std::nullopt;

    if (std::abs(objectTrsf.ScaleFactor()) <= gp::Resolution())
        return std::nullopt;

    const gp_Trsf invTrsf = objectTrsf.Inverted();
    const gp_Pnt localOrigin = worldRay.Location().Transformed(invTrsf);
    const gp_Dir localDir = worldRay.Direction().Transformed(invTrsf);
    const gp_Lin localRay(localOrigin, localDir);

    IntCurvesFace_ShapeIntersector intersector;
    intersector.Load(localShape, Precision::Confusion());
    intersector.Perform(localRay, -Precision::Infinite(), +Precision::Infinite());
    if (!intersector.IsDone() || intersector.NbPnt() <= 0)
        return std::nullopt;

    int bestIdx = -1;
    double bestRayParam = Precision::Infinite();
    const gp_Vec rayDirVec(worldRay.Direction());
    for (int i = 1; i <= intersector.NbPnt(); ++i) {
        const gp_Pnt worldPnt = intersector.Pnt(i).Transformed(objectTrsf);
        const double rayParam = gp_Vec(worldRay.Location(), worldPnt).Dot(rayDirVec);
        if (std::isfinite(rayParam) && (bestIdx == -1 || rayParam < bestRayParam)) {
            bestIdx = i;
            bestRayParam = rayParam;
        }
    }

    if (bestIdx <= 0)
        return std::nullopt;

    FacePickResult result;
    result.localFace = intersector.Face(bestIdx);
    result.trsf = objectTrsf;
    result.rayParameter = bestRayParam;
    return result;
}

std::optional<gp_Dir> NormalToUtils::computeFaceNormal(const TopoDS_Face& face)
{
    if (face.IsNull())
        return std::nullopt;

    if (BRepUtils::isGeometric(face)) {
        double uMin = 0.;
        double uMax = 0.;
        double vMin = 0.;
        double vMax = 0.;
        BRepTools::UVBounds(face, uMin, uMax, vMin, vMax);
        if (Precision::IsInfinite(uMin) || Precision::IsInfinite(uMax)
            || Precision::IsInfinite(vMin) || Precision::IsInfinite(vMax)
            || uMax < uMin || vMax < vMin)
        {
            const BRepAdaptor_Surface surf(face);
            uMin = Precision::IsInfinite(surf.FirstUParameter()) ? -1. : surf.FirstUParameter();
            uMax = Precision::IsInfinite(surf.LastUParameter()) ? 1. : surf.LastUParameter();
            vMin = Precision::IsInfinite(surf.FirstVParameter()) ? -1. : surf.FirstVParameter();
            vMax = Precision::IsInfinite(surf.LastVParameter()) ? 1. : surf.LastVParameter();
            if (uMax < uMin)
                std::swap(uMin, uMax);
            if (vMax < vMin)
                std::swap(vMin, vMax);
        }

        BRepGProp_Face propFace(face);
        auto fnTryBRepGProp = [&](double u, double v) -> std::optional<gp_Dir> {
            gp_Pnt pntCenter;
            gp_Vec vecNormal;
            propFace.Normal(u, v, pntCenter, vecNormal);
            if (vecNormal.SquareMagnitude() > gp::Resolution()
                && std::isfinite(vecNormal.X())
                && std::isfinite(vecNormal.Y())
                && std::isfinite(vecNormal.Z()))
            {
                return gp_Dir(vecNormal);
            }
            return std::nullopt;
        };

        const double uMid = 0.5 * (uMin + uMax);
        const double vMid = 0.5 * (vMin + vMax);
        if (auto n = fnTryBRepGProp(uMid, vMid))
            return n;

        // Degenerate pole/apex grid fallback
        constexpr double gridFactors[] = { 0.5, 0.37, 0.63, 0.25, 0.75 };
        for (double a : gridFactors) {
            for (double b : gridFactors) {
                const double u = uMin + a * (uMax - uMin);
                const double v = vMin + b * (vMax - vMin);
                if (auto n = fnTryBRepGProp(u, v))
                    return n;
            }
        }

        TopLoc_Location loc;
        const OccHandle<Geom_Surface> surf = BRep_Tool::Surface(face, loc);
        if (!surf.IsNull()) {
            for (double a : gridFactors) {
                for (double b : gridFactors) {
                    const double u = uMin + a * (uMax - uMin);
                    const double v = vMin + b * (vMax - vMin);
                    GeomLProp_SLProps props(surf, u, v, 2, gp::Resolution());
                    if (props.IsNormalDefined()) {
                        gp_Dir dir = props.Normal();
                        if (face.Orientation() == TopAbs_REVERSED)
                            dir.Reverse();
                        if (!loc.IsIdentity())
                            dir.Transform(loc.Transformation());
                        return dir;
                    }
                }
            }
        }
    }

    // Triangulation fallback (non-geometric faces or extreme surface degeneracy)
    TopLoc_Location loc;
    const OccHandle<Poly_Triangulation>& tri = BRep_Tool::Triangulation(face, loc);
    if (!tri.IsNull() && tri->NbTriangles() > 0) {
        gp_Vec sumNormal(0., 0., 0.);
        for (int i = 1; i <= tri->NbTriangles(); ++i) {
            int n1 = 0;
            int n2 = 0;
            int n3 = 0;
            tri->Triangle(i).Get(n1, n2, n3);
            const gp_Pnt p1 = tri->Node(n1);
            const gp_Pnt p2 = tri->Node(n2);
            const gp_Pnt p3 = tri->Node(n3);
            const gp_Vec cross = gp_Vec(p1, p2).Crossed(gp_Vec(p1, p3));
            if (std::isfinite(cross.X()) && std::isfinite(cross.Y()) && std::isfinite(cross.Z()))
                sumNormal += cross;
        }
        if (sumNormal.SquareMagnitude() > gp::Resolution()) {
            gp_Dir dir(sumNormal);
            if (face.Orientation() == TopAbs_REVERSED)
                dir.Reverse();
            if (!loc.IsIdentity())
                dir.Transform(loc.Transformation());
            return dir;
        }
    }

    return std::nullopt;
}

std::optional<gp_Dir> NormalToUtils::computeFaceNormal(const TopoDS_Face& localFace, const gp_Trsf& trsf)
{
    if (std::abs(trsf.ScaleFactor()) <= gp::Resolution())
        return std::nullopt;

    const std::optional<gp_Dir> localNormal = NormalToUtils::computeFaceNormal(localFace);
    if (!localNormal)
        return std::nullopt;

    return localNormal->Transformed(trsf);
}

Bnd_Box NormalToUtils::computeFaceBoundingBox(const TopoDS_Face& localFace, const gp_Trsf& trsf)
{
    Bnd_Box bndBox;
    if (localFace.IsNull())
        return bndBox;

    BRepBndLib::AddOptimal(localFace, bndBox);
    if (!bndBox.IsVoid())
        bndBox = bndBox.Transformed(trsf);

    return bndBox;
}

std::optional<gp_Dir> NormalToUtils::computeProjectedUp(const gp_Dir& targetEyeDir, const gp_Dir& upStart)
{
    const gp_Vec upProj = gp_Vec(upStart) - upStart.Dot(targetEyeDir) * gp_Vec(targetEyeDir);
    if (upProj.SquareMagnitude() > 1e-6)
        return gp_Dir(upProj);

    return std::nullopt;
}

gp_Dir NormalToUtils::findClosestUpDirection(const OccHandle<Graphic3d_Camera>& camera, const gp_Dir& upStart)
{
    const gp_Dir newDir = camera->Direction();
    const gp_Ax1 newDirAx1(gp::Origin(), newDir);
    const gp_Dir upArray[] = {
        camera->Up(),
        camera->Up().Rotated(newDirAx1, MathConst::pi / 2.),
        camera->Up().Rotated(newDirAx1, MathConst::pi),
        camera->Up().Rotated(newDirAx1, MathConst::pi * 1.5),
    };

    double bestAngle = Precision::Infinite();
    gp_Dir upBest = camera->Up();
    for (const gp_Dir& up : upArray) {
        const double angle = up.Angle(upStart);
        if (angle < bestAngle) {
            bestAngle = angle;
            upBest = up;
        }
    }

    return upBest;
}

void NormalToUtils::applyCameraNormalTo(
    const OccHandle<V3d_View>& view,
    const gp_Dir& targetEyeDir,
    const gp_Dir& upStart,
    const Bnd_Box& faceBndBox,
    const Bnd_Box& fallbackBndBox
)
{
    if (view.IsNull())
        return;

    view->SetProj(targetEyeDir.X(), targetEyeDir.Y(), targetEyeDir.Z());
    if (targetEyeDir.IsParallel(gp::DZ(), Precision::Angular())) {
        view->Camera()->SetUp(NormalToUtils::findClosestUpDirection(view->Camera(), upStart));
    }
    else {
        if (const auto upProj = NormalToUtils::computeProjectedUp(targetEyeDir, upStart))
            view->Camera()->SetUp(*upProj);
    }

    if (faceBndBox.HasFinitePart() && faceBndBox.SquareExtent() > 1e-6)
        view->FitAll(faceBndBox, 0.15, false/*dontUpdateView*/);
    else if (!fallbackBndBox.IsVoid())
        GraphicsUtils::V3dView_fitAll(view, fallbackBndBox);
}

V3d_TypeOfOrientation NormalToUtils::nearestStandardOrientation(const gp_Dir& eyeDir)
{
    struct Candidate {
        V3d_TypeOfOrientation orientation;
        gp_Dir dir;
    };
    const Candidate candidates[] = {
        { V3d_Xpos, gp_Dir(1., 0., 0.) },
        { V3d_Xneg, gp_Dir(-1., 0., 0.) },
        { V3d_Ypos, gp_Dir(0., 1., 0.) },
        { V3d_Yneg, gp_Dir(0., -1., 0.) },
        { V3d_Zpos, gp_Dir(0., 0., 1.) },
        { V3d_Zneg, gp_Dir(0., 0., -1.) },
    };

    V3d_TypeOfOrientation bestOrient = V3d_Xpos;
    double bestDot = -Precision::Infinite();
    for (const Candidate& cand : candidates) {
        const double dot = eyeDir.XYZ().Dot(cand.dir.XYZ());
        if (dot > bestDot) {
            bestDot = dot;
            bestOrient = cand.orientation;
        }
    }

    return bestOrient;
}

} // namespace Mayo
