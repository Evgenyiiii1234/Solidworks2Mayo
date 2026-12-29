/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "../base/signal.h"
#include "commands_api.h"
#include "theme.h"

#include <V3d_TypeOfOrientation.hxx>
#include <QtGui/QKeySequence>
#include <string_view>
#include <unordered_map>
#include <vector>

class QMenu;

namespace Mayo {

class GuiDocument;

class BaseCommandDisplay : public Command {
public:
    explicit BaseCommandDisplay(IAppContext* context);
    bool getEnabledStatus() const override;
};

class CommandChangeProjection : public BaseCommandDisplay {
public:
    explicit CommandChangeProjection(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "change-projection";

private:
    void onCurrentDocumentChanged();
    QAction* m_actionOrtho = nullptr;
    QAction* m_actionPersp = nullptr;
};

class CommandChangeDisplayMode : public BaseCommandDisplay {
public:
    explicit CommandChangeDisplayMode(IAppContext* context);
    CommandChangeDisplayMode(IAppContext* context, const QMenu* containerMenu);
    void execute() override;

    static void applyShadedWithFaceBoundary(GuiDocument* guiDoc);
    static void applyWireframe(GuiDocument* guiDoc);

    static constexpr std::string_view Name = "change-display-mode";

private:
    void recreateMenuDisplayMode();
};

class CommandToggleOriginTrihedron : public BaseCommandDisplay {
public:
    explicit CommandToggleOriginTrihedron(IAppContext* context);
    ~CommandToggleOriginTrihedron() override;
    void execute() override;

    static constexpr std::string_view Name = "toggle-origin-trihedron";

private:
    void onCurrentDocumentChanged();
    SignalConnectionHandle m_connOriginTrihedronToggled;
};

class CommandTogglePerformanceStats : public BaseCommandDisplay {
public:
    explicit CommandTogglePerformanceStats(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "toggle-performance-stats";

private:
    void onCurrentDocumentChanged();
};

class CommandZoomInCurrentDocument : public BaseCommandDisplay {
public:
    explicit CommandZoomInCurrentDocument(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "current-doc-zoom-in";
};

class CommandZoomOutCurrentDocument : public BaseCommandDisplay {
public:
    explicit CommandZoomOutCurrentDocument(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "current-doc-zoom-out";
};

class CommandTurnViewCounterClockWise : public BaseCommandDisplay {
public:
    explicit CommandTurnViewCounterClockWise(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "current-doc-turn-view-ccw";
};

class CommandTurnViewClockWise : public BaseCommandDisplay {
public:
    explicit CommandTurnViewClockWise(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "current-doc-turn-view-cw";
};

class CommandDisplayShadedWithFaceBoundary : public BaseCommandDisplay {
public:
    explicit CommandDisplayShadedWithFaceBoundary(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "display-shaded-with-face-boundary";
};

class CommandDisplayWireframe : public BaseCommandDisplay {
public:
    explicit CommandDisplayWireframe(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "display-wireframe";
};

class CommandNormalTo : public BaseCommandDisplay {
public:
    explicit CommandNormalTo(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "view-normal-to";
};

class CommandToggleMeasure : public BaseCommandDisplay {
public:
    explicit CommandToggleMeasure(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "toggle-measure";
};

class CommandToggleSelectionVisibility : public BaseCommandDisplay {
public:
    explicit CommandToggleSelectionVisibility(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "toggle-selection-visibility";
};

class CommandStandardView : public BaseCommandDisplay {
public:
    CommandStandardView(
        IAppContext* context,
        V3d_TypeOfOrientation orientation,
        Theme::Icon icon,
        const QString& text,
        const QKeySequence& shortcut
    );
    void execute() override;

private:
    V3d_TypeOfOrientation m_orientation;
};

class CommandViewFront : public CommandStandardView {
public:
    explicit CommandViewFront(IAppContext* context);
    static constexpr std::string_view Name = "view-front";
};

class CommandViewBack : public CommandStandardView {
public:
    explicit CommandViewBack(IAppContext* context);
    static constexpr std::string_view Name = "view-back";
};

class CommandViewLeft : public CommandStandardView {
public:
    explicit CommandViewLeft(IAppContext* context);
    static constexpr std::string_view Name = "view-left";
};

class CommandViewRight : public CommandStandardView {
public:
    explicit CommandViewRight(IAppContext* context);
    static constexpr std::string_view Name = "view-right";
};

class CommandViewTop : public CommandStandardView {
public:
    explicit CommandViewTop(IAppContext* context);
    static constexpr std::string_view Name = "view-top";
};

class CommandViewBottom : public CommandStandardView {
public:
    explicit CommandViewBottom(IAppContext* context);
    static constexpr std::string_view Name = "view-bottom";
};

class CommandViewIsometric : public CommandStandardView {
public:
    explicit CommandViewIsometric(IAppContext* context);
    static constexpr std::string_view Name = "view-isometric";
};

class CommandShowAllHidden : public BaseCommandDisplay {
public:
    explicit CommandShowAllHidden(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "show-all-hidden";
};

class CommandToggleSection : public BaseCommandDisplay {
public:
    explicit CommandToggleSection(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "toggle-section";
};

class CommandToggleAutoPartColoring : public BaseCommandDisplay {
public:
    explicit CommandToggleAutoPartColoring(IAppContext* context);
    ~CommandToggleAutoPartColoring() override;
    void execute() override;

    static constexpr std::string_view Name = "toggle-auto-part-coloring";

private:
    void connectGuiDocument(GuiDocument* guiDoc);
    void onCurrentDocumentChanged();

    std::vector<SignalConnectionHandle> m_vecSignalConn;
    std::unordered_map<const GuiDocument*, SignalConnectionHandle> m_mapGuiDocConn;
};

class CommandTogglePbrShading : public BaseCommandDisplay {
public:
    explicit CommandTogglePbrShading(IAppContext* context);
    ~CommandTogglePbrShading() override;
    void execute() override;

    static constexpr std::string_view Name = "toggle-pbr-shading";

private:
    void connectGuiDocument(GuiDocument* guiDoc);
    void onCurrentDocumentChanged();

    std::vector<SignalConnectionHandle> m_vecSignalConn;
    std::unordered_map<const GuiDocument*, SignalConnectionHandle> m_mapGuiDocConn;
};

class CommandToggleFastPreview : public Command {
public:
    explicit CommandToggleFastPreview(IAppContext* context);
    ~CommandToggleFastPreview() override;
    void execute() override;

    static constexpr std::string_view Name = "toggle-fast-preview";

private:
    void syncCheckedState();
    SignalConnectionHandle m_connSettingsChanged;
};

} // namespace Mayo
