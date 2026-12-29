/****************************************************************************
** Copyright (c) 2026, Solidworks2Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "bom_exporter.h"
#include "measure_mass_properties.h"

#include "../base/caf_utils.h"
#include "../base/string_conv.h"
#include "../base/xcaf.h"

#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>

#include <fmt/format.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_set>

namespace Mayo {

namespace {

std::string resolveBomPartName(const DocumentPtr& doc, TreeNodeId effectiveNodeId, TDF_Label* outProtoLabel)
{
    const TDF_Label label = doc->modelTreeNodeLabel(effectiveNodeId);
    TDF_Label protoLabel = label;
    std::string name = to_stdString(CafUtils::labelAttrStdName(label));
    if (XCaf::isShapeReference(label)) {
        protoLabel = XCaf::shapeReferred(label);
        const std::string prodName = to_stdString(CafUtils::labelAttrStdName(protoLabel));
        if (!prodName.empty())
            name = prodName;
    }
    if (outProtoLabel)
        *outProtoLabel = protoLabel;

    if (name.empty())
        name = "Part " + std::to_string(effectiveNodeId);

    return name;
}

std::string csvEscape(const std::string& field)
{
    bool needsQuotes = false;
    for (char c : field) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes)
        return field;

    std::string out;
    out.reserve(field.size() + 2);
    out.push_back('"');
    for (char c : field) {
        if (c == '"')
            out.push_back('"');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string mdEscape(const std::string& field)
{
    std::string out;
    out.reserve(field.size());
    for (char c : field) {
        if (c == '|')
            out += "\\|";
        else if (c == '\r' || c == '\n')
            out.push_back(' ');
        else
            out.push_back(c);
    }
    return out;
}

void computeEntryMetrics(const TopoDS_Shape& shape, double densityGPerCm3, BomEntry& entry)
{
    if (shape.IsNull())
        return;

    Bnd_Box box;
    BRepBndLib::AddOptimal(shape, box);
    if (!box.IsVoid()) {
        double xmin = 0., ymin = 0., zmin = 0., xmax = 0., ymax = 0., zmax = 0.;
        box.Get(xmin, ymin, zmin, xmax, ymax, zmax);
        entry.lengthXmm = std::max(0., xmax - xmin);
        entry.lengthYmm = std::max(0., ymax - ymin);
        entry.lengthZmm = std::max(0., zmax - zmin);
    }

    TopExp_Explorer solidExpl(shape, TopAbs_SOLID);
    if (solidExpl.More()) {
        GProp_GProps volProps;
        BRepGProp::VolumeProperties(shape, volProps);
        const double volMm3 = std::max(0., volProps.Mass());
        entry.hasSolidVolume = volMm3 > 0.;
        entry.unitVolumeCm3 = volMm3 / 1000.0;
        entry.unitMassG = entry.unitVolumeCm3 * densityGPerCm3;
    }
}

} // namespace

BomTable BomExporter::build(
        const DocumentPtr& doc,
        double densityGPerCm3,
        gsl::span<const TreeNodeId> filterNodeIds
    )
{
    BomTable table;
    table.densityGPerCm3 = std::max(0., densityGPerCm3);
    if (!doc)
        return table;

    const Tree<TDF_Label>& modelTree = doc->modelTree();
    std::vector<TreeNodeId> roots;
    if (!filterNodeIds.empty()) {
        std::unordered_set<TreeNodeId> selectedSet(filterNodeIds.begin(), filterNodeIds.end());
        std::unordered_set<TreeNodeId> visited;
        for (TreeNodeId id : filterNodeIds) {
            if (id == 0 || !visited.insert(id).second)
                continue;

            bool hasSelectedAnc = false;
            for (TreeNodeId anc = modelTree.nodeParent(id); anc != 0; anc = modelTree.nodeParent(anc)) {
                if (selectedSet.count(anc) != 0) {
                    hasSelectedAnc = true;
                    break;
                }
            }
            if (!hasSelectedAnc)
                roots.push_back(id);
        }
    }
    else {
        for (TreeNodeId rootId : doc->allEntityNodeIds())
            roots.push_back(rootId);
    }

    // Group by prototype label entry (when available) or part name so identical instances aggregate cleanly
    std::map<std::string, size_t> keyToIndex;
    std::unordered_set<TreeNodeId> collectedEffectiveIds;

    for (TreeNodeId rootId : roots) {
        traverseTree(rootId, modelTree, [&](TreeNodeId id) {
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

            TDF_Label protoLabel;
            const std::string partName = resolveBomPartName(doc, effectiveNodeId, &protoLabel);
            const std::string protoEntry = !protoLabel.IsNull()
                ? to_stdString(CafUtils::labelTag(protoLabel))
                : std::string{};
            const std::string groupKey = partName + "\x1f" + protoEntry;

            auto it = keyToIndex.find(groupKey);
            if (it == keyToIndex.end()) {
                BomEntry entry;
                entry.partName = partName;
                entry.quantity = 1;
                entry.nodeIds.push_back(effectiveNodeId);

                // Compute dimensions & volume in prototype local frame (unrotated) when possible
                TopoDS_Shape metricShape;
                if (!protoLabel.IsNull() && XCaf::isShape(protoLabel))
                    metricShape = XCaf::shape(protoLabel);
                if (metricShape.IsNull())
                    metricShape = worldShape;

                computeEntryMetrics(metricShape, table.densityGPerCm3, entry);
                keyToIndex[groupKey] = table.entries.size();
                table.entries.push_back(std::move(entry));
            }
            else {
                BomEntry& entry = table.entries[it->second];
                ++entry.quantity;
                entry.nodeIds.push_back(effectiveNodeId);
            }
        });
    }

    // Finalize totals and sort by quantity desc, then name asc
    for (BomEntry& entry : table.entries) {
        entry.totalMassG = entry.unitMassG * entry.quantity;
        table.totalInstances += entry.quantity;
        table.totalVolumeCm3 += entry.unitVolumeCm3 * entry.quantity;
        table.totalMassG += entry.totalMassG;
    }
    table.totalUniqueParts = static_cast<int>(table.entries.size());

    std::sort(table.entries.begin(), table.entries.end(), [](const BomEntry& a, const BomEntry& b) {
        if (a.partName != b.partName)
            return a.partName < b.partName;
        return a.quantity > b.quantity;
    });

    return table;
}

BomTable BomExporter::rescaleDensity(const BomTable& table, double newDensityGPerCm3)
{
    BomTable out = table;
    out.densityGPerCm3 = std::max(0., newDensityGPerCm3);
    out.totalMassG = 0.;
    for (BomEntry& entry : out.entries) {
        entry.unitMassG = entry.unitVolumeCm3 * out.densityGPerCm3;
        entry.totalMassG = entry.unitMassG * entry.quantity;
        out.totalMassG += entry.totalMassG;
    }
    return out;
}

std::string BomExporter::toCsvUtf8(const BomTable& table, bool includeUtf8Bom)
{
    std::string out;
    if (includeUtf8Bom)
        out.append("\xEF\xBB\xBF", 3);

    out += "Item,Part Name,Qty,Length X (mm),Width Y (mm),Height Z (mm),Unit Volume (cm3),Unit Mass (g),Total Mass (g)\r\n";
    for (size_t i = 0; i < table.entries.size(); ++i) {
        const BomEntry& e = table.entries[i];
        out += fmt::format(
            "{},{},{},{:.3f},{:.3f},{:.3f},{:.4f},{:.3f},{:.3f}\r\n",
            i + 1,
            csvEscape(e.partName),
            e.quantity,
            e.lengthXmm,
            e.lengthYmm,
            e.lengthZmm,
            e.unitVolumeCm3,
            e.unitMassG,
            e.totalMassG
        );
    }
    out += fmt::format(
        "TOTAL,{} unique part(s),{},,,,{:.4f},,{:.3f}\r\n",
        table.totalUniqueParts,
        table.totalInstances,
        table.totalVolumeCm3,
        table.totalMassG
    );
    return out;
}

std::string BomExporter::toMarkdown(const BomTable& table)
{
    std::string out;
    out += "| # | Part Name | Qty | Dimensions L × W × H (mm) | Unit Volume (cm³) | Unit Mass (g) | Total Mass (g) |\n";
    out += "| ---: | :--- | ---: | :--- | ---: | ---: | ---: |\n";
    for (size_t i = 0; i < table.entries.size(); ++i) {
        const BomEntry& e = table.entries[i];
        out += fmt::format(
            "| {} | {} | {} | {:.2f} × {:.2f} × {:.2f} | {:.3f} | {:.2f} | {:.2f} |\n",
            i + 1,
            mdEscape(e.partName),
            e.quantity,
            e.lengthXmm,
            e.lengthYmm,
            e.lengthZmm,
            e.unitVolumeCm3,
            e.unitMassG,
            e.totalMassG
        );
    }
    out += fmt::format(
        "| **Total** | **{} unique** | **{}** | — | **{:.3f}** | — | **{:.2f}** |\n",
        table.totalUniqueParts,
        table.totalInstances,
        table.totalVolumeCm3,
        table.totalMassG
    );
    return out;
}

} // namespace Mayo
