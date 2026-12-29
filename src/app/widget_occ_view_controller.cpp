/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "widget_occ_view_controller.h"
#include "widget_occ_view.h"
#include "qtgui_utils.h"
#include "shortcut_guard.h"
#include "theme.h"

#include <QtCore/QElapsedTimer>
#include <QtGui/QCursor>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtGui/QMouseEvent>
#include <QtGui/QWheelEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QRubberBand>
#include <QtWidgets/QStyleFactory>
#include <algorithm>
#include <cmath>

namespace Mayo {

namespace {

static const QCursor& rotateCursor()
{
    static QCursor cursor;
    if (!cursor.pixmap()) {
        constexpr int cursorHotX = 6;
        constexpr int cursorHotY = 8;
        const QPixmap pixmap(":/images/graphics/rotate_cursor.png");
        cursor = QCursor(pixmap, cursorHotX, cursorHotY);
    }

    return cursor;
}

#if OCC_VERSION_HEX >= 0x070600
using RubberBandWidget_ParentType = QWidget;
#else
using RubberBandWidget_ParentType = QRubberBand;
#endif

class RubberBandWidget : public RubberBandWidget_ParentType {
public:
    explicit RubberBandWidget(QWidget* parent)
#if OCC_VERSION_HEX >= 0x070600
        : RubberBandWidget_ParentType(parent)
    {}
#else
        : RubberBandWidget_ParentType(QRubberBand::Rectangle, parent)
    {
        // QWidget::setStyle() is important, set to windows style will just draw
        // rectangle frame, otherwise will draw a solid rectangle.
        this->setStyle(QStyleFactory::create("windows"));
    }
#endif

protected:
#if OCC_VERSION_HEX >= 0x070600
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);

        const QColor lineColor = mayoTheme()->color(Theme::Color::RubberBandView3d_Line);
        QColor fillColor = mayoTheme()->color(Theme::Color::RubberBandView3d_Fill);
        fillColor.setAlpha(60);
        QPen pen = painter.pen();
        pen.setColor(lineColor);
        pen.setWidth(2);
        pen.setCapStyle(Qt::FlatCap);
        pen.setJoinStyle(Qt::MiterJoin);

        painter.setPen(pen);
        painter.setBrush(fillColor);
        painter.drawRect(this->rect().adjusted(1, 1, -1, -1));
    }
#endif
};

} // namespace

WidgetOccViewController::WidgetOccViewController(IWidgetOccView* occView)
    : QObject(occView->widget()),
      V3dViewController(occView->v3dView()),
      m_occView(occView),
      m_navigStyle(View3dNavigationStyle::Catia),
      m_actionMatcher(createActionMatcher(m_navigStyle, m_inputSequence))
{
    if (m_occView && m_occView->widget()) {
        m_occView->widget()->setFocusPolicy(Qt::ClickFocus);
        m_occView->widget()->installEventFilter(this);
    }

    if (qApp) {
        QObject::connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* newFocus) {
            const QWidget* viewWidget = m_occView ? m_occView->widget() : nullptr;
            if (!viewWidget)
                return;

            const QWidget* viewWin = viewWidget->window();
            const bool focusOutsideWindow =
                newFocus != nullptr && viewWin != nullptr && newFocus->window() != viewWin;
            if (ShortcutGuard::isTextInputWidget(newFocus) || focusOutsideWindow)
                this->releaseViewKeyboard();
        });
    }

    m_inputSequence.setPrePushCallback([=](Input in) {
        if (m_actionMatcher)
            m_actionMatcher->onInputPrePush(in);
    });
    m_inputSequence.setPreReleaseCallback([=](Input in) {
        if (m_actionMatcher)
            m_actionMatcher->onInputPreRelease(in);
    });
    m_inputSequence.setClearCallback([=] {
        m_ignoreNextMiddleRelease = false;
        if (m_actionMatcher)
            m_actionMatcher->onInputCleared();
    });

    m_dampingTimer.setInterval(16);
    QObject::connect(&m_dampingTimer, &QTimer::timeout, this, &WidgetOccViewController::onDampingTimerTick);
}

