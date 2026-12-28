/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "measure_mass_properties.h"

#include "../base/brep_utils.h"
#include "../base/geom_utils.h"
#include "../base/xcaf.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Precision.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Mat.hxx>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace Mayo {

double BRepMassProperties::presetDensityGPerCm3(MaterialPreset preset)
{
    switch (preset) {
    case MaterialPreset::Aluminum6061:      return 2.70;
    case MaterialPreset::StainlessSteel304: return 7.93;
    case MaterialPreset::Steel45:           return 7.85;
    case MaterialPreset::PLA:               return 1.24;
    case MaterialPreset::PETG:              return 1.27;
    case MaterialPreset::CarbonPlate:       return 1.60;
    case MaterialPreset::Custom:            return 0.;
    }
    return 0.;
}

TopoDS_Shape BRepMassProperties::worldShapeForNode(const DocumentPtr& doc, TreeNodeId nodeId)
{
    if (!doc || nodeId == 0)
        return {};

    const TDF_Label nodeLabel = doc->modelTreeNodeLabel(nodeId);
    if (nodeLabel.IsNull() || !XCaf::isShape(nodeLabel))
        return {};

    const TDF_Label shapeLabel = XCaf::isShapeReference(nodeLabel) ?
        XCaf::shapeReferred(nodeLabel) :
        nodeLabel;
    if (shapeLabel.IsNull())
        return {};

    TopoDS_Shape shape = XCaf::shape(shapeLabel);
    if (shape.IsNull())
        return {};

    const TopLoc_Location worldLoc = XCaf::shapeAbsoluteLocation(doc->modelTree(), nodeId);
    if (!worldLoc.IsIdentity()) {
        if (GeomUtils::hasScaling(worldLoc.Transformation()))
            shape = BRepBuilderAPI_Transform(shape, worldLoc.Transformation(), true/*copy*/).Shape();
        else
            shape = shape.Moved(worldLoc);
    }

    return shape;
}

TopoDS_Shape BRepMassProperties::worldShapeForNodes(const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds)
{
    if (!doc || nodeIds.empty())
        return {};

    const Tree<TDF_Label>& modelTree = doc->modelTree();
    std::unordered_set<TreeNodeId> selectedSet;
    selectedSet.reserve(nodeIds.size());
    for (TreeNodeId id : nodeIds) {
        if (id != 0)
            selectedSet.insert(id);
    }

    std::unordered_set<TreeNodeId> visitedSet;
    visitedSet.reserve(selectedSet.size());

    TopoDS_Shape combinedShape;
    int shapeCount = 0;

    for (TreeNodeId nodeId : nodeIds) {
        if (nodeId == 0 || !visitedSet.insert(nodeId).second)
            continue;

        bool hasSelectedAncestor = false;
        for (TreeNodeId anc = modelTree.nodeParent(nodeId); anc != 0; anc = modelTree.nodeParent(anc)) {
            if (selectedSet.count(anc) != 0) {
                hasSelectedAncestor = true;
                break;
            }
        }

        if (hasSelectedAncestor)
            continue;

        const TopoDS_Shape nodeShape = BRepMassProperties::worldShapeForNode(doc, nodeId);
        if (nodeShape.IsNull())
            continue;

        if (shapeCount == 0) {
            combinedShape = nodeShape;
        }
        else {
            if (shapeCount == 1) {
                TopoDS_Shape compound = BRepUtils::makeEmptyCompound();
                BRepUtils::addShape(&compound, combinedShape);
                combinedShape = compound;
            }
            BRepUtils::addShape(&combinedShape, nodeShape);
        }
        ++shapeCount;
    }

    return combinedShape;
}

