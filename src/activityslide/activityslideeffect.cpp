/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "activityslideeffect.h"
#include "core/output.h"
#include "core/rendertarget.h"
#include "core/renderviewport.h"
#include "effect/effecthandler.h"
#include "prewarm.h"
#include "effect/effectwindow.h"
#include "input.h"
#include "input_event.h"
#include "input_event_spy.h"
#include "opengl/glutils.h"
#include "window.h"
#include "scene/workspacescene.h"

#include <KConfigGroup>

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QVariantAnimation>

using namespace std::chrono_literals;

namespace KWin
{

static const QString s_amService = QStringLiteral("org.kde.ActivityManager");
static const QString s_amPath = QStringLiteral("/ActivityManager/Activities");
static const QString s_amInterface = QStringLiteral("org.kde.ActivityManager.Activities");
static const QString s_statePath = QStringLiteral("/ActivitySlide");

// How far the desktop follows the fingers when there is no activity on that side.
static constexpr qreal s_rubberBand = 0.08;
// Finger travel, in touchpad units, before a swipe commits to an axis.
static constexpr qreal s_axisLockDistance = 12;
// How long the desktop must go without repainting to count as drawn.
static constexpr auto s_quietTime = 300ms;
// Longest wait for that after a switch, and while preloading.
static constexpr auto s_settleLimit = 2000ms;
static constexpr auto s_preloadLimit = 2500ms;
static constexpr auto s_switchTimeout = 1500ms;
// Wait after the desktop appears before preloading, and between attempts while busy.
static constexpr auto s_preloadDelay = 3s;
static constexpr auto s_preloadRetry = 2s;

// KWin's swipe shortcuts report progress only up to a short, fixed travel and drop
// the swipe when it turns back, so the slide follows the raw touchpad deltas.
class SwipeSpy : public InputEventSpy
{
public:
    explicit SwipeSpy(ActivitySlideEffect *effect)
        : m_effect(effect)
    {
    }

    void swipeGestureBegin(PointerSwipeGestureBeginEvent *event) override
    {
        m_effect->swipeBegin(event->fingerCount);
    }
    void swipeGestureUpdate(PointerSwipeGestureUpdateEvent *event) override
    {
        m_effect->swipeUpdate(event->delta);
    }
    void swipeGestureEnd(PointerSwipeGestureEndEvent *) override
    {
        m_effect->swipeEnd();
    }
    void swipeGestureCancelled(PointerSwipeGestureCancelEvent *) override
    {
        m_effect->swipeEnd();
    }

private:
    ActivitySlideEffect *m_effect;
};

void SlideState::publish(bool active, const QString &from, const QString &to, int direction, double progress, bool gesture)
{
    if (active == this->active && from == this->from && to == this->to && direction == this->direction && qFuzzyCompare(1 + progress, 1 + this->progress)
        && gesture == this->gesture) {
        return;
    }
    this->active = active;
    this->from = from;
    this->to = to;
    this->direction = direction;
    this->progress = progress;
    this->gesture = gesture;

    QDBusMessage signal = QDBusMessage::createSignal(s_statePath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    signal << QStringLiteral("io.github.doctorutsugi.ActivitySlide")
           << QVariantMap{
                  {QStringLiteral("active"), active},
                  {QStringLiteral("from"), from},
                  {QStringLiteral("to"), to},
                  {QStringLiteral("direction"), direction},
                  {QStringLiteral("progress"), progress},
                  {QStringLiteral("gesture"), gesture},
              }
           << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

void SlideState::SetIndicator(const QString &json)
{
    Q_EMIT indicatorChanged(json);
}

ActivitySlideEffect::ActivitySlideEffect()
    : m_spy(std::make_unique<SwipeSpy>(this))
    , m_slideState(new SlideState(this))
    , m_leftAction(new QAction(this))
    , m_rightAction(new QAction(this))
    , m_carryLeftAction(new QAction(this))
    , m_carryRightAction(new QAction(this))
    , m_animation(new QVariantAnimation(this))
    , m_fadeAnimation(new QVariantAnimation(this))
    , m_switchTimeout(new QTimer(this))
    , m_quietTimer(new QTimer(this))
    , m_quietLimit(new QTimer(this))
    , m_preloadTimer(new QTimer(this))
{
    m_currentActivity = effects->currentActivity();

    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        setProgress(value.toReal());
    });
    connect(m_animation, &QVariantAnimation::finished, this, [this]() {
        if (auto finished = std::exchange(m_animationFinished, {})) {
            finished();
        }
    });

    m_fadeAnimation->setStartValue(1.0);
    m_fadeAnimation->setEndValue(0.0);
    connect(m_fadeAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_fade = value.toReal();
        effects->addRepaintFull();
    });
    connect(m_fadeAnimation, &QVariantAnimation::finished, this, &ActivitySlideEffect::finish);