WidgetOccViewController::~WidgetOccViewController()
{
    this->stopRotationDamping();
    if (m_dynamicLodSignaled) {
        m_dynamicLodSignaled = false;
        emit this->dynamicActionActiveChanged(false);
    }
}

bool WidgetOccViewController::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != m_occView->widget())
        return false;

    const QWidget* viewWidget = m_occView->widget();
    const QWidget* mainWin = viewWidget ? viewWidget->window() : nullptr;

    switch (event->type()) {
    case QEvent::Enter:
        this->releaseViewKeyboard();
        if (!ShortcutGuard::shouldBypassSingleKeyShortcut(mainWin))
            m_occView->widget()->grabKeyboard();
        return false;
    case QEvent::Leave:
        this->releaseViewKeyboard();
        return false;
    case QEvent::FocusOut:
    case QEvent::WindowBlocked:
    case QEvent::WindowDeactivate:
    case QEvent::Hide:
        this->cancelRightDragGesture();
        this->releaseViewKeyboard();
        return false;
    case QEvent::ContextMenu:
        if (m_suppressNextContextMenu) {
            m_suppressNextContextMenu = false;
            return true;
        }
        return false;
    case QEvent::KeyPress: {
        auto keyEvent = static_cast<const QKeyEvent*>(event);
        if (m_rmbGestureActive && keyEvent->key() == Qt::Key_Escape) {
            this->cancelRightDragGesture();
            return true;
        }
        if (ShortcutGuard::shouldBypassSingleKeyShortcut(mainWin)) {
            this->releaseViewKeyboard();
            return false;
        }
        break;
    }
    case QEvent::KeyRelease:
        if (ShortcutGuard::shouldBypassSingleKeyShortcut(mainWin)) {
            this->releaseViewKeyboard();
            return false;
        }
        break;
    default:
        break;
    }

    this->handleEvent(event);
    return false;
}

void WidgetOccViewController::setNavigationStyle(View3dNavigationStyle style)
{
    this->cancelRightDragGesture();
    this->stopRotationDamping();
    m_dampingVelX = 0.0;
    m_dampingVelY = 0.0;
    m_hasRotationDragMoved = false;
    m_navigStyle = style;
    m_inputSequence.clear();
    m_actionMatcher = createActionMatcher(style, m_inputSequence);
}

void WidgetOccViewController::setRotationDamping(double damping)
{
    V3dViewController::setRotationDamping(damping);
    if (this->rotationDamping() <= 0.0)
        this->stopRotationDamping();
}

void WidgetOccViewController::stopRotationDamping()
{
    if (m_dampingTimer.isActive())
        m_dampingTimer.stop();
}

void WidgetOccViewController::setMouseGesturesEnabled(bool on)
{
    if (m_mouseGesturesEnabled == on)
        return;

    m_mouseGesturesEnabled = on;
    if (!on)
        this->cancelRightDragGesture();
}

void WidgetOccViewController::redrawView()
{
    //V3dViewController::redrawView();
    m_occView->redraw();
}

void WidgetOccViewController::startDynamicAction(V3dViewController::DynamicAction action)
{
    this->stopRotationDamping();
    if (action == DynamicAction::Rotation)
        this->setViewCursor(rotateCursor());
    else if (action == DynamicAction::Panning)
        this->setViewCursor(Qt::SizeAllCursor);
    else if (action == DynamicAction::Zoom)
        this->setViewCursor(Qt::SizeVerCursor);
    else if (action == DynamicAction::WindowZoom)
        this->setViewCursor(Qt::SizeBDiagCursor);

    const bool wasActive = this->hasCurrentDynamicAction();
    V3dViewController::startDynamicAction(action);
    if (!wasActive
        && this->hasCurrentDynamicAction()
        && (action == DynamicAction::Rotation
            || action == DynamicAction::Panning
            || action == DynamicAction::Zoom))
    {
        m_dynamicLodSignaled = true;
        emit this->dynamicActionActiveChanged(true);
    }
}

void WidgetOccViewController::stopDynamicAction()
{
    this->stopRotationDamping();
    this->setViewCursor(Qt::ArrowCursor);
    V3dViewController::stopDynamicAction();
    if (m_dynamicLodSignaled) {
        m_dynamicLodSignaled = false;
        emit this->dynamicActionActiveChanged(false);
    }
}

