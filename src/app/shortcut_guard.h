/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include <QtCore/QObject>
#include <QtGui/QKeySequence>
#include <functional>

class QEvent;
class QWidget;

namespace Mayo {

class AppModuleProperties;
class IAppContext;

// Utility functions to prevent single-key shortcuts from firing while typing or in dialogs/popups
class ShortcutGuard {
public:
    static bool isTextInputWidget(const QWidget* widget);
    static bool shouldBypassSingleKeyShortcut(const QWidget* mainWindow);
    static bool shouldHandleDocumentsShortcuts(const IAppContext* appContext, const QWidget* mainWindow);
};

// Application-level event filter handling SolidWorks-style viewing shortcuts on the Documents page
class SolidWorksShortcutFilter : public QObject {
    Q_OBJECT
public:
    struct Bindings {
        QKeySequence toggleMeasure{ QStringLiteral("Ctrl+F") };
        QKeySequence toggleSelectionVisibility{ QStringLiteral("H") };
        QKeySequence showAllHidden{ QStringLiteral("Shift+H") };
        QKeySequence displayShadedWithEdges{ QStringLiteral("X") };
        QKeySequence displayWireframe{ QStringLiteral("Z") };
        QKeySequence toggleSection{ QStringLiteral("S") };
        QKeySequence normalTo{ QStringLiteral("Space") };
        QKeySequence fitAll;
    };

    struct Actions {
        std::function<bool()> isDocumentsActive;
        std::function<void()> toggleMeasure;
        std::function<void()> toggleSelectionVisibility;
        std::function<void()> setDisplayModeShadedWithEdges;
        std::function<void()> setDisplayModeWireframe;
        std::function<void()> normalTo;
        std::function<void()> showAllHidden;
        std::function<void()> toggleSection;
        std::function<bool()> isMeasureOn;
        std::function<void()> exitMeasure;
        std::function<void()> fitAll;
    };

    SolidWorksShortcutFilter(
        const IAppContext* appContext,
        const QWidget* mainWindow,
        Actions actions,
        QObject* parent = nullptr
    );

    const Bindings& bindings() const { return m_bindings; }
    void setBindings(const Bindings& bindings);

    static Bindings bindingsFromProperties(const AppModuleProperties& props);
    static QKeySequence parseKeySequence(const QString& text);

    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    const IAppContext* m_appContext = nullptr;
    const QWidget* m_mainWindow = nullptr;
    Actions m_actions;
    Bindings m_bindings;
};

} // namespace Mayo
