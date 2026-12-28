/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "interference_detector.h"
#include "measure_mass_properties.h"

#include "../base/caf_utils.h"
#include "../base/occ_progress_indicator.h"
#include "../base/string_conv.h"
#include "../base/tkernel_utils.h"
#include "../base/xcaf.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>

#include <fmt/format.h>
#include <algorithm>
#include <unordered_set>

namespace Mayo {

namespace {

std::string resolvePartName(const DocumentPtr& doc, TreeNodeId nodeId)
{
    const TDF_Label label = doc->modelTreeNodeLabel(nodeId);
    std::string name = to_stdString(CafUtils::labelAttrStdName(label));
    if (XCaf::isShapeReference(label)) {
        const std::string prodName = to_stdString(CafUtils::labelAttrStdName(XCaf::shapeReferred(label)));
        if (name.empty() || name.rfind("NAUO", 0) == 0)
            name = prodName;
    }
    if (name.empty())
        name = "Part " + std::to_string(nodeId);

    return name;
}

} // namespace

std::vector<InterferencePartInput> InterferenceDetector::collectPartsForNodes(
        const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds
    )
{
    std::vector<InterferencePartInput> parts;
    if (!doc || nodeIds.empty())
        return parts;

    const Tree<TDF_Label>& modelTree = doc->modelTree();
    std::unordered_set<TreeNodeId> selectedSet;
    selectedSet.reserve(nodeIds.size());
    for (TreeNodeId id : nodeIds) {
        if (id != 0)
            selectedSet.insert(id);
    }

    std::unordered_set<TreeNodeId> visitedInputSet;
    visitedInputSet.reserve(selectedSet.size());
    std::unordered_set<TreeNodeId> collectedEffectiveIds;

    for (TreeNodeId inputId : nodeIds) {
        if (inputId == 0 || !visitedInputSet.insert(inputId).second)
            continue;

        bool hasSelectedAncestor = false;
        for (TreeNodeId anc = modelTree.nodeParent(inputId); anc != 0; anc = modelTree.nodeParent(anc)) {
            if (selectedSet.count(anc) != 0) {
                hasSelectedAncestor = true;
                break;
            }
        }
        if (hasSelectedAncestor)
            continue;

        traverseTree(inputId, modelTree, [&](TreeNodeId id) {
            if (!modelTree.nodeIsLeaf(id))
                return;

            TreeNodeId effectiveNodeId = id;
            if (!modelTree.nodeIsRoot(id)) {
                const TreeNodeId parentId = modelTree.nodeParent(id);
                if (XCaf::isShapeReference(doc->modelTreeNodeLabel(parentId)))
                    effectiveNodeId = parentId;
            }

            if (!collectedEffectiveIds.insert(effectiveNodeId).second)
                return;

            const TopoDS_Shape worldShape = BRepMassProperties::worldShapeForNode(doc, effectiveNodeId);
            if (worldShape.IsNull())
                return;

            TopExp_Explorer solidExpl(worldShape, TopAbs_SOLID);
            if (!solidExpl.More())
                return;

            InterferencePartInput part;
            part.nodeId = effectiveNodeId;
            part.name = resolvePartName(doc, effectiveNodeId);
            part.worldShape = worldShape;
            parts.push_back(std::move(part));
        });
    }

    return parts;
}

std::vector<InterferenceResult> InterferenceDetector::detect(
        gsl::span<const InterferencePartInput> parts,
        double minVolumeMm3,
        TaskProgress* progress
    )
{
    std::vector<InterferenceResult> results;
    const size_t partCount = parts.size();
    if (partCount < 2) {
        if (progress)
            progress->setValue(100.);
        return results;
    }

    std::vector<Bnd_Box> partBoxes(partCount);
    std::vector<bool> partHasSolid(partCount, false);
    for (size_t i = 0; i < partCount; ++i) {
        if (TaskProgress::isAbortRequested(progress))
            return results;

        const TopoDS_Shape& shape = parts[i].worldShape;
        if (shape.IsNull())
            continue;

        TopExp_Explorer expl(shape, TopAbs_SOLID);
        if (!expl.More())
            continue;

        partHasSolid[i] = true;
        BRepBndLib::AddOptimal(shape, partBoxes[i]);
    }

    const size_t totalPairs = (partCount * (partCount - 1)) / 2;
    size_t processedPairs = 0;
    const double portionPerPair = totalPairs > 0 ? (100.0 / static_cast<double>(totalPairs)) : 100.0;

    for (size_t i = 0; i < partCount; ++i) {
        if (!partHasSolid[i] || partBoxes[i].IsVoid()) {
            processedPairs += (partCount - 1 - i);
            if (progress && totalPairs > 0)
                progress->setValue(100.0 * static_cast<double>(processedPairs) / static_cast<double>(totalPairs));
            continue;
        }

        for (size_t j = i + 1; j < partCount; ++j) {
            if (TaskProgress::isAbortRequested(progress))
                return results;

            ++processedPairs;
            const std::string stepText = fmt::format("{}/{}", processedPairs, totalPairs);
            if (progress)
                progress->setStep(stepText);

            if (!partHasSolid[j] || partBoxes[j].IsVoid() || partBoxes[i].IsOut(partBoxes[j])) {
                if (progress && totalPairs > 0)
                    progress->setValue(100.0 * static_cast<double>(processedPairs) / static_cast<double>(totalPairs));
                continue;
            }

            // Narrow-phase solid boolean intersection
            try {
                BRepAlgoAPI_Common common;
                TopTools_ListOfShape args;
                TopTools_ListOfShape tools;
                args.Append(parts[i].worldShape);
                tools.Append(parts[j].worldShape);
                common.SetArguments(args);
                common.SetTools(tools);
                common.SetRunParallel(true);
#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 5, 0)
                if (progress) {
                    TaskProgress pairProgress(progress, portionPerPair, stepText);
                    auto indicator = makeOccHandle<OccProgressIndicator>(&pairProgress);
                    common.Build(TKernelUtils::start(indicator));
                }
                else {
                    common.Build();
                }
#else
                common.Build();
#endif
                if (TaskProgress::isAbortRequested(progress))
                    return results;

                if (progress && totalPairs > 0)
                    progress->setValue(100.0 * static_cast<double>(processedPairs) / static_cast<double>(totalPairs));

                if (!common.IsDone())
                    continue;

                const TopoDS_Shape& interShape = common.Shape();
                if (interShape.IsNull())
                    continue;

                TopExp_Explorer solidExpl(interShape, TopAbs_SOLID);
                if (!solidExpl.More())
                    continue;

                GProp_GProps volProps;
                BRepGProp::VolumeProperties(interShape, volProps);
                const double volMm3 = volProps.Mass();
                if (volMm3 > minVolumeMm3) {
                    Bnd_Box interBox;
                    BRepBndLib::AddOptimal(interShape, interBox);
                    InterferenceResult item;
                    item.nodeIdA = parts[i].nodeId;
                    item.nodeIdB = parts[j].nodeId;
                    item.nameA = parts[i].name;
                    item.nameB = parts[j].name;
                    item.volumeMm3 = volMm3;
                    item.intersectionShape = interShape;
                    item.bndBox = interBox;
                    results.push_back(std::move(item));
                }
            }
            catch (const Standard_Failure&) {
                // Ignore OCCT boolean failures on degenerate geometry
            }
        }
    }

    if (progress)
        progress->setValue(100.);

    return results;
}

} // namespace Mayo