void WidgetOccViewController::setViewCursor(const QCursor &cursor)
{
    if (m_occView->widget())
        m_occView->widget()->setCursor(cursor);
}

void WidgetOccViewController::releaseViewKeyboard()
{
    this->stopRotationDamping();
    m_dampingVelX = 0.0;
    m_dampingVelY = 0.0;
    m_hasRotationDragMoved = false;
    const auto spanInputs = m_inputSequence.data();
    const bool hadShiftOnly =
        spanInputs.size() == 1 && spanInputs[0] == Qt::Key_Shift && !this->hasCurrentDynamicAction();
    m_inputSequence.clear();
    if (m_occView && m_occView->widget())
        m_occView->widget()->releaseKeyboard();

    if (hadShiftOnly)
        this->signalMultiSelectionToggled.send(false);
}

void WidgetOccViewController::cancelRightDragGesture()
{
    const bool wasActive = m_rmbGestureActive;
    const bool wasPressed = m_rmbPressed;
    m_rmbPressed = false;
    m_rmbGestureActive = false;
    if (wasActive) {
        m_suppressNextContextMenu = true;
        if (wasPressed)
            m_ignoreNextRightRelease = true;
        emit this->rightDragGestureCancelled();
    }
}

struct WidgetOccViewController::RubberBand : public V3dViewController::IRubberBand {
    explicit RubberBand(QWidget* parent)
        : m_rubberBand(parent)
    {
    }

    void updateGeometry(int x, int y, int width, int height) override {
        m_rubberBand.setGeometry(x, y, width, height);
    }

    void setVisible(bool on) override {
        m_rubberBand.setVisible(on);
    }

private:
    RubberBandWidget m_rubberBand;
};

std::unique_ptr<V3dViewController::IRubberBand> WidgetOccViewController::createRubberBand()
{
    return std::make_unique<RubberBand>(m_occView->widget());
}

void WidgetOccViewController::handleEvent(const QEvent* event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
        this->handleKeyPress(static_cast<const QKeyEvent*>(event));
        break;
    case QEvent::KeyRelease:
        this->handleKeyRelease(static_cast<const QKeyEvent*>(event));
        break;
    case QEvent::MouseButtonPress:
        this->handleMouseButtonPress(static_cast<const QMouseEvent*>(event));
        break;
    case QEvent::MouseButtonDblClick:
        this->handleMouseButtonDblClick(static_cast<const QMouseEvent*>(event));
        break;
    case QEvent::MouseMove:
        this->handleMouseMove(static_cast<const QMouseEvent*>(event));
        break;
    case QEvent::MouseButtonRelease:
        this->handleMouseButtonRelease(static_cast<const QMouseEvent*>(event));
        break;
    case QEvent::Wheel:
        this->handleMouseWheel(static_cast<const QWheelEvent*>(event));
        break;
    default:
        break;
    } // end switch
}

void WidgetOccViewController::handleKeyPress(const QKeyEvent* event)
{
    if (event->isAutoRepeat())
        return;

    const QWidget* viewWidget = m_occView ? m_occView->widget() : nullptr;
    const QWidget* mainWin = viewWidget ? viewWidget->window() : nullptr;
    if (ShortcutGuard::shouldBypassSingleKeyShortcut(mainWin)) {
        this->releaseViewKeyboard();
        return;
    }

    m_inputSequence.push(event->key());

    if (m_inputSequence.equal({ Qt::Key_Shift }) && !this->hasCurrentDynamicAction())
        this->signalMultiSelectionToggled.send(true);
}

void WidgetOccViewController::handleKeyRelease(const QKeyEvent* event)
{
    if (event->isAutoRepeat())
        return;

    m_inputSequence.release(event->key());
    if (!m_inputSequence.equal({}))
        return;

    if (m_inputSequence.lastInput() == Qt::Key_Shift && !this->hasCurrentDynamicAction())
        this->signalMultiSelectionToggled.send(false);
}

