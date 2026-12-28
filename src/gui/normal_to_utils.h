/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/occ_handle.h"
#include "../graphics/graphics_object_ptr.h"

#include <Bnd_Box.hxx>
#include <Graphic3d_Camera.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <V3d_TypeOfOrientation.hxx>
#include <V3d_View.hxx>
#include <gp_Dir.hxx>
#include <gp_Lin.hxx>
#include <gp_Trsf.hxx>

#include <optional>

namespace Mayo {

// Geometric and camera helpers for SolidWorks-style "Normal To" view alignment
struct NormalToUtils {
    struct FacePickResult {
        TopoDS_Face localFace;
        gp_Trsf trsf;
        double rayParameter = 0.;
    };

    // Extracts the underlying local BRep shape from an AIS_Shape or AIS_ConnectedInteractive
    static TopoDS_Shape extractLocalShape(const GraphicsObjectPtr& gfxObject);

    // Ray-picks the closest face on `localShape` (transformed by `objectTrsf`) along `worldRay`
    static std::optional<FacePickResult> pickFaceAlongRay(
        const TopoDS_Shape& localShape,
        const gp_Trsf& objectTrsf,
        const gp_Lin& worldRay
    );

    // Computes the outward surface normal of `face` in its own coordinate frame
    static std::optional<gp_Dir> computeFaceNormal(const TopoDS_Face& face);

    // Computes the outward surface normal of `localFace` transformed by `trsf` into world space,
    // handling negative/mirror and non-unit scale transforms without calling TopoDS_Shape::Moved()
    static std::optional<gp_Dir> computeFaceNormal(const TopoDS_Face& localFace, const gp_Trsf& trsf);

    // Computes world-space bounding box of `localFace` transformed by `trsf`
    static Bnd_Box computeFaceBoundingBox(const TopoDS_Face& localFace, const gp_Trsf& trsf);

    // Projects `upStart` onto the plane orthogonal to `targetEyeDir`, if non-degenerate
    static std::optional<gp_Dir> computeProjectedUp(const gp_Dir& targetEyeDir, const gp_Dir& upStart);

    // Finds the 90-degree rotated camera Up direction closest to `upStart`
    static gp_Dir findClosestUpDirection(const OccHandle<Graphic3d_Camera>& camera, const gp_Dir& upStart);

    // Applies Normal To projection, stabilized Up vector, and fit-all bounding box to `view`
    static void applyCameraNormalTo(
        const OccHandle<V3d_View>& view,
        const gp_Dir& targetEyeDir,
        const gp_Dir& upStart,
        const Bnd_Box& faceBndBox,
        const Bnd_Box& fallbackBndBox = Bnd_Box{}
    );

    // Returns the orthogonal standard view orientation closest to `eyeDir` (At -> Eye)
    static V3d_TypeOfOrientation nearestStandardOrientation(const gp_Dir& eyeDir);
};

} // namespace Mayo
