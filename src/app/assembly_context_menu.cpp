/****************************************************************************
** Copyright (c) 2026, Mayo Contributors
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "assembly_context_menu.h"

#include "theme.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QKeySequence>
#include <QtWidgets/QAction>
#include <QtWidgets/QMenu>

namespace Mayo {

namespace {

class AssemblyContextMenuI18N {
    Q_DECLARE_TR_FUNCTIONS(Mayo::AssemblyContextMenuI18N)
};

} // namespace

QMenu* createAssemblyContextMenu(const AssemblyContextMenuActions& actions, QWidget* parent)
{
    auto* menu = new QMenu(parent);

    // Hide / Show (H)
    {
        const QString text = actions.anySelectedVisible
            ? AssemblyContextMenuI18N::tr("Hide")
            : AssemblyContextMenuI18N::tr("Show");
        const Theme::Icon icon = actions.anySelectedVisible
            ? Theme::Icon::VisibilityHideSelection
            : Theme::Icon::VisibilityShowSelection;
        QAction* actToggleVis = menu->addAction(mayoTheme()->icon(icon), text);
        actToggleVis->setShortcut(QKeySequence(Qt::Key_H));
        actToggleVis->setShortcutContext(Qt::WidgetShortcut);
        actToggleVis->setEnabled(actions.hasSelection && static_cast<bool>(actions.toggleVisibility));
        if (actions.toggleVisibility) {
            QObject::connect(actToggleVis, &QAction::triggered, menu, [fn = actions.toggleVisibility] {
                fn();
            });
        }
    }

    // Isolate
    {
        QAction* actIsolate = menu->addAction(
            mayoTheme()->icon(Theme::Icon::VisibilityShowSelectionOnly),
            AssemblyContextMenuI18N::tr("Isolate")
        );
        actIsolate->setEnabled(actions.hasSelection && static_cast<bool>(actions.isolateSelection));
        if (actions.isolateSelection) {
            QObject::connect(actIsolate, &QAction::triggered, menu, [fn = actions.isolateSelection] {
                fn();
            });
        }
    }

    // Exit Isolate (shown/enabled when isolate mode is active)
    if (actions.isIsolateActive) {
        QAction* actExitIsolate = menu->addAction(
            mayoTheme()->icon(Theme::Icon::VisibilityShowAll),
            AssemblyContextMenuI18N::tr("Exit Isolate")
        );
        actExitIsolate->setEnabled(static_cast<bool>(actions.exitIsolate));
        if (actions.exitIsolate) {
            QObject::connect(actExitIsolate, &QAction::triggered, menu, [fn = actions.exitIsolate] {
                fn();
            });
        }
    }

    // Transparency submenu
    {
        QMenu* subMenuTransp = menu->addMenu(AssemblyContextMenuI18N::tr("Transparency"));
        subMenuTransp->setEnabled(actions.hasSelection && static_cast<bool>(actions.setTransparency));
        struct TranspPreset {
            const char* label;
            double value;
        };
        const TranspPreset presets[] = {
            { QT_TRANSLATE_NOOP("Mayo::AssemblyContextMenuI18N", "Opaque (0%)"), 0.0 },
            { QT_TRANSLATE_NOOP("Mayo::AssemblyContextMenuI18N", "Light Transparent (25%)"), 0.25 },
            { QT_TRANSLATE_NOOP("Mayo::AssemblyContextMenuI18N", "Semi-Transparent (50%)"), 0.50 },
            { QT_TRANSLATE_NOOP("Mayo::AssemblyContextMenuI18N", "Heavy Transparent (75%)"), 0.75 },
        };
        for (const TranspPreset& preset : presets) {
            QAction* actPreset = subMenuTransp->addAction(AssemblyContextMenuI18N::tr(preset.label));
            if (actions.setTransparency) {
                const double val = preset.value;
                QObject::connect(actPreset, &QAction::triggered, menu, [fn = actions.setTransparency, val] {
                    fn(val);
                });
            }
        }
    }

    // Zoom to Selected
    {
        QAction* actZoom = menu->addAction(
            mayoTheme()->icon(Theme::Icon::Expand),
            AssemblyContextMenuI18N::tr("Zoom to Selected")
        );
        actZoom->setEnabled(actions.hasSelection && static_cast<bool>(actions.zoomToSelected));
        if (actions.zoomToSelected) {
            QObject::connect(actZoom, &QAction::triggered, menu, [fn = actions.zoomToSelected] {
                fn();
            });
        }
    }

    // Locate in Model Tree
    if (actions.locateInModelTree) {
        QAction* actLocate = menu->addAction(AssemblyContextMenuI18N::tr("Locate in Model Tree"));
        actLocate->setEnabled(actions.hasSelection);
        QObject::connect(actLocate, &QAction::triggered, menu, [fn = actions.locateInModelTree] {
            fn();
        });
    }

    // Show All Hidden (Shift+H)
    {
        QAction* actShowAll = menu->addAction(
            mayoTheme()->icon(Theme::Icon::VisibilityShowAll),
            AssemblyContextMenuI18N::tr("Show All Hidden")
        );
        actShowAll->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_H));
        actShowAll->setShortcutContext(Qt::WidgetShortcut);
        actShowAll->setEnabled((!actions.allDocumentVisible || actions.isIsolateActive)
                               && static_cast<bool>(actions.showAllHidden));
        if (actions.showAllHidden) {
            QObject::connect(actShowAll, &QAction::triggered, menu, [fn = actions.showAllHidden] {
                fn();
            });
        }
    }

    // Auto Color Parts
    {
        QAction* actAutoColor = menu->addAction(AssemblyContextMenuI18N::tr("Auto Color Parts"));
        actAutoColor->setCheckable(true);
        actAutoColor->setChecked(actions.isAutoPartColoringOn);
        actAutoColor->setEnabled(static_cast<bool>(actions.setAutoPartColoring));
        if (actions.setAutoPartColoring) {
            QObject::connect(actAutoColor, &QAction::toggled, menu, [fn = actions.setAutoPartColoring](bool on) {
                fn(on);
            });
        }
    }

    menu->addSeparator();

    // Section by Selected Face
    {
        QAction* actSection = menu->addAction(
            mayoTheme()->icon(Theme::Icon::ClipPlane),
            AssemblyContextMenuI18N::tr("Section by Selected Face")
        );
        actSection->setEnabled(actions.hasPlanarFaceSelected && static_cast<bool>(actions.sectionFromSelectedFace));
        if (actions.sectionFromSelectedFace) {
            QObject::connect(actSection, &QAction::triggered, menu, [fn = actions.sectionFromSelectedFace] {
                fn();
            });
        }
    }

    // Mass Properties...
    {
        QAction* actMass = menu->addAction(AssemblyContextMenuI18N::tr("Mass Properties..."));
        actMass->setEnabled(static_cast<bool>(actions.openMassProperties));
        if (actions.openMassProperties) {
            QObject::connect(actMass, &QAction::triggered, menu, [fn = actions.openMassProperties] {
                fn();
            });
        }
    }

    menu->addSeparator();

    // Open with SolidWorks
    {
        QAction* actSw = menu->addAction(AssemblyContextMenuI18N::tr("Open with SolidWorks"));
        actSw->setEnabled(static_cast<bool>(actions.openInSolidWorks));
        if (actions.openInSolidWorks) {
            QObject::connect(actSw, &QAction::triggered, menu, [fn = actions.openInSolidWorks] {
                fn();
            });
        }
    }

    // Export Part as STEP...
    {
        QAction* actStep = menu->addAction(
            mayoTheme()->icon(Theme::Icon::Export),
            AssemblyContextMenuI18N::tr("Export Part as STEP...")
        );
        actStep->setEnabled(static_cast<bool>(actions.exportPartStep));
        if (actions.exportPartStep) {
            QObject::connect(actStep, &QAction::triggered, menu, [fn = actions.exportPartStep] {
                fn();
            });
        }
    }

    // Export Part as STL (High Precision)...
    {
        QAction* actStl = menu->addAction(
            mayoTheme()->icon(Theme::Icon::Export),
            AssemblyContextMenuI18N::tr("Export Part as STL (High Precision)...")
        );
        actStl->setEnabled(static_cast<bool>(actions.exportPartStl));
        if (actions.exportPartStl) {
            QObject::connect(actStl, &QAction::triggered, menu, [fn = actions.exportPartStl] {
                fn();
            });
        }
    }

    // Send to Bambu Studio
    {
        QAction* actBambu = menu->addAction(AssemblyContextMenuI18N::tr("Send to Bambu Studio"));
        actBambu->setEnabled(static_cast<bool>(actions.sendToBambuStudio));
        if (actions.sendToBambuStudio) {
            QObject::connect(actBambu, &QAction::triggered, menu, [fn = actions.sendToBambuStudio] {
                fn();
            });
        }
    }

    return menu;
}

} // namespace Mayo