void WidgetOccViewController::handleMouseButtonPress(const QMouseEvent* event)
{
    this->stopRotationDamping();
    m_dampingVelX = 0.0;
    m_dampingVelY = 0.0;
    m_hasRotationDragMoved = false;
    m_lastRotationMoveTimer.invalidate();
    m_suppressNextContextMenu = false;
    if (event->button() == Qt::MiddleButton)
        m_ignoreNextMiddleRelease = false;
    if (event->button() == Qt::RightButton)
        m_ignoreNextRightRelease = false;

    if (m_occView && m_occView->widget()
        && QApplication::activeModalWidget() == nullptr
        && QApplication::activePopupWidget() == nullptr)
    {
        QWidget* viewWidget = m_occView->widget();
        if (!viewWidget->hasFocus())
            viewWidget->setFocus(Qt::MouseFocusReason);
        if (!ShortcutGuard::shouldBypassSingleKeyShortcut(viewWidget->window()))
            viewWidget->grabKeyboard();
    }

    m_inputSequence.push(event->button());
    const QPoint currPos = m_occView->widget()->mapFromGlobal(QtGuiUtils::globalPosition(event));
    m_prevPos = toPosition(currPos);

    const bool rmbBoundToNavigation =
        m_actionMatcher
        && (m_actionMatcher->matchRotation()
            || m_actionMatcher->matchPan()
            || m_actionMatcher->matchZoom()
            || m_actionMatcher->matchWindowZoom());

    if (event->button() == Qt::RightButton) {
        if (m_mouseGesturesEnabled
            && event->modifiers() == Qt::NoModifier
            && (event->buttons() & ~Qt::RightButton) == Qt::NoButton
            && m_inputSequence.equal({ Qt::RightButton })
            && !this->hasCurrentDynamicAction()
            && !rmbBoundToNavigation)
        {
            m_rmbPressPos = event->pos();
            m_rmbPressed = true;
            m_rmbGestureActive = false;
        }
        else {
            this->cancelRightDragGesture();
        }
    }
    else if (m_rmbPressed || m_rmbGestureActive) {
        this->cancelRightDragGesture();
    }
}

void WidgetOccViewController::handleMouseButtonDblClick(const QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton) {
        this->cancelRightDragGesture();
        this->stopRotationDamping();
        m_dampingVelX = 0.0;
        m_dampingVelY = 0.0;
        m_hasRotationDragMoved = false;
        m_inputSequence.release(Qt::MiddleButton);
        this->stopDynamicAction();
        m_ignoreNextMiddleRelease = true;
        this->signalFitAllRequested.send();
    }
}

void WidgetOccViewController::handleMouseMove(const QMouseEvent* event)
{
    if (m_rmbPressed && m_mouseGesturesEnabled) {
        const QPoint localPos = event->pos();
        if (!m_rmbGestureActive) {
            const QPoint delta = localPos - m_rmbPressPos;
            const int distSq = delta.x() * delta.x() + delta.y() * delta.y();
            if (distSq >= 24 * 24 || delta.manhattanLength() >= 28) {
                m_rmbGestureActive = true;
                emit this->rightDragGestureStarted(m_rmbPressPos);
                emit this->rightDragGestureMoved(localPos);
                return;
            }
        }
        else {
            emit this->rightDragGestureMoved(localPos);
            return;
        }
    }

    const Position currPos = toPosition(m_occView->widget()->mapFromGlobal(QtGuiUtils::globalPosition(event)));
    const Position prevPos = m_prevPos;
    m_prevPos = currPos;
    if (m_actionMatcher && m_actionMatcher->matchRotation()) {
        if (this->rotationDamping() > 0.0) {
            const double dx = static_cast<double>(currPos.x - prevPos.x);
            const double dy = static_cast<double>(currPos.y - prevPos.y);
            const double alpha = 1.0 - this->rotationDamping();
            if (!m_hasRotationDragMoved) {
                m_dampingVelX = dx;
                m_dampingVelY = dy;
                m_hasRotationDragMoved = true;
            }
            else {
                m_dampingVelX = alpha * dx + (1.0 - alpha) * m_dampingVelX;
                m_dampingVelY = alpha * dy + (1.0 - alpha) * m_dampingVelY;
            }
            m_lastRotationMoveTimer.restart();
        }
        this->rotation(currPos);
    }
    else if (m_actionMatcher && m_actionMatcher->matchPan())
        this->pan(prevPos, currPos);
    else if (m_actionMatcher && m_actionMatcher->matchZoom())
        this->zoom(prevPos, currPos);
    else if (m_actionMatcher && m_actionMatcher->matchWindowZoom())
        this->windowZoomRubberBand(currPos);
    else
        this->signalMouseMoved.send(currPos.x, currPos.y);
}

