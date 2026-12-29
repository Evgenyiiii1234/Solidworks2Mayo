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
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Message_ProgressIndicator.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>

#include <fmt/format.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <utility>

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

// Thread-safe OCCT progress indicator that only checks abort without mutating TaskProgress
class AbortForwardingProgressIndicator : public Message_ProgressIndicator {
public:
    explicit AbortForwardingProgressIndicator(TaskProgress* progress)
        : m_progress(progress)
    {}

    Standard_Boolean UserBreak() override
    {
        return TaskProgress::isAbortRequested(m_progress) ? Standard_True : Standard_False;
    }

protected:
    void Show(const Message_ProgressScope&, const Standard_Boolean) override {}

private:
    TaskProgress* m_progress = nullptr;
};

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

    // Broad-phase: compute tight AABBs for all solid parts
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

    std::vector<std::pair<size_t, size_t>> candidatePairs;
    for (size_t i = 0; i < partCount; ++i) {
        if (!partHasSolid[i] || partBoxes[i].IsVoid())
            continue;

        for (size_t j = i + 1; j < partCount; ++j) {
            if (!partHasSolid[j] || partBoxes[j].IsVoid())
                continue;

            if (!partBoxes[i].IsOut(partBoxes[j]))
                candidatePairs.emplace_back(i, j);
        }
    }

    const size_t totalCandidates = candidatePairs.size();
    if (totalCandidates == 0) {
        if (progress)
            progress->setValue(100.);
        return results;
    }

    const unsigned hwThreads = std::max(1u, std::thread::hardware_concurrency());
    const size_t numWorkers = std::min<size_t>(totalCandidates, std::min<size_t>(hwThreads, 16));

    auto fnTestPair = [&](size_t pairIdx, bool isolatedCopy) -> std::pair<bool, InterferenceResult> {
        const auto [i, j] = candidatePairs[pairIdx];
        try {
            TopoDS_Shape shapeA = parts[i].worldShape;
            TopoDS_Shape shapeB = parts[j].worldShape;
            if (isolatedCopy) {
                BRepBuilderAPI_Copy copyA(shapeA, Standard_True, Standard_False);
                if (copyA.IsDone())
                    shapeA = copyA.Shape();
                BRepBuilderAPI_Copy copyB(shapeB, Standard_True, Standard_False);
                if (copyB.IsDone())
                    shapeB = copyB.Shape();
            }

            BRepAlgoAPI_Common common;
            TopTools_ListOfShape args;
            TopTools_ListOfShape tools;
            args.Append(shapeA);
            tools.Append(shapeB);
            common.SetArguments(args);
            common.SetTools(tools);
            common.SetRunParallel(!isolatedCopy);
#if OCC_VERSION_HEX >= OCC_VERSION_CHECK(7, 5, 0)
            if (progress) {
                if (isolatedCopy) {
                    auto indicator = makeOccHandle<AbortForwardingProgressIndicator>(progress);
                    common.Build(TKernelUtils::start(indicator));
                }
                else {
                    const double portion = 100.0 / static_cast<double>(totalCandidates);
                    const std::string stepText = fmt::format("{}/{}", pairIdx + 1, totalCandidates);
                    TaskProgress pairProgress(progress, portion, stepText);
                    auto indicator = makeOccHandle<OccProgressIndicator>(&pairProgress);
                    common.Build(TKernelUtils::start(indicator));
                }
            }
            else {
                common.Build();
            }
#else
            common.Build();
#endif
            if (TaskProgress::isAbortRequested(progress) || !common.IsDone())
                return { false, {} };

            const TopoDS_Shape& interShape = common.Shape();
            if (interShape.IsNull())
                return { false, {} };

            TopExp_Explorer solidExpl(interShape, TopAbs_SOLID);
            if (!solidExpl.More())
                return { false, {} };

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
                return { true, std::move(item) };
            }
        }
        catch (const Standard_Failure&) {
            // Ignore OCCT boolean failures on degenerate geometry
        }
        return { false, {} };
    };

    if (numWorkers <= 1) {
        for (size_t idx = 0; idx < totalCandidates; ++idx) {
            if (TaskProgress::isAbortRequested(progress))
                return results;

            if (progress)
                progress->setStep(fmt::format("{}/{}", idx + 1, totalCandidates));

            auto [hit, item] = fnTestPair(idx, false);
            if (hit)
                results.push_back(std::move(item));

            if (progress)
                progress->setValue(100.0 * static_cast<double>(idx + 1) / static_cast<double>(totalCandidates));
        }
    }
    else {
        std::atomic<size_t> nextPairIdx{0};
        std::atomic<size_t> completedCount{0};
        std::mutex resultsMutex;
        std::mutex progressMutex;

        auto workerFn = [&] {
            while (!TaskProgress::isAbortRequested(progress)) {
                const size_t idx = nextPairIdx.fetch_add(1, std::memory_order_relaxed);
                if (idx >= totalCandidates)
                    break;

                auto [hit, item] = fnTestPair(idx, true);
                if (hit && !TaskProgress::isAbortRequested(progress)) {
                    std::lock_guard<std::mutex> lock(resultsMutex);
                    results.push_back(std::move(item));
                }

                const size_t done = completedCount.fetch_add(1, std::memory_order_relaxed) + 1;
                if (progress) {
                    std::lock_guard<std::mutex> lock(progressMutex);
                    progress->setStep(fmt::format("{}/{}", done, totalCandidates));
                    progress->setValue(100.0 * static_cast<double>(done) / static_cast<double>(totalCandidates));
                }
            }
        };

        std::vector<std::thread> workers;
        workers.reserve(numWorkers);
        for (size_t w = 0; w < numWorkers; ++w)
            workers.emplace_back(workerFn);

        for (std::thread& t : workers)
            t.join();
    }

    if (TaskProgress::isAbortRequested(progress))
        return results;

    std::sort(results.begin(), results.end(), [](const InterferenceResult& a, const InterferenceResult& b) {
        if (a.volumeMm3 != b.volumeMm3)
            return a.volumeMm3 > b.volumeMm3;
        if (a.nodeIdA != b.nodeIdA)
            return a.nodeIdA < b.nodeIdA;
        return a.nodeIdB < b.nodeIdB;
    });

    if (progress)
        progress->setValue(100.);

    return results;
}

} // namespace Mayo
