/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "geometry_diff.h"
#include "measure_mass_properties.h"

#include "../base/occ_progress_indicator.h"
#include "../base/tkernel_utils.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>

#include <cmath>

namespace Mayo {

namespace {

bool hasSolid(const TopoDS_Shape& shape)
{
    if (shape.IsNull())
        return false;

    TopExp_Explorer expl(shape, TopAbs_SOLID);
    return expl.More();
}

double computeSolidVolumeMm3(const TopoDS_Shape& shape, gp_Pnt* outCentroid = nullptr)
{
    if (!hasSolid(shape))
        return 0.;

    GProp_GProps props;
    BRepGProp::VolumeProperties(shape, props);
    if (outCentroid)
        *outCentroid = props.CentreOfMass();

    return std::max(0., props.Mass());
}

TopoDS_Shape copyShapeClean(const TopoDS_Shape& shape)
{
    if (shape.IsNull())
        return {};

    BRepBuilderAPI_Copy copier(shape, Standard_True, Standard_False);
    return copier.IsDone() ? copier.Shape() : shape;
}

} // namespace

TopoDS_Shape GeometryDiff::shapeForDocument(const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds)
{
    if (!doc)
        return {};

    if (!nodeIds.empty())
        return BRepMassProperties::worldShapeForNodes(doc, nodeIds);

    std::vector<TreeNodeId> rootIds;
    for (TreeNodeId rootId : doc->allEntityNodeIds())
        rootIds.push_back(rootId);

    return BRepMassProperties::worldShapeForNodes(doc, rootIds);
}

GeometryDiffResult GeometryDiff::compare(
        const TopoDS_Shape& baseShape,
        const TopoDS_Shape& targetShape,
        double minVolumeMm3,
        TaskProgress* progress
    )
{
    GeometryDiffResult res;
    if (!hasSolid(baseShape) || !hasSolid(targetShape)) {
        if (progress)
            progress->setValue(100.);
        return res;
    }

    if (TaskProgress::isAbortRequested(progress))
        return res;

    res.baseVolumeMm3 = computeSolidVolumeMm3(baseShape, &res.baseCentroid);
    res.targetVolumeMm3 = computeSolidVolumeMm3(targetShape, &res.targetCentroid);
    res.netDeltaVolumeMm3 = res.targetVolumeMm3 - res.baseVolumeMm3;
    res.centroidShiftMm = res.baseCentroid.Distance(res.targetCentroid);

    const TopoDS_Shape baseCopy = copyShapeClean(baseShape);
    const TopoDS_Shape targetCopy = copyShapeClean(targetShape);

    // Stage 1: Added = Target - Base
    if (progress)
        progress->setStep("1/3 Added");
    try {
        BRepAlgoAPI_Cut cutAdded;
        TopTools_ListOfShape args, tools;
        args.Append(targetCopy);
        tools.Append(baseCopy);
        cutAdded.SetArguments(args);
        cutAdded.SetTools(tools);
        cutAdded.SetRunParallel(true);
#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 5, 0)
        if (progress) {
            TaskProgress stageProg(progress, 33.0, "1/3 Added");
            auto ind = makeOccHandle<OccProgressIndicator>(&stageProg);
            cutAdded.Build(TKernelUtils::start(ind));
        }
        else {
            cutAdded.Build();
        }
#else
        cutAdded.Build();
#endif
        if (TaskProgress::isAbortRequested(progress))
            return res;

        if (cutAdded.IsDone() && !cutAdded.Shape().IsNull()) {
            const double vol = computeSolidVolumeMm3(cutAdded.Shape());
            if (vol > minVolumeMm3) {
                res.addedVolumeMm3 = vol;
                res.addedShape = cutAdded.Shape();
            }
        }
    }
    catch (const Standard_Failure&) {
    }

    if (progress)
        progress->setValue(33.);

    // Stage 2: Removed = Base - Target
    if (progress)
        progress->setStep("2/3 Removed");
    try {
        BRepAlgoAPI_Cut cutRemoved;
        TopTools_ListOfShape args, tools;
        args.Append(baseCopy);
        tools.Append(targetCopy);
        cutRemoved.SetArguments(args);
        cutRemoved.SetTools(tools);
        cutRemoved.SetRunParallel(true);
#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 5, 0)
        if (progress) {
            TaskProgress stageProg(progress, 33.0, "2/3 Removed");
            auto ind = makeOccHandle<OccProgressIndicator>(&stageProg);
            cutRemoved.Build(TKernelUtils::start(ind));
        }
        else {
            cutRemoved.Build();
        }
#else
        cutRemoved.Build();
#endif
        if (TaskProgress::isAbortRequested(progress))
            return res;

        if (cutRemoved.IsDone() && !cutRemoved.Shape().IsNull()) {
            const double vol = computeSolidVolumeMm3(cutRemoved.Shape());
            if (vol > minVolumeMm3) {
                res.removedVolumeMm3 = vol;
                res.removedShape = cutRemoved.Shape();
            }
        }
    }
    catch (const Standard_Failure&) {
    }

    if (progress)
        progress->setValue(66.);

    // Stage 3: Unchanged = Base ∩ Target
    if (progress)
        progress->setStep("3/3 Unchanged");
    try {
        BRepAlgoAPI_Common commonOp;
        TopTools_ListOfShape args, tools;
        args.Append(baseCopy);
        tools.Append(targetCopy);
        commonOp.SetArguments(args);
        commonOp.SetTools(tools);
        commonOp.SetRunParallel(true);
#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 5, 0)
        if (progress) {
            TaskProgress stageProg(progress, 34.0, "3/3 Unchanged");
            auto ind = makeOccHandle<OccProgressIndicator>(&stageProg);
            commonOp.Build(TKernelUtils::start(ind));
        }
        else {
            commonOp.Build();
        }
#else
        commonOp.Build();
#endif
        if (TaskProgress::isAbortRequested(progress))
            return res;

        if (commonOp.IsDone() && !commonOp.Shape().IsNull()) {
            const double vol = computeSolidVolumeMm3(commonOp.Shape());
            if (vol > minVolumeMm3) {
                res.unchangedVolumeMm3 = vol;
                res.unchangedShape = commonOp.Shape();
            }
        }
    }
    catch (const Standard_Failure&) {
    }

    res.isValid = true;
    res.isIdentical = (res.addedVolumeMm3 <= minVolumeMm3 && res.removedVolumeMm3 <= minVolumeMm3);

    if (progress)
        progress->setValue(100.);

    return res;
}

} // namespace Mayo