void WidgetOccViewController::handleMouseButtonRelease(const QMouseEvent* event)
{
    auto fnOccMouseBtn = [](Qt::MouseButton btn) -> Aspect_VKeyMouse {
        switch (btn) {
        case Qt::NoButton: return Aspect_VKeyMouse_NONE;
        case Qt::LeftButton: return Aspect_VKeyMouse_LeftButton;
        case Qt::RightButton: return Aspect_VKeyMouse_RightButton;
        case Qt::MiddleButton: return Aspect_VKeyMouse_MiddleButton;
        default: return Aspect_VKeyMouse_UNKNOWN;
        }
    };

    const Position releasePos = toPosition(event->pos());
    if (event->button() == Qt::RightButton) {
        if (m_ignoreNextRightRelease) {
            m_ignoreNextRightRelease = false;
            m_rmbPressed = false;
            m_rmbGestureActive = false;
            m_inputSequence.release(event->button());
            this->stopDynamicAction();
            return;
        }

        if (m_rmbPressed) {
            const bool wasGestureActive = m_rmbGestureActive;
            m_rmbPressed = false;
            m_rmbGestureActive = false;
            if (wasGestureActive) {
                m_suppressNextContextMenu = true;
                m_inputSequence.release(event->button());
                this->stopDynamicAction();
                emit this->rightDragGestureFinished(event->pos());
                return;
            }
        }
    }

    if (event->button() == Qt::MiddleButton && m_ignoreNextMiddleRelease) {
        m_ignoreNextMiddleRelease = false;
        m_inputSequence.release(event->button());
        if (this->isWindowZoomingStarted())
            this->windowZoom(releasePos);
        this->stopDynamicAction();
        return;
    }

    const bool wasRotating = this->isRotationStarted();
    const bool hadDynamicAction = this->hasCurrentDynamicAction();
    m_inputSequence.release(event->button());
    if (this->isWindowZoomingStarted())
        this->windowZoom(releasePos);

    this->stopDynamicAction();
    if (!hadDynamicAction) {
        const Aspect_VKeyMouse occBtn = fnOccMouseBtn(event->button());
        this->signalMouseButtonClicked.send(occBtn);
        this->signalMouseButtonClickedAt.send(occBtn, releasePos.x, releasePos.y);
    }
    else if (wasRotating && this->rotationDamping() > 0.0 && m_hasRotationDragMoved) {
        const bool recentMove = !m_lastRotationMoveTimer.isValid() || m_lastRotationMoveTimer.elapsed() <= 120;
        if (recentMove && std::hypot(m_dampingVelX, m_dampingVelY) >= 0.15)
            m_dampingTimer.start();
        else {
            m_dampingVelX = 0.0;
            m_dampingVelY = 0.0;
            m_hasRotationDragMoved = false;
        }
    }
}

void WidgetOccViewController::handleMouseWheel(const QWheelEvent* event)
{
    this->stopRotationDamping();
    m_dampingVelX = 0.0;
    m_dampingVelY = 0.0;
    m_hasRotationDragMoved = false;

    const QPoint delta = event->angleDelta();
    if (delta.y() == 0 && delta.x() == 0)
        return;

    bool doZoomIn = delta.y() > 0 || (delta.y() == 0 && delta.x() > 0);
    if (this->invertWheelZoom())
        doZoomIn = !doZoomIn;

    if (this->zoomToCursor() && m_occView && m_occView->widget()) {
        const qreal dpr = m_occView->widget()->devicePixelRatioF();
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
        const QPointF logicalPos = event->position();
#else
        const QPointF logicalPos = event->posF();
#endif
        const Position physPos{
            static_cast<int>(std::lround(logicalPos.x() * dpr)),
            static_cast<int>(std::lround(logicalPos.y() * dpr))
        };
        if (doZoomIn)
            this->zoomInAt(physPos);
        else
            this->zoomOutAt(physPos);
    }
    else {
        if (doZoomIn)
            this->zoomIn();
        else
            this->zoomOut();
    }
}

