/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/document.h"
#include "../base/libtree.h"
#include "../base/quantity.h"

#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gsl/span>

namespace Mayo {

enum class MaterialPreset {
    Aluminum6061,      // 2.70 g/cm³
    StainlessSteel304, // 7.93 g/cm³
    Steel45,           // 7.85 g/cm³
    PLA,               // 1.24 g/cm³
    PETG,              // 1.27 g/cm³
    CarbonPlate,       // 1.60 g/cm³
    Custom
};

struct MassPropertiesResult {
    bool isValid = false;
    bool hasSolidVolume = false;
    gp_Pnt bndMin;
    gp_Pnt bndMax;
    QuantityLength lengthX = 0. * Quantity_Millimeter;
    QuantityLength lengthY = 0. * Quantity_Millimeter;
    QuantityLength lengthZ = 0. * Quantity_Millimeter;
    QuantityVolume volume = 0. * Quantity_CubicMillimeter;
    QuantityArea surfaceArea = 0. * Quantity_SquareMillimeter;
    QuantityDensity density = 0. * Quantity_GramPerCubicCentimeter;
    QuantityMass mass = 0. * Quantity_Kilogram;
    gp_Pnt centroid;
    // Centroidal inertia tensor in g·mm² (multiply by 1e-9 for kg·m²)
    double ixx = 0., iyy = 0., izz = 0., ixy = 0., ixz = 0., iyz = 0.;
    // Unit-density centroidal inertia tensor in mm^5 (independent of density)
    double unitIxx = 0., unitIyy = 0., unitIzz = 0., unitIxy = 0., unitIxz = 0., unitIyz = 0.;
};

struct BRepMassProperties {
    static double presetDensityGPerCm3(MaterialPreset preset);
    static TopoDS_Shape worldShapeForNode(const DocumentPtr& doc, TreeNodeId nodeId);
    static TopoDS_Shape worldShapeForNodes(const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds);
    static MassPropertiesResult compute(const TopoDS_Shape& worldShape, double densityGPerCm3);
    static MassPropertiesResult computeForNodes(
        const DocumentPtr& doc, gsl::span<const TreeNodeId> nodeIds, double densityGPerCm3
    );
    static MassPropertiesResult rescaleDensity(const MassPropertiesResult& baseResult, double newDensityGPerCm3);
};

} // namespace Mayo