    m_quietTimer->setSingleShot(true);
    m_quietTimer->setInterval(s_quietTime);
    connect(m_quietTimer, &QTimer::timeout, this, &ActivitySlideEffect::desktopQuiet);
    m_quietLimit->setSingleShot(true);
    connect(m_quietLimit, &QTimer::timeout, this, &ActivitySlideEffect::desktopQuiet);

    m_switchTimeout->setSingleShot(true);
    connect(m_switchTimeout, &QTimer::timeout, this, [this]() {
        if (m_state == State::Preloading && !m_preloadTarget.isEmpty()) {
            preloadNext();
        } else {
            finish();
        }
    });

    connect(m_slideState, &SlideState::indicatorChanged, this, &ActivitySlideEffect::setIndicator);

    m_preloadTimer->setSingleShot(true);
    connect(m_preloadTimer, &QTimer::timeout, this, &ActivitySlideEffect::startPreload);

    connect(effects, &EffectsHandler::currentActivityAboutToChange, this, &ActivitySlideEffect::onActivityAboutToChange);
    connect(effects, &EffectsHandler::currentActivityChanged, this, &ActivitySlideEffect::onActivityChanged);
    connect(effects, &EffectsHandler::activityAdded, this, &ActivitySlideEffect::refreshActivities);
    connect(effects, &EffectsHandler::activityRemoved, this, &ActivitySlideEffect::refreshActivities);
    connect(effects, &EffectsHandler::screenAboutToLock, this, &ActivitySlideEffect::finish);
    connect(effects, &EffectsHandler::screenRemoved, this, [this]() {
        finish();
        effects->makeOpenGLContextCurrent();
        m_desktopLook.clear();
    });
    connect(effects, &EffectsHandler::windowAdded, this, [this](EffectWindow *w) {
        if (w->isDesktop()) {
            schedulePreload();
        }
        if (w->isDock()) {
            updateDrawsIndicator();
        }
    });
    connect(effects, &EffectsHandler::windowDeleted, this, [this](EffectWindow *w) {
        m_visibleRefs.erase(w);
    });

    reconfigure(ReconfigureAll);
    refreshActivities();

    // The shortcuts only claim the swipe, so it isn't forwarded to the focused app;
    // the slide itself is driven by the spy. Gestures can't be unregistered, so the
    // finger count is read once per load.
    effects->registerTouchpadSwipeShortcut(SwipeDirection::Left, m_fingerCount, m_leftAction, {});
    effects->registerTouchpadSwipeShortcut(SwipeDirection::Right, m_fingerCount, m_rightAction, {});
    if (m_carryFingerCount > 0 && m_carryFingerCount != m_fingerCount) {
        effects->registerTouchpadSwipeShortcut(SwipeDirection::Left, m_carryFingerCount, m_carryLeftAction, {});
        effects->registerTouchpadSwipeShortcut(SwipeDirection::Right, m_carryFingerCount, m_carryRightAction, {});
    }
    input()->installInputEventSpy(m_spy.get());

    m_slideState->from = m_currentActivity;
    m_slideState->to = m_currentActivity;
    QDBusConnection::sessionBus().registerObject(s_statePath, m_slideState, QDBusConnection::ExportAllProperties | QDBusConnection::ExportScriptableSlots);

    const auto windows = effects->stackingOrder();
    if (std::any_of(windows.begin(), windows.end(), [](EffectWindow *w) { return w->isDesktop(); })) {
        schedulePreload();
    }
}

ActivitySlideEffect::~ActivitySlideEffect()
{
    // Let the widget draw its bar again.
    m_indicator.reset();
    updateDrawsIndicator();
    QDBusConnection::sessionBus().unregisterObject(s_statePath);
    if (input()) {
        input()->uninstallInputEventSpy(m_spy.get());
    }
    m_visibleRefs.clear();
    effects->makeOpenGLContextCurrent();
    m_freeze.clear();
    m_desktopLook.clear();
}

bool ActivitySlideEffect::supported()
{
    return effects->compositingType() == OpenGLCompositing && effects->animationsSupported();
}

void ActivitySlideEffect::reconfigure(ReconfigureFlags)
{
    const KConfigGroup group = effects->config()->group(QStringLiteral("Effect-activityslide"));
    m_fingerCount = group.readEntry("FingerCount", 3);
    m_carryFingerCount = group.readEntry("CarryFingerCount", 4);
    m_swipeDistance = std::max(50.0, group.readEntry("SwipeDistance", 400.0));
    m_distanceThreshold = group.readEntry("DistanceThreshold", 0.5);
    m_flickVelocity = group.readEntry("FlickVelocity", 1.5);
    m_naturalSwipe = group.readEntry("NaturalSwipe", true);
    m_preloadDesktops = group.readEntry("PreloadDesktops", true);
    m_animationDuration = TPX_MS(animationTime(300ms));
    m_fadeAnimation->setDuration(TPX_MS(animationTime(150ms)));
}