MassPropertiesResult BRepMassProperties::compute(const TopoDS_Shape& worldShape, double densityGPerCm3)
{
    MassPropertiesResult result;
    const double safeDensityGPerCm3 = std::max(0., densityGPerCm3);
    result.density = safeDensityGPerCm3 * Quantity_GramPerCubicCentimeter;

    if (worldShape.IsNull())
        return result;

    Bnd_Box bndBox;
    BRepBndLib::AddOptimal(worldShape, bndBox);
    if (bndBox.IsVoid())
        return result;

    result.isValid = true;
    result.bndMin = bndBox.CornerMin();
    result.bndMax = bndBox.CornerMax();
    result.lengthX = std::abs(result.bndMax.X() - result.bndMin.X()) * Quantity_Millimeter;
    result.lengthY = std::abs(result.bndMax.Y() - result.bndMin.Y()) * Quantity_Millimeter;
    result.lengthZ = std::abs(result.bndMax.Z() - result.bndMin.Z()) * Quantity_Millimeter;

    GProp_GProps surfProps;
    BRepGProp::SurfaceProperties(worldShape, surfProps);
    const double surfaceAreaMm2 = std::max(0., surfProps.Mass());
    result.surfaceArea = surfaceAreaMm2 * Quantity_SquareMillimeter;

    bool hasSolid = false;
    {
        TopExp_Explorer expl(worldShape, TopAbs_SOLID);
        hasSolid = expl.More();
    }

    if (!hasSolid) {
        result.hasSolidVolume = false;
        result.volume = 0. * Quantity_CubicMillimeter;
        result.mass = 0. * Quantity_Kilogram;
        result.centroid = surfProps.CentreOfMass();
        return result;
    }

    GProp_GProps volProps;
    BRepGProp::VolumeProperties(worldShape, volProps);
    const double volumeMm3 = volProps.Mass();
    if (volumeMm3 <= Precision::Confusion()) {
        result.hasSolidVolume = false;
        result.volume = 0. * Quantity_CubicMillimeter;
        result.mass = 0. * Quantity_Kilogram;
        result.centroid = surfProps.CentreOfMass();
        return result;
    }

    result.hasSolidVolume = true;
    result.volume = volumeMm3 * Quantity_CubicMillimeter;
    result.centroid = volProps.CentreOfMass();

    // Convert density from g/cm³ to g/mm³ (= g/cm³ * 1e-3)
    const double densityGPerMm3 = safeDensityGPerCm3 * 1e-3;
    const double massGrams = volumeMm3 * densityGPerMm3;
    result.mass = (massGrams * 1e-3) * Quantity_Kilogram;

    // MatrixOfInertia() returns centroidal inertia tensor in mm^5 for unit density
    const gp_Mat inertiaMat = volProps.MatrixOfInertia();
    result.unitIxx = inertiaMat(1, 1);
    result.unitIyy = inertiaMat(2, 2);
    result.unitIzz = inertiaMat(3, 3);
    result.unitIxy = inertiaMat(1, 2);
    result.unitIxz = inertiaMat(1, 3);
    result.unitIyz = inertiaMat(2, 3);
    result.ixx = result.unitIxx * densityGPerMm3;
    result.iyy = result.unitIyy * densityGPerMm3;
    result.izz = result.unitIzz * densityGPerMm3;
    result.ixy = result.unitIxy * densityGPerMm3;
    result.ixz = result.unitIxz * densityGPerMm3;
    result.iyz = result.unitIyz * densityGPerMm3;

    return result;
}

MassPropertiesResult BRepMassProperties::computeForNodes(
        const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds, double densityGPerCm3
    )
{
    return BRepMassProperties::compute(BRepMassProperties::worldShapeForNodes(doc, nodeIds), densityGPerCm3);
}

MassPropertiesResult BRepMassProperties::rescaleDensity(const MassPropertiesResult& baseResult, double newDensityGPerCm3)
{
    MassPropertiesResult res = baseResult;
    const double safeDensityGPerCm3 = std::max(0., newDensityGPerCm3);
    res.density = safeDensityGPerCm3 * Quantity_GramPerCubicCentimeter;

    if (!res.isValid || !res.hasSolidVolume) {
        res.mass = 0. * Quantity_Kilogram;
        res.ixx = res.iyy = res.izz = res.ixy = res.ixz = res.iyz = 0.;
        return res;
    }

    const double volumeMm3 = res.volume / Quantity_CubicMillimeter;
    const double densityGPerMm3 = safeDensityGPerCm3 * 1e-3;
    const double massGrams = volumeMm3 * densityGPerMm3;
    res.mass = (massGrams * 1e-3) * Quantity_Kilogram;

    const bool hasUnitInertia =
        res.unitIxx != 0. || res.unitIyy != 0. || res.unitIzz != 0.
        || res.unitIxy != 0. || res.unitIxz != 0. || res.unitIyz != 0.;
    if (hasUnitInertia) {
        res.ixx = res.unitIxx * densityGPerMm3;
        res.iyy = res.unitIyy * densityGPerMm3;
        res.izz = res.unitIzz * densityGPerMm3;
        res.ixy = res.unitIxy * densityGPerMm3;
        res.ixz = res.unitIxz * densityGPerMm3;
        res.iyz = res.unitIyz * densityGPerMm3;
    }
    else {
        const double oldDensityGPerCm3 = baseResult.density / Quantity_GramPerCubicCentimeter;
        if (oldDensityGPerCm3 > 0.) {
            const double ratio = safeDensityGPerCm3 / oldDensityGPerCm3;
            res.ixx *= ratio;
            res.iyy *= ratio;
            res.izz *= ratio;
            res.ixy *= ratio;
            res.ixz *= ratio;
            res.iyz *= ratio;
        }
        else {
            res.ixx = res.iyy = res.izz = res.ixy = res.ixz = res.iyz = 0.;
        }
    }

    return res;
}

} // namespace Mayo
