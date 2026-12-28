/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/document.h"
#include "../base/libtree.h"
#include "../base/task_progress.h"

#include <Bnd_Box.hxx>
#include <TopoDS_Shape.hxx>
#include <gsl/span>
#include <string>
#include <vector>

namespace Mayo {

struct InterferencePartInput {
    TreeNodeId nodeId = 0;
    std::string name;
    TopoDS_Shape worldShape;
};

struct InterferenceResult {
    TreeNodeId nodeIdA = 0;
    TreeNodeId nodeIdB = 0;
    std::string nameA;
    std::string nameB;
    double volumeMm3 = 0.;
    TopoDS_Shape intersectionShape;
    Bnd_Box bndBox;
};

struct InterferenceDetector {
    static std::vector<InterferencePartInput> collectPartsForNodes(
        const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds
    );
    static std::vector<InterferenceResult> detect(
        gsl::span<const InterferencePartInput> parts,
        double minVolumeMm3 = 1e-4,
        TaskProgress* progress = nullptr
    );
};

} // namespace Mayo