int ActivitySlideEffect::requestedEffectChainPosition() const
{
    return 50;
}

bool ActivitySlideEffect::isActive() const
{
    // While it draws the widget's bar, the effect has to see the panel painted every frame.
    return m_state != State::Idle || m_capturing != Capture::None || m_slideState->drawsIndicator;
}

void ActivitySlideEffect::refreshActivities()
{
    // Asynchronous: the activity manager may call back into KWin while answering.
    const QDBusMessage message = QDBusMessage::createMethodCall(s_amService, s_amPath, s_amInterface, QStringLiteral("ListActivities"));
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *self) {
        const QDBusPendingReply<QStringList> reply = *self;
        if (!reply.isError()) {
            m_activities = reply.value();
        }
        self->deleteLater();
    });
}

void ActivitySlideEffect::setProgress(qreal progress)
{
    m_progress = progress;
    effects->addRepaintFull();
    publishState();
}

void ActivitySlideEffect::publishState()
{
    if (m_state == State::Idle || m_state == State::Preloading) {
        m_slideState->publish(false, m_currentActivity, m_currentActivity, 1, 0, false);
    } else {
        m_slideState->publish(true, m_fromActivity, m_toActivity, m_direction, m_progress, m_byGesture);
    }
}

void ActivitySlideEffect::swipeBegin(int fingerCount)
{
    m_rawCarry = m_carryFingerCount > 0 && fingerCount == m_carryFingerCount;
    m_rawActive = fingerCount == m_fingerCount || m_rawCarry;
    m_rawAxis = Axis::Undecided;
    m_rawDelta = QPointF();
    m_rawDirection = 0;
}

void ActivitySlideEffect::swipeUpdate(const QPointF &delta)
{
    if (!m_rawActive) {
        return;
    }
    m_rawDelta += delta;

    if (m_rawAxis == Axis::Undecided) {
        if (std::abs(m_rawDelta.x()) + std::abs(m_rawDelta.y()) < s_axisLockDistance) {
            return;
        }
        if (std::abs(m_rawDelta.x()) > std::abs(m_rawDelta.y())) {
            m_rawAxis = Axis::Horizontal;
            m_rawDirection = m_rawDelta.x() < 0 ? -1 : 1;
        } else {
            m_rawAxis = Axis::Other;
        }
    }
    if (m_rawAxis != Axis::Horizontal) {
        return;
    }

    // Moving back past the start just returns to zero; the direction stays the one the swipe began with.
    const qreal progress = std::clamp(m_rawDirection * m_rawDelta.x() / m_swipeDistance, 0.0, 1.0);
    onSwipeProgress(m_rawDirection, progress);
}

void ActivitySlideEffect::swipeEnd()
{
    const bool horizontal = m_rawActive && m_rawAxis == Axis::Horizontal;
    m_rawActive = false;
    m_rawAxis = Axis::Undecided;
    if (horizontal) {
        onSwipeReleased();
    }
}

ActivitySlideEffect::Snapshots ActivitySlideEffect::capture(Capture what)
{
    if (!effects->makeOpenGLContextCurrent()) {
        return {};
    }

    m_capturing = what;
    auto resetCapturing = qScopeGuard([this]() {
        m_capturing = Capture::None;
    });

    Snapshots snapshots;
    const auto screens = effects->screens();
    for (LogicalOutput *screen : screens) {
        auto snapshot = std::make_shared<Snapshot>();
        snapshot->texture = GLTexture::allocate(GL_RGBA8, screen->pixelSize());
        if (!snapshot->texture) {
            return {};
        }
        snapshot->framebuffer = std::make_unique<GLFramebuffer>(snapshot->texture.get());
        RenderTarget renderTarget(snapshot->framebuffer.get(), screen->blendingColor());

        WorkspaceScene *scene = effects->scene();
        SceneView delegate(scene, screen, nullptr, nullptr TPX_SCENEVIEW_EXTRA_ARGS);
        delegate.setViewport(screen->geometryF());
        delegate.setScale(screen->scale());
        // Since KWin 6.6.7 the view paints itself, and takes a region in device pixels.
        delegate.prePaint();
        delegate.paint(renderTarget, QPoint(), Region(Rect(QPoint(), screen->pixelSize())));
        delegate.postPaint();

        snapshots[screen] = std::move(snapshot);
    }
    return snapshots;
}

void ActivitySlideEffect::captureDesktop(const QString &activity)
{
    Snapshots snapshots = capture(Capture::Desktop);
    if (!snapshots.empty()) {
        m_desktopLook[activity] = std::move(snapshots);
    }
}

