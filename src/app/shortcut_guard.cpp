/****************************************************************************
** Copyright (c) 2026, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "shortcut_guard.h"

#include "../gui/gui_application.h"
#include "../qtcommon/qstring_conv.h"
#include "app_module_properties.h"
#include "commands_api.h"

#include <QtCore/QEvent>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QAbstractSpinBox>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QKeySequenceEdit>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QWidget>

namespace Mayo {

namespace {

struct ItemViewStateAccess : public QAbstractItemView {
    static bool isEditing(const QAbstractItemView* view)
    {
        constexpr auto fnState = &ItemViewStateAccess::state;
        return view && (view->*fnState)() == EditingState;
    }
};

constexpr int KeyModifierMask = Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;

bool matchesBinding(const QKeySequence& seq, Qt::KeyboardModifiers eventMods, int eventKey, bool* requiresSingleKeyGuard)
{
    if (seq.isEmpty() || eventKey == 0 || eventKey == Qt::Key_unknown)
        return false;

    const int combined = seq[0];
    const Qt::KeyboardModifiers expectedMods = static_cast<Qt::KeyboardModifiers>(combined & KeyModifierMask);
    const int expectedKey = combined & ~KeyModifierMask;
    if (expectedKey == 0)
        return false;

    const Qt::KeyboardModifiers normalizedEventMods = eventMods & static_cast<Qt::KeyboardModifiers>(KeyModifierMask);
    if (normalizedEventMods != expectedMods || eventKey != expectedKey)
        return false;

    // Single keys and Shift+key sequences can conflict with typing in text fields
    if (requiresSingleKeyGuard) {
        const bool hasCtrlAltMeta = (expectedMods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0;
        *requiresSingleKeyGuard = !hasCtrlAltMeta;
    }
    return true;
}

} // namespace

bool ShortcutGuard::isTextInputWidget(const QWidget* widget)
{
    for (const QWidget* w = widget; w != nullptr; w = w->parentWidget()) {
        if (qobject_cast<const QLineEdit*>(w) != nullptr)
            return true;
        if (qobject_cast<const QPlainTextEdit*>(w) != nullptr)
            return true;
        if (qobject_cast<const QTextEdit*>(w) != nullptr)
            return true;
        if (qobject_cast<const QAbstractSpinBox*>(w) != nullptr)
            return true;
        if (qobject_cast<const QKeySequenceEdit*>(w) != nullptr)
            return true;
        if (const auto* combo = qobject_cast<const QComboBox*>(w); combo && combo->isEditable())
            return true;
        if (const auto* itemView = qobject_cast<const QAbstractItemView*>(w);
            itemView && ItemViewStateAccess::isEditing(itemView))
        {
            return true;
        }
    }

    return false;
}

bool ShortcutGuard::shouldBypassSingleKeyShortcut(const QWidget* mainWindow)
{
    if (QApplication::activeModalWidget() != nullptr)
        return true;

    if (QApplication::activePopupWidget() != nullptr)
        return true;

    const QWidget* activeWin = QApplication::activeWindow();
    if (mainWindow != nullptr && activeWin != nullptr && activeWin != mainWindow)
        return true;

    if (ShortcutGuard::isTextInputWidget(QApplication::focusWidget()))
        return true;

    return false;
}

bool ShortcutGuard::shouldHandleDocumentsShortcuts(const IAppContext* appContext, const QWidget* mainWindow)
{
    if (!appContext || appContext->currentPage() != IAppContext::Page::Documents)
        return false;

    const GuiApplication* guiApp = appContext->guiApp();
    if (!guiApp || guiApp->guiDocuments().empty())
        return false;

    if (QApplication::activeModalWidget() != nullptr)
        return false;

    if (QApplication::activePopupWidget() != nullptr)
        return false;

    const QWidget* activeWin = QApplication::activeWindow();
    if (mainWindow != nullptr && activeWin != nullptr && activeWin != mainWindow)
        return false;

    return true;
}

SolidWorksShortcutFilter::SolidWorksShortcutFilter(
    const IAppContext* appContext,
    const QWidget* mainWindow,
    Actions actions,
    QObject* parent
)
    : QObject(parent),
      m_appContext(appContext),
      m_mainWindow(mainWindow),
      m_actions(std::move(actions))
{
}

void SolidWorksShortcutFilter::setBindings(const Bindings& bindings)
{
    m_bindings = bindings;
}

QKeySequence SolidWorksShortcutFilter::parseKeySequence(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return {};

    return QKeySequence::fromString(trimmed, QKeySequence::PortableText);
}

SolidWorksShortcutFilter::Bindings SolidWorksShortcutFilter::bindingsFromProperties(const AppModuleProperties& props)
{
    Bindings b;
    b.toggleMeasure = parseKeySequence(to_QString(props.shortcutMeasure.value()));
    b.toggleSelectionVisibility = parseKeySequence(to_QString(props.shortcutToggleVisibility.value()));
    b.showAllHidden = parseKeySequence(to_QString(props.shortcutShowAllHidden.value()));
    b.displayShadedWithEdges = parseKeySequence(to_QString(props.shortcutDisplayShadedWithEdges.value()));
    b.displayWireframe = parseKeySequence(to_QString(props.shortcutDisplayWireframe.value()));
    b.toggleSection = parseKeySequence(to_QString(props.shortcutToggleSection.value()));
    b.normalTo = parseKeySequence(to_QString(props.shortcutNormalTo.value()));
    b.fitAll = parseKeySequence(to_QString(props.shortcutFitAll.value()));
    return b;
}

bool SolidWorksShortcutFilter::eventFilter(QObject* watched, QEvent* event)
{
    const QEvent::Type eventType = event ? event->type() : QEvent::None;
    if (eventType != QEvent::KeyPress && eventType != QEvent::ShortcutOverride)
        return false;

    // Only process events delivered to QWidget targets (ignore QWindow / QWidgetWindow pass)
    if (!watched || !watched->isWidgetType())
        return false;

    // Always block when modal widget, popup menu, or another window/dialog is active
    if (QApplication::activeModalWidget() != nullptr || QApplication::activePopupWidget() != nullptr)
        return false;

    const QWidget* activeWin = QApplication::activeWindow();
    if (m_mainWindow != nullptr && activeWin != nullptr && activeWin != m_mainWindow)
        return false;

    const bool documentsActive =
        m_actions.isDocumentsActive ?
            m_actions.isDocumentsActive() :
            ShortcutGuard::shouldHandleDocumentsShortcuts(m_appContext, m_mainWindow);
    if (!documentsActive)
        return false;

    auto* keyEvent = static_cast<QKeyEvent*>(event);
    const Qt::KeyboardModifiers mods = keyEvent->modifiers() & ~Qt::KeypadModifier;
    const int key = keyEvent->key();

    // Esc: Exit measure mode when measure is active (and not in text input / dialog / popup)
    if (mods == Qt::NoModifier && key == Qt::Key_Escape
        && m_actions.isMeasureOn && m_actions.exitMeasure && m_actions.isMeasureOn())
    {
        if (ShortcutGuard::shouldBypassSingleKeyShortcut(m_mainWindow)
            || ShortcutGuard::isTextInputWidget(qobject_cast<const QWidget*>(watched)))
        {
            return false;
        }
        if (eventType == QEvent::ShortcutOverride) {
            keyEvent->accept();
            return true;
        }
        if (!keyEvent->isAutoRepeat())
            m_actions.exitMeasure();
        keyEvent->accept();
        return true;
    }

    struct Entry {
        const QKeySequence* seq;
        const std::function<void()>* callback;
    };
    const Entry entries[] = {
        { &m_bindings.toggleMeasure, &m_actions.toggleMeasure },
        { &m_bindings.showAllHidden, &m_actions.showAllHidden },
        { &m_bindings.toggleSelectionVisibility, &m_actions.toggleSelectionVisibility },
        { &m_bindings.displayShadedWithEdges, &m_actions.setDisplayModeShadedWithEdges },
        { &m_bindings.displayWireframe, &m_actions.setDisplayModeWireframe },
        { &m_bindings.toggleSection, &m_actions.toggleSection },
        { &m_bindings.normalTo, &m_actions.normalTo },
        { &m_bindings.fitAll, &m_actions.fitAll },
    };

    for (const Entry& entry : entries) {
        if (!entry.seq || !entry.callback || !(*entry.callback))
            continue;

        bool needsGuard = false;
        if (!matchesBinding(*entry.seq, mods, key, &needsGuard))
            continue;

        if (needsGuard) {
            if (ShortcutGuard::shouldBypassSingleKeyShortcut(m_mainWindow)
                || ShortcutGuard::isTextInputWidget(qobject_cast<const QWidget*>(watched)))
            {
                return false;
            }
        }

        if (eventType == QEvent::ShortcutOverride) {
            keyEvent->accept();
            return true;
        }

        if (!keyEvent->isAutoRepeat())
            (*entry.callback)();

        // Swallow both initial press and auto-repeat so QTreeWidget type-search or repeat does not fire
        keyEvent->accept();
        return true;
    }

    return false;
}

} // namespace Mayo
