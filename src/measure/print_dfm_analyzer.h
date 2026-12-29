/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/document.h"
#include "../base/libtree.h"

#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gsl/span>

namespace Mayo {

enum class PrinterBuildPreset {
    BambuA1Mini,     // 180 x 180 x 180 mm
    BambuP1S_X1C_A1, // 256 x 256 x 256 mm
    BambuH2D,        // 350 x 320 x 325 mm
    PrusaMK4S,       // 250 x 210 x 220 mm
    Custom
};

struct PrinterBuildVolume {
    double sizeXmm = 256.;
    double sizeYmm = 256.;
    double sizeZmm = 256.;
};

struct PrintDfmResult {
    bool isValid = false;
    double overhangThresholdDeg = 45.;

    double totalSurfaceAreaMm2 = 0.;
    double overhangAreaMm2 = 0.;
    double overhangPercent = 0.;
    int totalTriangleCount = 0;
    int overhangTriangleCount = 0;

    gp_Pnt bndMin;
    gp_Pnt bndMax;
    double lengthXmm = 0.;
    double lengthYmm = 0.;
    double lengthZmm = 0.;

    bool fitsBuildVolume = true;
    bool exceedsX = false;
    bool exceedsY = false;
    bool exceedsZ = false;

    TopoDS_Shape overhangMeshShape; // Triangulated face containing only overhang triangles
};

struct PrintDfmAnalyzer {
    static PrinterBuildVolume presetBuildVolume(PrinterBuildPreset preset);
    static PrintDfmResult analyze(
        const TopoDS_Shape& worldShape,
        double overhangThresholdDeg,
        const PrinterBuildVolume& buildVolume
    );
    static TopoDS_Shape createBuildVolumeWireframe(
        const gp_Pnt& baseCenterXYBottomZ,
        const PrinterBuildVolume& buildVolume
    );
};

} // namespace Mayo