void ActivitySlideEffect::requestSwitch(const QString &id)
{
    m_pendingSwitch = id;
    m_switchTimeout->start(s_switchTimeout);
    QDBusMessage message = QDBusMessage::createMethodCall(s_amService, s_amPath, s_amInterface, QStringLiteral("SetCurrentActivity"));
    message.setArguments({id});
    QDBusConnection::sessionBus().asyncCall(message);
}

void ActivitySlideEffect::holdWindowsVisible()
{
    const auto windows = effects->stackingOrder();
    for (EffectWindow *window : windows) {
        if (slides(window) && !window->isDesktop() && sideOf(window) != Side::Neither && !m_visibleRefs.contains(window)) {
            m_visibleRefs.emplace(window, EffectWindowVisibleRef(window, EffectWindow::PAINT_DISABLED_BY_ACTIVITY));
        }
    }
}

void ActivitySlideEffect::onSwipeProgress(int fingerDirection, qreal progress)
{
    if (effects->isScreenLocked() || otherEffectHoldsScreen()) {
        return;
    }

    const int direction = m_naturalSwipe ? -fingerDirection : fingerDirection;

    // Don't make the fingers wait for the last slide to finish or for Plasma to
    // finish redrawing its desktop; once the switch is done, start from there.
    if (m_state == State::Settling || (m_state == State::Animating && m_committed && m_pendingSwitch.isEmpty())) {
        finish();
    }
    if (m_state == State::Idle) {
        const int from = m_activities.indexOf(m_currentActivity);
        const int to = from + direction;
        m_fromActivity = m_currentActivity;
        m_toActivity = (from != -1 && to >= 0 && to < m_activities.size()) ? m_activities.at(to) : QString();
        m_direction = direction;
        m_byGesture = true;
        m_carried.clear();
        if (m_rawCarry) {
            EffectWindow *active = effects->activeWindow();
            if (active && (active->isNormalWindow() || active->isDialog()) && active->window()) {
                m_carried = active;
            }
        }
        m_state = State::Gesture;
        m_swipe.reset();
        holdWindowsVisible();
    } else if (m_state == State::Animating && m_byGesture && !m_committed && direction == m_direction) {
        // Caught again while sliding back: pick it up from where it is.
        m_animation->stop();
        m_animationFinished = {};
        m_state = State::Gesture;
        m_swipe.reset();
    }
    if (m_state != State::Gesture || direction != m_direction) {
        return;
    }

    m_swipe.record(progress);
    setProgress(m_toActivity.isEmpty() ? progress * s_rubberBand : progress);
}

void ActivitySlideEffect::onSwipeReleased()
{
    if (m_state != State::Gesture) {
        return;
    }

    if (!m_toActivity.isEmpty() && m_swipe.shouldComplete(m_distanceThreshold, m_flickVelocity)) {
        // The switch takes the same path as one made from the pager. The slide
        // doesn't wait for it: it carries on from where the fingers left it.
        m_committed = true;
        m_slideDone = false;
        if (m_carried && !m_carried->isOnAllActivities()) {
            m_carried->window()->setOnActivities({m_fromActivity, m_toActivity});
        }
        requestSwitch(m_toActivity);
        animateTo(1, [this]() {
            m_slideDone = true;
            if (m_pendingSwitch.isEmpty()) {
                settle();
            }
        });
    } else {
        animateTo(0, [this]() {
            finish();
        });
    }
    m_swipe.reset();
}

void ActivitySlideEffect::onActivityAboutToChange()
{
    if (m_state == State::Preloading) {
        return;
    }
    if (m_state == State::Settling) {
        finish();
    }
    // The desktop being left is fully drawn now, unless the last switch is still settling.
    if (!m_holdDesktop && !effects->isScreenLocked()) {
        captureDesktop(m_currentActivity);
    }
    if (m_state != State::Idle || effects->isScreenLocked() || otherEffectHoldsScreen()) {
        return;
    }
    m_fromActivity = m_currentActivity;
    m_toActivity.clear();
    m_direction = 1;
    m_progress = 0;
    m_byGesture = false;
    m_state = State::ExternalPending;
    holdWindowsVisible();
    effects->addRepaintFull();
}

void ActivitySlideEffect::onActivityChanged(const QString &id)
{
    const QString previous = std::exchange(m_currentActivity, id);

    if (m_state == State::Idle) {
        publishState();
        // The bar moves to the new tab.
        effects->addRepaintFull();
    } else if (m_state == State::Preloading) {
        if (id == m_preloadTarget) {
            m_switchTimeout->stop();
            waitForQuietDesktop(s_preloadLimit, [this, id]() {
                captureDesktop(id);
                preloadNext();
            });
        } else if (id == m_preloadHome && m_preloadQueue.isEmpty()) {
            m_switchTimeout->stop();
            waitForQuietDesktop(s_preloadLimit, [this]() {
                m_fadeAnimation->start();
            });
        }
    } else if (m_committed && id == m_pendingSwitch) {
        m_pendingSwitch.clear();
        m_switchTimeout->stop();
        m_holdDesktop = true;
        dropCarried();
        if (m_slideDone) {
            settle();
        }
    } else if (m_state == State::ExternalPending) {
        const int from = m_activities.indexOf(previous);
        const int to = m_activities.indexOf(id);
        m_direction = (from == -1 || to == -1 || to > from) ? 1 : -1;
        m_toActivity = id;
        m_holdDesktop = true;
        holdWindowsVisible();
        animateTo(1, [this]() {
            settle();
        });
    }
}

