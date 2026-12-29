/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "app_module_properties.h"
#include "app_module.h"

#include "../base/io_reader.h"
#include "../base/io_writer.h"
#include "../base/io_system.h"
#include "../base/settings.h"
#include "../base/unit_system.h"
#include "../graphics/graphics_mesh_object_driver.h"
#include "../qtcommon/qstring_conv.h"

#include <fmt/format.h>

namespace Mayo {

namespace {

const Enumeration& cornerEnumeration()
{
    static const Enumeration corners = {
        { Aspect_TOTP_LEFT_UPPER, AppModuleProperties::textId("TopLeft") },
        { Aspect_TOTP_RIGHT_UPPER, AppModuleProperties::textId("TopRight") },
        { Aspect_TOTP_LEFT_LOWER, AppModuleProperties::textId("BottomLeft") },
        { Aspect_TOTP_RIGHT_LOWER, AppModuleProperties::textId("BottomRight") }
    };
    return corners;
}

} // namespace

AppModuleProperties::AppModuleProperties(Settings* settings)
    : PropertyGroup(settings),
      groupId_system(settings->addGroup(textId("system"))),
      groupId_application(settings->addGroup(textId("application"))),
      groupId_meshing(settings->addGroup(textId("meshing"))),
      groupId_graphics(settings->addGroup(textId("graphics"))),
      groupId_import(settings->addGroup(textId("import"))),
      groupId_export(settings->addGroup(textId("export"))),
      groupId_shortcuts(settings->addGroup(textId("shortcuts"))),
      groupId_externalTools(settings->addGroup(textId("externalTools"))),
      language(this, textId("language"), &AppModule::languages()),
      viewCubeCorner(this, textId("viewCubeCorner"), &cornerEnumeration()),
      m_settings(settings)
{
    const auto sectionId_systemUnits = settings->addSection(groupId_system, textId("units"));
    const auto sectionId_graphicsClipPlanes = settings->addSection(groupId_graphics, textId("clipPlanes"));
    const auto sectionId_graphicsMeshDefaults = settings->addSection(groupId_graphics, textId("meshDefaults"));

    this->retranslate();

    // System
    // -- Units
    settings->addSetting(&this->unitSystemSchema, sectionId_systemUnits);
    settings->addSetting(&this->unitSystemDecimals, sectionId_systemUnits);
    this->unitSystemDecimals.setRange(1, 99);
    this->unitSystemDecimals.setSingleStep(1);
    this->unitSystemDecimals.setConstraintsEnabled(true);

    // Application
    this->actionOnDocumentFileChange.mutableEnumeration().changeTrContext(AppModuleProperties::textIdContext());
    settings->addSetting(&this->language, groupId_application);
    settings->addSetting(&this->recentFiles, groupId_application);
    settings->addSetting(&this->lastOpenDir, groupId_application);
    settings->addSetting(&this->lastSelectedFormatFilter, groupId_application);
    settings->addSetting(&this->actionOnDocumentFileChange, groupId_application);
    settings->addSetting(&this->linkWithDocumentSelector, groupId_application);
    settings->addSetting(&this->forceOpenGlFallbackWidget, groupId_application);
    settings->addSetting(&this->appUiState, groupId_application);
    this->recentFiles.setUserVisible(false);
    this->lastOpenDir.setUserVisible(false);
    this->lastSelectedFormatFilter.setUserVisible(false);
    this->appUiState.setUserVisible(false);

    // Meshing
    this->meshingQuality.mutableEnumeration().changeTrContext(AppModuleProperties::textIdContext());
    settings->addSetting(&this->meshingQuality, groupId_meshing);
    settings->addSetting(&this->meshingChordalDeflection, groupId_meshing);
    settings->addSetting(&this->meshingAngularDeflection, groupId_meshing);
    settings->addSetting(&this->meshingRelative, groupId_meshing);

    // Graphics
    this->screenshotBackground.mutableEnumeration().changeTrContext(AppModuleProperties::textIdContext());
    this->mouseGestureDirections.mutableEnumeration().changeTrContext(AppModuleProperties::textIdContext());
    settings->addSetting(&this->navigationStyle, groupId_graphics);
    settings->addSetting(&this->viewCubeCorner, groupId_graphics);
    settings->addSetting(&this->defaultShowOriginTrihedron, groupId_graphics);
    settings->addSetting(&this->instantZoomFactor, groupId_graphics);
    settings->addSetting(&this->turnViewAngleIncrement, groupId_graphics);
    settings->addSetting(&this->invertWheelZoom, groupId_graphics);
    settings->addSetting(&this->zoomToCursor, groupId_graphics);
    settings->addSetting(&this->rotationDamping, groupId_graphics);
    this->rotationDamping.setRange(0.0, 0.95);
    this->rotationDamping.setSingleStep(0.05);
    this->rotationDamping.setConstraintsEnabled(true);
    settings->addSetting(&this->screenshotBackground, groupId_graphics);
    settings->addSetting(&this->pbrShading, groupId_graphics);
    settings->addSetting(&this->dynamicRotationLod, groupId_graphics);
    settings->addSetting(&this->mouseGesturesEnabled, groupId_graphics);
    settings->addSetting(&this->mouseGestureDirections, groupId_graphics);
    // -- Clip planes
    settings->addSetting(&this->clipPlanesCappingOn, sectionId_graphicsClipPlanes);
    settings->addSetting(&this->clipPlanesCappingHatchOn, sectionId_graphicsClipPlanes);
    // -- Mesh defaults
    settings->addSetting(&this->meshDefaultsColor, sectionId_graphicsMeshDefaults);
    settings->addSetting(&this->meshDefaultsEdgeColor, sectionId_graphicsMeshDefaults);
    settings->addSetting(&this->meshDefaultsMaterial, sectionId_graphicsMeshDefaults);
    settings->addSetting(&this->meshDefaultsShowEdges, sectionId_graphicsMeshDefaults);
    settings->addSetting(&this->meshDefaultsShowNodes, sectionId_graphicsMeshDefaults);

    // Import
    settings->addSetting(&this->autoExpandCompoundToAssembly, groupId_import);

    // Shortcuts
    this->shortcutPreset.mutableEnumeration().changeTrContext(AppModuleProperties::textIdContext());
    settings->addSetting(&this->shortcutPreset, groupId_shortcuts);
    settings->addSetting(&this->shortcutMeasure, groupId_shortcuts);
    settings->addSetting(&this->shortcutToggleVisibility, groupId_shortcuts);
    settings->addSetting(&this->shortcutShowAllHidden, groupId_shortcuts);
    settings->addSetting(&this->shortcutDisplayShadedWithEdges, groupId_shortcuts);
    settings->addSetting(&this->shortcutDisplayWireframe, groupId_shortcuts);
    settings->addSetting(&this->shortcutToggleSection, groupId_shortcuts);
    settings->addSetting(&this->shortcutNormalTo, groupId_shortcuts);
    settings->addSetting(&this->shortcutFitAll, groupId_shortcuts);
    settings->addSetting(&this->shortcutCopyScreenshot, groupId_shortcuts);
    settings->addSetting(&this->shortcutCommandPalette, groupId_shortcuts);

    // External Tools
    settings->addSetting(&this->solidWorksExePath, groupId_externalTools);
    settings->addSetting(&this->bambuStudioExePath, groupId_externalTools);

    // Register reset functions
    settings->addResetFunction(sectionId_systemUnits, [this]{
        this->unitSystemDecimals.setValue(2);
        this->unitSystemSchema.setValue(UnitSystem::SI);
    });
    settings->addResetFunction(groupId_application, [this]{
        const std::string defaultLang = to_stdString(AppModule::defaultLanguageCode());
        this->language.setValue(AppModule::languages().findValueByName(defaultLang));
        this->recentFiles.setValue({});
        this->lastOpenDir.setValue({});
        this->lastSelectedFormatFilter.setValue({});
        this->actionOnDocumentFileChange.setValue(ActionOnDocumentFileChange::ReloadSilently);
        this->linkWithDocumentSelector.setValue(true);
        this->appUiState.setValue({});
        this->forceOpenGlFallbackWidget.setValue(false);
    });
    settings->addResetFunction(groupId_graphics, [this]{
        this->navigationStyle.setValue(View3dNavigationStyle::SolidWorks);
        this->viewCubeCorner.setValue(Aspect_TOTP_LEFT_LOWER);
        this->defaultShowOriginTrihedron.setValue(true);
        this->instantZoomFactor.setValue(5.);
        this->turnViewAngleIncrement.setQuantity(5 * Quantity_Degree);
        this->invertWheelZoom.setValue(false);
        this->zoomToCursor.setValue(false);
        this->rotationDamping.setValue(0.0);
        this->screenshotBackground.setValue(ScreenshotBackground::White);
        this->pbrShading.setValue(false);
        this->dynamicRotationLod.setValue(true);
        this->mouseGesturesEnabled.setValue(true);
        this->mouseGestureDirections.setValue(MouseGestureDirections::Four);
    });
    settings->addResetFunction(groupId_meshing, [this]{
        this->meshingQuality.setValue(BRepMeshQuality::Normal);
        this->meshingChordalDeflection.setQuantity(1 * Quantity_Millimeter);
        this->meshingAngularDeflection.setQuantity(20 * Quantity_Degree);
        this->meshingRelative.setValue(false);
    });
    settings->addResetFunction(sectionId_graphicsClipPlanes, [this]{
        this->clipPlanesCappingOn.setValue(true);
        this->clipPlanesCappingHatchOn.setValue(true);
    });
    settings->addResetFunction(sectionId_graphicsMeshDefaults, [this]{
        const GraphicsMeshObjectDriver::DefaultValues meshDefaults;
        this->meshDefaultsColor.setValue(meshDefaults.color);
        this->meshDefaultsEdgeColor.setValue(meshDefaults.edgeColor);
        this->meshDefaultsMaterial.setValue(meshDefaults.material);
        this->meshDefaultsShowEdges.setValue(meshDefaults.showEdges);
        this->meshDefaultsShowNodes.setValue(meshDefaults.showNodes);
    });
    settings->addResetFunction(groupId_import, [this]{
        this->autoExpandCompoundToAssembly.setValue(true);
    });
    settings->addResetFunction(groupId_shortcuts, [this]{
        this->applyShortcutPreset(ShortcutPreset::Solidworks2Mayo);
    });
    settings->addResetFunction(groupId_externalTools, [this]{
        this->solidWorksExePath.setValue({});
        this->bambuStudioExePath.setValue({});
    });
}

void AppModuleProperties::IO_bindParameters(const IO::System* ioSystem)
{
    // Import
    for (IO::Format format : ioSystem->readerFormats()) {
        auto sectionId_format = m_settings->addSection(groupId_import, IO::formatIdentifier(format));
        const IO::FactoryReader* factory = ioSystem->findFactoryReader(format);
        std::unique_ptr<PropertyGroup> ptrGroup = factory->createProperties(format, m_settings);
        if (ptrGroup) {
            for (Property* property : ptrGroup->properties())
                m_settings->addSetting(property, sectionId_format);

            PropertyGroup* rawPtrGroup = ptrGroup.get();
            m_settings->addResetFunction(sectionId_format, [=]{ rawPtrGroup->restoreDefaults(); });
            m_mapFormatReaderParameters.insert({ format, rawPtrGroup });
            m_vecPtrPropertyGroup.push_back(std::move(ptrGroup));
        }
    }

    // Export
    for (IO::Format format : ioSystem->writerFormats()) {
        auto sectionId_format = m_settings->addSection(groupId_export, IO::formatIdentifier(format));
        const IO::FactoryWriter* factory = ioSystem->findFactoryWriter(format);
        std::unique_ptr<PropertyGroup> ptrGroup = factory->createProperties(format, m_settings);
        if (ptrGroup) {
            for (Property* property : ptrGroup->properties())
                m_settings->addSetting(property, sectionId_format);

            PropertyGroup* rawPtrGroup = ptrGroup.get();
            m_settings->addResetFunction(sectionId_format, [=]{ rawPtrGroup->restoreDefaults(); });
            m_mapFormatWriterParameters.insert({ format, ptrGroup.get() });
            m_vecPtrPropertyGroup.push_back(std::move(ptrGroup));
        }
    }
}

void AppModuleProperties::retranslate()
{
    // System
    this->unitSystemSchema.mutableEnumeration().changeTrContext(AppModuleProperties::textIdContext());

    // Application
    this->language.setDescription(
        textIdTr("Language used for the application. Change will take effect after application restart")
    );
    const auto& enumActionOnDocumentFileChange = this->actionOnDocumentFileChange.enumeration();
    this->actionOnDocumentFileChange.setDescription(
        fmt::format(textIdTr("Action to be done after some opened document file is changed(modified) externally\n\n"
                             "Select options `{0}` or `{1}` so the application monitors changes made to opened files\n\n"
                             "When such a change is detected then the application proposes to reload(open again) the document\n\n"
                             "Select `{1}` to automatically reload documents without any user interaction"
                             ),
                    enumActionOnDocumentFileChange.findItemByValue(ActionOnDocumentFileChange::ReloadIfUserConfirm)->name.tr(),
                    enumActionOnDocumentFileChange.findItemByValue(ActionOnDocumentFileChange::ReloadSilently)->name.tr()
    ));
    this->linkWithDocumentSelector.setDescription(
        textIdTr("In case where multiple documents are opened, make sure the document displayed in "
                 "the 3D view corresponds to what is selected in the model tree")
    );
    this->forceOpenGlFallbackWidget.setDescription(
        textIdTr("Force usage of the fallback Qt widget to display OpenGL graphics.\n\n"
                 "When `OFF` the application will try to use OpenGL framebuffer for rendering, "
                 "this allows to display overlay widgets(eg measure tools panel) with translucid "
                 "background. "
                 "However using OpenGL framebuffer might cause troubles for some users(eg empty "
                 "3D window) especially on macOS.\n\n"
                 "When `ON` the application will use a regular Qt widget for rendering which "
                 "proved to be more supported.\n\n"
                 "This option is applicable when OpenCascade ≥ 7.6 version. "
                 "Change will take effect after application restart")
    );

    // Meshing
    this->meshingQuality.setDescription(
        textIdTr("Controls precision of the mesh to be computed from the BRep shape")
    );
    this->meshingChordalDeflection.setDescription(
        textIdTr("For the tessellation of faces the chordal deflection limits the distance between "
                 "a curve and its tessellation")
    );
    this->meshingAngularDeflection.setDescription(
        textIdTr("For the tessellation of faces the angular deflection limits the angle between "
                 "subsequent segments in a polyline")
    );
    this->meshingRelative.setDescription(
        textIdTr("Relative computation of edge tolerance\n\n"
                 "If activated, deflection used for the polygonalisation of each edge will be "
                 "`ChordalDeflection` &#215; `SizeOfEdge`. The deflection used for the faces will be "
                 "the maximum deflection of their edges.")
    );

    // Graphics
    [[maybe_unused]] const auto idBgWhite = textId("White");
    [[maybe_unused]] const auto idBgTransparent = textId("Transparent");
    [[maybe_unused]] const auto idGestureFour = textId("Four");
    [[maybe_unused]] const auto idGestureEight = textId("Eight");
    this->navigationStyle.setDescription(
        textIdTr("3D view manipulation shortcuts configuration to mimic other common CAD applications")
    );
    this->turnViewAngleIncrement.setDescription(
        textIdTr("Angle increment used to turn(rotate) the 3D view around the normal of the view plane(Z axis frame reference)")
    );
    this->viewCubeCorner.setDescription(textIdTr("Corner where 3D view cube is located"));
    this->invertWheelZoom.setDescription(
        textIdTr("Invert mouse wheel zoom direction in the 3D viewport")
    );
    this->zoomToCursor.setDescription(
        textIdTr("Zoom towards the 3D point under the mouse cursor instead of the viewport center")
    );
    this->rotationDamping.setDescription(
        textIdTr("Rotation inertia damping factor in [0.0, 0.95] (0 = immediate stop, higher = smoother decay)")
    );
    this->screenshotBackground.setDescription(
        textIdTr("Background used when copying a clean UI-free 3D viewport screenshot to the clipboard")
    );
    this->pbrShading.setDescription(
        textIdTr("Use physically-based rendering (PBR) metallic-roughness shading in the 3D viewport")
    );
    this->dynamicRotationLod.setDescription(
        textIdTr("Temporarily disable anti-aliasing during 3D rotation, pan, and zoom on large assemblies to keep frame rates smooth")
    );
    this->mouseGesturesEnabled.setDescription(
        textIdTr("Enable SolidWorks-style right-mouse-drag radial gesture wheel in the 3D viewport")
    );
    this->mouseGestureDirections.setDescription(
        textIdTr("Number of directional commands on the right-mouse gesture wheel (4 or 8 directions)")
    );

    // -- Graphics/ClipPlanes
    this->defaultShowOriginTrihedron.setDescription(
        textIdTr("Show or hide by default the trihedron centered at world origin. "
                 "This doesn't affect 3D view of currently opened documents")
    );
    this->clipPlanesCappingOn.setDescription(
        textIdTr("Enable capping of currently clipped graphics")
    );
    this->clipPlanesCappingHatchOn.setDescription(
        textIdTr("Enable capping hatch texture of currently clipped graphics")
    );

    // Import
    this->autoExpandCompoundToAssembly.setDescription(
        textIdTr("Automatically expand compound shapes to assemblies. For some input models this "
                 "allows 3D exploding")
    );

    // Shortcuts
    [[maybe_unused]] const auto idPresetSw2Mayo = textId("Solidworks2Mayo");
    [[maybe_unused]] const auto idPresetStdSw = textId("StandardSolidWorks");
    [[maybe_unused]] const auto idPresetCustom = textId("Custom");
    this->shortcutPreset.setDescription(
        textIdTr("Keyboard shortcut preset. Choosing a preset fills the bindings below; editing any key switches to Custom")
    );
    this->shortcutMeasure.setDescription(
        textIdTr("Shortcut to toggle the Measure panel (Qt key sequence format, e.g. Ctrl+F, M)")
    );
    this->shortcutToggleVisibility.setDescription(
        textIdTr("Shortcut to hide/show selected parts (e.g. H)")
    );
    this->shortcutShowAllHidden.setDescription(
        textIdTr("Shortcut to show all hidden parts and exit isolate mode (e.g. Shift+H)")
    );
    this->shortcutDisplayShadedWithEdges.setDescription(
        textIdTr("Shortcut to switch display mode to Shaded with Edges (e.g. X)")
    );
    this->shortcutDisplayWireframe.setDescription(
        textIdTr("Shortcut to switch display mode to Wireframe (e.g. Z)")
    );
    this->shortcutToggleSection.setDescription(
        textIdTr("Shortcut to toggle section view or section by selected planar face (e.g. S)")
    );
    this->shortcutNormalTo.setDescription(
        textIdTr("Shortcut for Normal To selected face or nearest orthogonal view (e.g. Space, Ctrl+8)")
    );
    this->shortcutFitAll.setDescription(
        textIdTr("Optional keyboard shortcut for Fit All (e.g. F; leave empty to use middle-mouse double-click only)")
    );
    this->shortcutCopyScreenshot.setDescription(
        textIdTr("Shortcut to copy a clean UI-free 3D viewport screenshot to clipboard (e.g. Ctrl+Shift+C)")
    );
    this->shortcutCommandPalette.setDescription(
        textIdTr("Shortcut to open the quick Command & Part Palette (e.g. Ctrl+K)")
    );

    // External Tools
    this->solidWorksExePath.setDescription(
        textIdTr("Path to SolidWorks executable (SLDWORKS.exe). Leave empty for automatic detection")
    );
    this->bambuStudioExePath.setDescription(
        textIdTr("Path to Bambu Studio executable (bambu-studio.exe). Leave empty for automatic detection")
    );
}

void AppModuleProperties::onPropertyChanged(Property* prop)
{
    if (prop == &this->meshDefaultsColor
        || prop == &this->meshDefaultsEdgeColor
        || prop == &this->meshDefaultsMaterial
        || prop == &this->meshDefaultsShowEdges
        || prop == &this->meshDefaultsShowNodes
       )
    {
        auto values = GraphicsMeshObjectDriver::defaultValues();
        values.color = this->meshDefaultsColor.value();
        values.edgeColor = this->meshDefaultsEdgeColor.value();
        values.material = static_cast<Graphic3d_NameOfMaterial>(this->meshDefaultsMaterial.value());
        values.showEdges = this->meshDefaultsShowEdges.value();
        values.showNodes = this->meshDefaultsShowNodes.value();
        GraphicsMeshObjectDriver::setDefaultValues(values);
    }
    else if (prop == &this->meshingQuality) {
        const bool isUserDefined = this->meshingQuality.value() == BRepMeshQuality::UserDefined;
        this->meshingChordalDeflection.setEnabled(isUserDefined);
        this->meshingAngularDeflection.setEnabled(isUserDefined);
        this->meshingRelative.setEnabled(isUserDefined);
    }
    else if (prop == &this->mouseGesturesEnabled) {
        this->mouseGestureDirections.setEnabled(this->mouseGesturesEnabled.value());
    }
    else if (!m_updatingShortcuts && prop == &this->shortcutPreset) {
        const ShortcutPreset preset = this->shortcutPreset.value();
        if (preset == ShortcutPreset::Solidworks2Mayo || preset == ShortcutPreset::StandardSolidWorks)
            this->applyShortcutPreset(preset);
    }
    else if (!m_updatingShortcuts && (
        prop == &this->shortcutMeasure
        || prop == &this->shortcutToggleVisibility
        || prop == &this->shortcutShowAllHidden
        || prop == &this->shortcutDisplayShadedWithEdges
        || prop == &this->shortcutDisplayWireframe
        || prop == &this->shortcutToggleSection
        || prop == &this->shortcutNormalTo
        || prop == &this->shortcutFitAll
        || prop == &this->shortcutCopyScreenshot
        || prop == &this->shortcutCommandPalette))
    {
        if (this->shortcutPreset.value() != ShortcutPreset::Custom) {
            m_updatingShortcuts = true;
            this->shortcutPreset.setValue(ShortcutPreset::Custom);
            m_updatingShortcuts = false;
        }
    }

    PropertyGroup::onPropertyChanged(prop);
}

void AppModuleProperties::applyShortcutPreset(ShortcutPreset preset)
{
    m_updatingShortcuts = true;
    this->shortcutPreset.setValue(preset);
    if (preset == ShortcutPreset::StandardSolidWorks) {
        this->shortcutMeasure.setValue("M");
        this->shortcutToggleVisibility.setValue("H");
        this->shortcutShowAllHidden.setValue("Shift+H");
        this->shortcutDisplayShadedWithEdges.setValue("X");
        this->shortcutDisplayWireframe.setValue("Z");
        this->shortcutToggleSection.setValue("S");
        this->shortcutNormalTo.setValue("Ctrl+8");
        this->shortcutFitAll.setValue("F");
        this->shortcutCopyScreenshot.setValue("Ctrl+Shift+C");
        this->shortcutCommandPalette.setValue("Ctrl+K");
    }
    else {
        this->shortcutMeasure.setValue("Ctrl+F");
        this->shortcutToggleVisibility.setValue("H");
        this->shortcutShowAllHidden.setValue("Shift+H");
        this->shortcutDisplayShadedWithEdges.setValue("X");
        this->shortcutDisplayWireframe.setValue("Z");
        this->shortcutToggleSection.setValue("S");
        this->shortcutNormalTo.setValue("Space");
        this->shortcutFitAll.setValue("");
        this->shortcutCopyScreenshot.setValue("Ctrl+Shift+C");
        this->shortcutCommandPalette.setValue("Ctrl+K");
    }
    m_updatingShortcuts = false;
}

Aspect_TypeOfTriedronPosition AppModuleProperties::graphicsViewCubeCornerValue() const
{
    return static_cast<Aspect_TypeOfTriedronPosition>(this->viewCubeCorner.value());
}

} // namespace Mayo