void WidgetOccViewController::onDampingTimerTick()
{
    const double damping = this->rotationDamping();
    if (damping <= 0.0 || std::hypot(m_dampingVelX, m_dampingVelY) < 0.15) {
        this->stopRotationDamping();
        m_dampingVelX = 0.0;
        m_dampingVelY = 0.0;
        m_hasRotationDragMoved = false;
        return;
    }

    this->applyRotationDelta(m_dampingVelX, m_dampingVelY);
    m_dampingVelX *= damping;
    m_dampingVelY *= damping;
    if (std::hypot(m_dampingVelX, m_dampingVelY) < 0.15) {
        this->stopRotationDamping();
        m_dampingVelX = 0.0;
        m_dampingVelY = 0.0;
        m_hasRotationDragMoved = false;
    }
}

class WidgetOccViewController::Mayo_ActionMatcher : public ActionMatcher {
public:
    // Inherit ActionMatcher constructor
    using ActionMatcher::ActionMatcher;

    bool matchRotation() const override {
        return this->inputs.equal({ Qt::LeftButton });
    }

    bool matchPan() const override {
        return this->inputs.equal({ Qt::RightButton });
    }

    bool matchZoom() const override {
        return this->inputs.equal({ Qt::LeftButton, Qt::RightButton })
                || this->inputs.equal({ Qt::RightButton, Qt::LeftButton });
    }

    bool matchWindowZoom() const override {
        return this->inputs.equal({ Qt::Key_Control, Qt::LeftButton });
    }
};

class WidgetOccViewController::Catia_ActionMatcher : public ActionMatcher {
public:
    explicit Catia_ActionMatcher(const InputSequence& seq) : ActionMatcher(seq) {
        m_timer.start();
    }

    bool matchRotation() const override {
        return this->inputs.equal({ Qt::MiddleButton, Qt::LeftButton })
                || this->inputs.equal({ Qt::MiddleButton, Qt::RightButton });
    }

    bool matchPan() const override {
        return this->inputs.equal({ Qt::MiddleButton }) && !this->matchZoom();
    }

    bool matchZoom() const override {
        return this->inputs.equal({ Qt::MiddleButton })
                && m_beforeLastOp == InputSequence::Operation::Push
                && (m_beforeLastInput == Qt::LeftButton || m_beforeLastInput == Qt::RightButton)
                && this->inputs.lastOperation() == InputSequence::Operation::Release
                && this->inputs.lastInput() == m_beforeLastInput
                && (m_lastTimestamp_ms - m_beforeLastTimestamp_ms) < 750
                ;
    }

    bool matchWindowZoom() const override {
        return this->inputs.equal({ Qt::Key_Control, Qt::MiddleButton });
    }

    void onInputPrePush(Input /*in*/) override {
        this->recordBeforeLastOperation();
    }

    void onInputPreRelease(Input /*in*/) override {
        this->recordBeforeLastOperation();
    }

    void onInputCleared() override {
        m_beforeLastOp = InputSequence::Operation::None;
        m_beforeLastInput = -1;
        m_beforeLastTimestamp_ms = 0;
        m_lastTimestamp_ms = 0;
        m_timer.restart();
    }

private:
    void recordBeforeLastOperation() {
        m_beforeLastOp = this->inputs.lastOperation();
        m_beforeLastInput = this->inputs.lastInput();
        m_beforeLastTimestamp_ms = m_lastTimestamp_ms;
        m_lastTimestamp_ms = m_timer.elapsed();
    }

    InputSequence::Operation m_beforeLastOp = InputSequence::Operation::None;
    Input m_beforeLastInput = -1;
    int64_t m_beforeLastTimestamp_ms = 0;
    int64_t m_lastTimestamp_ms = 0;
    QElapsedTimer m_timer;
};