void ActivitySlideEffect::animateTo(qreal target, std::function<void()> finished)
{
    m_state = State::Animating;
    m_animation->stop();
    m_animationFinished = std::move(finished);
    m_animation->setStartValue(m_progress);
    m_animation->setEndValue(target);
    m_animation->setDuration(std::max(120, int(m_animationDuration * std::abs(target - m_progress))));
    m_animation->start();
}

void ActivitySlideEffect::waitForQuietDesktop(std::chrono::milliseconds limit, std::function<void()> done)
{
    for (const auto &connection : std::as_const(m_damageConnections)) {
        disconnect(connection);
    }
    m_damageConnections.clear();
    m_quietDone = std::move(done);

    // The quiet timer only starts with the first repaint: Plasma takes a moment to
    // notice the switch, and a desktop that is still unchanged then isn't finished.
    const auto windows = effects->stackingOrder();
    for (EffectWindow *window : windows) {
        if (window->isDesktop()) {
            m_damageConnections.append(connect(window, &EffectWindow::windowDamaged, m_quietTimer, qOverload<>(&QTimer::start)));
        }
    }
    m_quietTimer->stop();
    m_quietLimit->start(limit);
}

void ActivitySlideEffect::desktopQuiet()
{
    m_quietTimer->stop();
    m_quietLimit->stop();
    for (const auto &connection : std::as_const(m_damageConnections)) {
        disconnect(connection);
    }
    m_damageConnections.clear();
    if (auto done = std::exchange(m_quietDone, {})) {
        done();
    }
}

void ActivitySlideEffect::settle()
{
    const auto it = m_desktopLook.find(m_currentActivity);
    if (!m_holdDesktop || it == m_desktopLook.end()) {
        finish();
        return;
    }
    m_state = State::Settling;
    m_fade = 1;
    effects->addRepaintFull();
    waitForQuietDesktop(s_settleLimit, [this]() {
        m_fadeAnimation->start();
    });
}

void ActivitySlideEffect::schedulePreload()
{
    if (m_preloadDesktops && !m_preloaded) {
        // Give Plasma time to finish starting up and drawing the first desktop.
        m_preloadTimer->start(s_preloadDelay);
    }
}

void ActivitySlideEffect::startPreload()
{
    if (m_preloaded) {
        return;
    }
    if (m_state != State::Idle || m_activities.isEmpty() || effects->isScreenLocked() || effects->hasActiveFullScreenEffect()) {
        m_preloadTimer->start(s_preloadRetry);
        return;
    }
    m_preloaded = true;

    m_preloadQueue.clear();
    for (const QString &activity : std::as_const(m_activities)) {
        if (activity != m_currentActivity && !m_desktopLook.contains(activity)) {
            m_preloadQueue.append(activity);
        }
    }
    if (m_preloadQueue.isEmpty()) {
        return;
    }

    m_freeze = capture(Capture::Everything);
    if (m_freeze.empty()) {
        return;
    }
    captureDesktop(m_currentActivity);
    m_preloadHome = m_currentActivity;
    m_state = State::Preloading;
    m_fade = 1;
    effects->addRepaintFull();
    preloadNext();
}

void ActivitySlideEffect::preloadNext()
{
    if (m_preloadQueue.isEmpty()) {
        m_preloadTarget.clear();
        if (m_currentActivity == m_preloadHome) {
            m_fadeAnimation->start();
        } else {
            m_switchTimeout->start(s_switchTimeout);
            requestSwitch(m_preloadHome);
        }
        return;
    }
    m_preloadTarget = m_preloadQueue.takeFirst();
    m_switchTimeout->start(s_switchTimeout);
    requestSwitch(m_preloadTarget);
}

void ActivitySlideEffect::dropCarried()
{
    if (!m_carried) {
        return;
    }
    if (!m_carried->isOnAllActivities()) {
        const QString target = m_currentActivity == m_toActivity ? m_toActivity : m_fromActivity;
        m_carried->window()->setOnActivities({target});
    }
    if (m_currentActivity == m_toActivity) {
        // KWin gives focus to a window of the new activity right after the switch; take it back.
        QTimer::singleShot(0, this, [window = QPointer<EffectWindow>(m_carried)]() {
            if (window) {
                effects->activateWindow(window);
            }
        });
    }
}

