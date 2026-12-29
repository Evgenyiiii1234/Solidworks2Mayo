/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/document.h"
#include "../base/libtree.h"
#include "../base/task_progress.h"

#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gsl/span>

namespace Mayo {

struct GeometryDiffResult {
    bool isValid = false;
    bool isIdentical = false;

    double baseVolumeMm3 = 0.;
    double targetVolumeMm3 = 0.;
    double addedVolumeMm3 = 0.;
    double removedVolumeMm3 = 0.;
    double unchangedVolumeMm3 = 0.;
    double netDeltaVolumeMm3 = 0.;

    gp_Pnt baseCentroid;
    gp_Pnt targetCentroid;
    double centroidShiftMm = 0.;

    TopoDS_Shape addedShape;      // Target - Base (Green)
    TopoDS_Shape removedShape;    // Base - Target (Red)
    TopoDS_Shape unchangedShape;  // Base ∩ Target (Gray)
};

struct GeometryDiff {
    static TopoDS_Shape shapeForDocument(const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds = {});
    static GeometryDiffResult compare(
        const TopoDS_Shape& baseShape,
        const TopoDS_Shape& targetShape,
        double minVolumeMm3 = 1e-4,
        TaskProgress* progress = nullptr
    );
};

} // namespace Mayo