class WidgetOccViewController::SolidWorks_ActionMatcher : public ActionMatcher {
public:
    // Inherit ActionMatcher constructor
    using ActionMatcher::ActionMatcher;

    bool matchRotation() const override {
        return this->inputs.equal({ Qt::MiddleButton });
    }

    bool matchPan() const override {
        return this->inputs.equal({ Qt::Key_Control, Qt::MiddleButton });
    }

    bool matchZoom() const override {
        return this->inputs.equal({ Qt::Key_Shift, Qt::MiddleButton });
    }

    bool matchWindowZoom() const override {
        return this->inputs.equal({ Qt::Key_Control, Qt::LeftButton });
    }
};

class WidgetOccViewController::Unigraphics_ActionMatcher : public ActionMatcher {
public:
    // Inherit ActionMatcher constructor
    using ActionMatcher::ActionMatcher;

    bool matchRotation() const override {
        return this->inputs.equal({ Qt::MiddleButton });
    }

    bool matchPan() const override {
        return this->inputs.equal({ Qt::MiddleButton, Qt::RightButton });
    }

    bool matchZoom() const override {
        return this->inputs.equal({ Qt::MiddleButton, Qt::LeftButton });;
    }

    bool matchWindowZoom() const override {
        return this->inputs.equal({ Qt::Key_Control, Qt::LeftButton });
    }
};

class WidgetOccViewController::ProEngineer_ActionMatcher : public ActionMatcher {
public:
    // Inherit ActionMatcher constructor
    using ActionMatcher::ActionMatcher;

    bool matchRotation() const override {
        return this->inputs.equal({ Qt::MiddleButton });
    }

    bool matchPan() const override {
        return this->inputs.equal({ Qt::Key_Shift, Qt::MiddleButton });
    }

    bool matchZoom() const override {
        return this->inputs.equal({ Qt::Key_Control, Qt::MiddleButton });
    }

    bool matchWindowZoom() const override {
        return this->inputs.equal({ Qt::Key_Control, Qt::LeftButton });
    }
};

std::unique_ptr<WidgetOccViewController::ActionMatcher>
WidgetOccViewController::createActionMatcher(View3dNavigationStyle style, const InputSequence& seq)
{
    switch(style) {
    case View3dNavigationStyle::Mayo: return std::make_unique<Mayo_ActionMatcher>(seq);
    case View3dNavigationStyle::Catia: return std::make_unique<Catia_ActionMatcher>(seq);
    case View3dNavigationStyle::SolidWorks: return std::make_unique<SolidWorks_ActionMatcher>(seq);
    case View3dNavigationStyle::Unigraphics: return std::make_unique<Unigraphics_ActionMatcher>(seq);
    case View3dNavigationStyle::ProEngineer: return std::make_unique<ProEngineer_ActionMatcher>(seq);
    }
    return std::make_unique<Mayo_ActionMatcher>(seq);
}

void WidgetOccViewController::InputSequence::push(Input in)
{
    auto itFound = std::find(m_inputs.cbegin(), m_inputs.cend(), in);
    if (itFound != m_inputs.cend())
        m_inputs.erase(itFound);

    if (m_fnPrePushCallback)
        m_fnPrePushCallback(in);

    m_inputs.push_back(in);
    m_lastOperation = Operation::Push;
    m_lastInput = in;
}

void WidgetOccViewController::InputSequence::release(Input in)
{
    auto itRemoved = std::remove(m_inputs.begin(), m_inputs.end(), in);
    if (itRemoved != m_inputs.end()) {
        if (m_fnPreReleaseCallback)
            m_fnPreReleaseCallback(in);

        m_inputs.erase(itRemoved, m_inputs.end());
        m_lastOperation = Operation::Release;
        m_lastInput = in;
    }
}

void WidgetOccViewController::InputSequence::clear()
{
    m_inputs.clear();
    m_lastOperation = Operation::None;
    m_lastInput = -1;
    if (m_fnClearCallback)
        m_fnClearCallback();
}

bool WidgetOccViewController::InputSequence::equal(std::initializer_list<Input> other) const
{
    return std::equal(m_inputs.cbegin(), m_inputs.cend(), other.begin(), other.end());
}

} // namespace Mayo