void ActivitySlideEffect::finish()
{
    m_byGesture = false;
    m_committed = false;
    m_slideDone = false;
    if (m_state == State::Preloading && m_currentActivity != m_preloadHome) {
        // Interrupted, by the screen locking for instance: go back to where the user was.
        requestSwitch(m_preloadHome);
    }
    // A switch that never came leaves the carried window where it was.
    if (m_carried && m_carried->activities().size() > 1 && !m_toActivity.isEmpty()) {
        dropCarried();
    }
    m_carried.clear();
    m_animation->stop();
    m_animationFinished = {};
    m_fadeAnimation->stop();
    m_quietDone = {};
    desktopQuiet();
    m_pendingSwitch.clear();
    m_switchTimeout->stop();
    m_swipe.reset();
    m_state = State::Idle;
    m_progress = 0;
    m_fade = 0;
    m_toActivity.clear();
    m_holdDesktop = false;
    m_visibleRefs.clear();
    m_preloadQueue.clear();
    m_preloadTarget.clear();
    effects->makeOpenGLContextCurrent();
    m_freeze.clear();
    effects->addRepaintFull();
    publishState();
}

bool ActivitySlideEffect::slides(EffectWindow *w) const
{
    return !w->isDock() && !w->isOnScreenDisplay() && !w->isNotification();
}

ActivitySlideEffect::Side ActivitySlideEffect::sideOf(EffectWindow *w) const
{
    if (w->isOnAllActivities()) {
        return Side::Both;
    }
    const QStringList activities = w->activities();
    const bool from = activities.contains(m_fromActivity);
    const bool to = !m_toActivity.isEmpty() && activities.contains(m_toActivity);
    if (from && to) {
        return Side::Both;
    }
    return from ? Side::From : (to ? Side::To : Side::Neither);
}

qreal ActivitySlideEffect::offsetOf(Side side, LogicalOutput *screen) const
{
    const qreal width = screen->geometry().width();
    switch (side) {
    case Side::From:
        return -m_direction * m_progress * width;
    case Side::To:
        return m_direction * (1 - m_progress) * width;
    default:
        return 0;
    }
}

void ActivitySlideEffect::prePaintScreen(ScreenPrePaintData &data TPX_PRESENT_TIME_PARAM)
{
    if (isActive() && m_capturing == Capture::None && m_state != State::Idle) {
        data.mask |= PAINT_SCREEN_WITH_TRANSFORMED_WINDOWS;
    }
    effects->prePaintScreen(data TPX_PRESENT_TIME_ARG);
}

TPX_PAINT_RESULT ActivitySlideEffect::paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen)
{
    if (!isActive() || m_capturing != Capture::None || m_state == State::Idle) {
        TPX_PAINT(effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen));
    }

    // The slid scene leaves part of the screen uncovered; without this it shows the previous frame.
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    m_paintingScreen = screen;
    (void)effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    if (m_carried && m_carried->isOnCurrentActivity()) {
        WindowPaintData data;
        (void)effects->drawWindow(renderTarget, viewport, m_carried, PAINT_WINDOW_TRANSLUCENT | PAINT_WINDOW_TRANSFORMED, deviceRegion, data);
    }
    if (m_state == State::Preloading) {
        // The scene underneath is still painted, so Plasma keeps getting frames and redraws.
        drawImage(m_freeze, viewport, screen, 0, m_fade);
    }
    m_paintingScreen = nullptr;
    TPX_PAINT_DONE;
}

void ActivitySlideEffect::prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data TPX_PRESENT_TIME_PARAM)
{
    if (m_capturing == Capture::Desktop && !w->isDesktop()) {
        // Left out of the picture, so whatever they cover must still be painted.
        data.setTranslucent();
    }
    if (isActive() && m_capturing == Capture::None && m_state != State::Idle && slides(w)) {
        data.setTransformed();
    }
    if (w == m_carried) {
        // It is painted last, so what lies under it must still be painted.
        data.setTranslucent();
    }
    effects->prePaintWindow(view, w, data TPX_PRESENT_TIME_ARG);
}

TPX_PAINT_RESULT ActivitySlideEffect::paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data)
{
    if (m_capturing == Capture::Desktop) {
        if (w->isDesktop()) {
            TPX_PAINT(effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data));
        }
        TPX_PAINT_DONE;
    }
    if (drawsIndicatorOn(w)) {
        (void)effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);
        drawIndicator(viewport, w);
        TPX_PAINT_DONE;
    }
    if (m_capturing == Capture::Everything || !isActive() || !m_paintingScreen || m_state == State::Idle || m_state == State::Preloading) {
        TPX_PAINT(effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data));
    }
    if (w == m_carried) {
        TPX_PAINT_DONE;
    }
    if (w->isDesktop()) {
        paintDesktop(renderTarget, viewport, w, mask, deviceRegion, data);
        TPX_PAINT_DONE;
    }
    if (!slides(w)) {
        TPX_PAINT(effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data));
    }

    const Side side = sideOf(w);
    if (side == Side::Neither) {
        TPX_PAINT_DONE;
    }
    data.translate(offsetOf(side, m_paintingScreen));
    TPX_PAINT(effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data));
}

