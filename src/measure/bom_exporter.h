/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/document.h"
#include "../base/libtree.h"

#include <gsl/span>
#include <string>
#include <vector>

namespace Mayo {

struct BomEntry {
    std::string partName;
    int quantity = 0;
    double lengthXmm = 0.;
    double lengthYmm = 0.;
    double lengthZmm = 0.;
    double unitVolumeCm3 = 0.;
    double unitMassG = 0.;
    double totalMassG = 0.;
    bool hasSolidVolume = false;
    std::vector<TreeNodeId> nodeIds;
};

struct BomTable {
    std::vector<BomEntry> entries;
    double densityGPerCm3 = 2.70;
    int totalUniqueParts = 0;
    int totalInstances = 0;
    double totalVolumeCm3 = 0.;
    double totalMassG = 0.;
};

struct BomExporter {
    static BomTable build(
        const DocumentPtr& doc,
        double densityGPerCm3,
        gsl::span<const TreeNodeId> filterNodeIds = {}
    );
    static BomTable rescaleDensity(const BomTable& table, double newDensityGPerCm3);
    static std::string toCsvUtf8(const BomTable& table, bool includeUtf8Bom = true);
    static std::string toMarkdown(const BomTable& table);
};

} // namespace Mayo