void ActivitySlideEffect::paintDesktop(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data)
{
    // Plasma's desktop window shows the current activity; the other side is its picture.
    for (const Side side : {Side::From, Side::To}) {
        const QString &activity = side == Side::From ? m_fromActivity : m_toActivity;
        const qreal offset = offsetOf(side, m_paintingScreen);
        if (activity.isEmpty() || std::abs(offset) >= m_paintingScreen->geometry().width()) {
            continue;
        }
        const auto look = m_desktopLook.find(activity);
        const bool hasLook = look != m_desktopLook.end();
        const bool live = activity == m_currentActivity;

        if (live && (!m_holdDesktop || !hasLook || m_state == State::Settling)) {
            WindowPaintData liveData = data;
            liveData.translate(offset);
            (void)effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, liveData);
        }
        if (hasLook && (!live || m_holdDesktop)) {
            drawImage(look->second, viewport, m_paintingScreen, offset, live && m_state == State::Settling ? m_fade : 1);
        }
    }
}

void ActivitySlideEffect::setIndicator(const QString &json)
{
    const QJsonObject root = QJsonDocument::fromJson(json.toUtf8()).object();
    const QJsonArray window = root.value(QStringLiteral("window")).toArray();
    const QJsonObject tabs = root.value(QStringLiteral("tabs")).toObject();
    if (window.size() != 2 || tabs.isEmpty()) {
        m_indicator.reset();
        updateDrawsIndicator();
        return;
    }

    Indicator indicator;
    indicator.window = QSizeF(window.at(0).toDouble(), window.at(1).toDouble());
    for (auto it = tabs.begin(); it != tabs.end(); ++it) {
        const QJsonArray r = it.value().toArray();
        if (r.size() == 4) {
            indicator.tabs[it.key()] = QRectF(r.at(0).toDouble(), r.at(1).toDouble(), r.at(2).toDouble(), r.at(3).toDouble());
        }
    }
    indicator.thickness = root.value(QStringLiteral("thickness")).toDouble(2);
    indicator.color = QColor(root.value(QStringLiteral("color")).toString());
    indicator.onTop = root.value(QStringLiteral("onTop")).toBool();
    m_indicator = std::move(indicator);

    updateDrawsIndicator();
    effects->addRepaintFull();
}

void ActivitySlideEffect::updateDrawsIndicator()
{
    // Tell the widget only once a panel of that size is found, or it would hide its bar for nothing.
    bool found = false;
    if (m_indicator) {
        const auto windows = effects->stackingOrder();
        found = std::any_of(windows.begin(), windows.end(), [this](EffectWindow *w) {
            return w->isDock() && std::abs(w->frameGeometry().width() - m_indicator->window.width()) < 1
                && std::abs(w->frameGeometry().height() - m_indicator->window.height()) < 1;
        });
    }
    if (found != m_slideState->drawsIndicator) {
        m_slideState->drawsIndicator = found;
        QDBusMessage signal = QDBusMessage::createSignal(s_statePath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        signal << QStringLiteral("io.github.doctorutsugi.ActivitySlide") << QVariantMap{{QStringLiteral("drawsIndicator"), found}} << QStringList();
        QDBusConnection::sessionBus().send(signal);
    }
}

bool ActivitySlideEffect::drawsIndicatorOn(EffectWindow *w) const
{
    if (!m_indicator || !w->isDock() || m_capturing != Capture::None) {
        return false;
    }
    const QRectF geometry = w->frameGeometry();
    return std::abs(geometry.width() - m_indicator->window.width()) < 1 && std::abs(geometry.height() - m_indicator->window.height()) < 1;
}

QRectF ActivitySlideEffect::indicatorRect() const
{
    QRectF tab;
    if (!m_byGesture || m_state == State::Idle || m_state == State::Preloading) {
        // Not dragged by the fingers: straight on the current activity's tab.
        const auto current = m_indicator->tabs.find(m_currentActivity);
        if (current == m_indicator->tabs.end()) {
            return {};
        }
        tab = current->second;
    } else {
        const auto from = m_indicator->tabs.find(m_fromActivity);
        if (from == m_indicator->tabs.end()) {
            return {};
        }
        const auto to = m_indicator->tabs.find(m_toActivity);
        const QRectF a = from->second;
        const qreal p = m_progress;
        if (to != m_indicator->tabs.end()) {
            const QRectF b = to->second;
            tab = QRectF(a.x() + (b.x() - a.x()) * p, a.y() + (b.y() - a.y()) * p,
                         a.width() + (b.width() - a.width()) * p, a.height() + (b.height() - a.height()) * p);
        } else {
            // No activity on that side: the bar only gives a little, like the desktop.
            const bool vertical = m_indicator->window.height() > m_indicator->window.width();
            const qreal shift = m_direction * p;
            tab = a.translated(vertical ? 0 : shift * a.width(), vertical ? shift * a.height() : 0);
        }
    }
    const qreal y = m_indicator->onTop ? tab.y() : tab.bottom() - m_indicator->thickness;
    return QRectF(tab.x(), y, tab.width(), m_indicator->thickness);
}

void ActivitySlideEffect::drawIndicator(const RenderViewport &viewport, EffectWindow *panel)
{
    const QRectF local = indicatorRect();
    if (local.isEmpty()) {
        return;
    }
    const QRectF rect = local.translated(panel->frameGeometry().topLeft());
    const qreal scale = viewport.scale();

    GLVertexBuffer *vbo = GLVertexBuffer::streamingBuffer();
    vbo->reset();
    vbo->setAttribLayout(std::span(GLVertexBuffer::GLVertex2DLayout), sizeof(GLVertex2D));
    const auto mapped = vbo->map<GLVertex2D>(6);
    if (!mapped) {
        return;
    }
    const auto map = *mapped;
    const float left = rect.left() * scale;
    const float top = rect.top() * scale;
    const float right = rect.right() * scale;
    const float bottom = rect.bottom() * scale;
    map[0] = GLVertex2D{.position = QVector2D(left, top), .texcoord = QVector2D()};
    map[1] = GLVertex2D{.position = QVector2D(right, bottom), .texcoord = QVector2D()};
    map[2] = GLVertex2D{.position = QVector2D(left, bottom), .texcoord = QVector2D()};
    map[3] = GLVertex2D{.position = QVector2D(left, top), .texcoord = QVector2D()};
    map[4] = GLVertex2D{.position = QVector2D(right, top), .texcoord = QVector2D()};
    map[5] = GLVertex2D{.position = QVector2D(right, bottom), .texcoord = QVector2D()};
    vbo->unmap();

    ShaderBinder binder(ShaderTrait::UniformColor);
    binder.shader()->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix());
    binder.shader()->setUniform(GLShader::ColorUniform::Color, m_indicator->color);
    vbo->bindArrays();
    vbo->draw(GL_TRIANGLES, 0, 6);
    vbo->unbindArrays();
}

void ActivitySlideEffect::drawImage(const Snapshots &images, const RenderViewport &viewport, LogicalOutput *screen, qreal offset, qreal opacity)
{
    const auto it = images.find(screen);
    if (it == images.end() || !it->second || !it->second->texture || opacity <= 0) {
        return;
    }

    GLVertexBuffer *vbo = GLVertexBuffer::streamingBuffer();
    vbo->reset();
    vbo->setAttribLayout(std::span(GLVertexBuffer::GLVertex2DLayout), sizeof(GLVertex2D));
    const auto mapped = vbo->map<GLVertex2D>(6);
    if (!mapped) {
        return;
    }
    const auto map = *mapped;

    const qreal scale = viewport.scale();
    const RectF geometry = screen->geometryF();
    const float left = (geometry.x() + offset) * scale;
    const float top = geometry.y() * scale;
    const float right = left + geometry.width() * scale;
    const float bottom = top + geometry.height() * scale;

    // Framebuffer textures are stored bottom-up.
    map[0] = GLVertex2D{.position = QVector2D(left, top), .texcoord = QVector2D(0.0, 1.0)};
    map[1] = GLVertex2D{.position = QVector2D(right, bottom), .texcoord = QVector2D(1.0, 0.0)};
    map[2] = GLVertex2D{.position = QVector2D(left, bottom), .texcoord = QVector2D(0.0, 0.0)};
    map[3] = GLVertex2D{.position = QVector2D(left, top), .texcoord = QVector2D(0.0, 1.0)};
    map[4] = GLVertex2D{.position = QVector2D(right, top), .texcoord = QVector2D(1.0, 1.0)};
    map[5] = GLVertex2D{.position = QVector2D(right, bottom), .texcoord = QVector2D(1.0, 0.0)};
    vbo->unmap();

    const bool translucent = opacity < 1;
    ShaderBinder binder(translucent ? ShaderTrait::MapTexture | ShaderTrait::Modulate : ShaderTrait::MapTexture);
    binder.shader()->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix());
    if (translucent) {
        binder.shader()->setUniform(GLShader::Vec4Uniform::ModulationConstant, QVector4D(opacity, opacity, opacity, opacity));
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }

    it->second->texture->bind();
    vbo->bindArrays();
    vbo->draw(GL_TRIANGLES, 0, 6);
    vbo->unbindArrays();
    it->second->texture->unbind();

    if (translucent) {
        glDisable(GL_BLEND);
    }
}

} // namespace KWin

#include "moc_activityslideeffect.cpp"
