/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadvolumeeffect.h"

#include "effect/effecthandler.h"

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QTimer>

#include <cmath>

namespace KWin
{

// Fraction of the swipe that makes one volume step.
static constexpr qreal STEP = 0.12;

TrackpadVolumeEffect::TrackpadVolumeEffect()
    : m_upAction(new QAction(this))
    , m_downAction(new QAction(this))
    , m_idle(new QTimer(this))
{
    // A cancelled swipe never triggers its action, so a pause also ends it.
    m_idle->setSingleShot(true);
    m_idle->setInterval(400);
    connect(m_idle, &QTimer::timeout, this, &TrackpadVolumeEffect::reset);
    connect(m_upAction, &QAction::triggered, this, &TrackpadVolumeEffect::reset);
    connect(m_downAction, &QAction::triggered, this, &TrackpadVolumeEffect::reset);

    effects->registerTouchpadSwipeShortcut(SwipeDirection::Up, 4, m_upAction, [this](qreal progress) {
        onProgress(progress, 1);
    });
    effects->registerTouchpadSwipeShortcut(SwipeDirection::Down, 4, m_downAction, [this](qreal progress) {
        onProgress(progress, -1);
    });
}

bool TrackpadVolumeEffect::supported()
{
    return true;
}

bool TrackpadVolumeEffect::isActive() const
{
    return false;
}

void TrackpadVolumeEffect::onProgress(qreal progress, int direction)
{
    m_idle->start();
    const int target = int(std::floor(progress / STEP)) * direction;
    while (m_steps < target) {
        step(1);
        ++m_steps;
    }
    while (m_steps > target) {
        step(-1);
        --m_steps;
    }
}

void TrackpadVolumeEffect::reset()
{
    m_idle->stop();
    m_steps = 0;
}

void TrackpadVolumeEffect::step(int direction)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.kglobalaccel"),
                                                      QStringLiteral("/component/kmix"),
                                                      QStringLiteral("org.kde.kglobalaccel.Component"),
                                                      QStringLiteral("invokeShortcut"));
    msg << (direction > 0 ? QStringLiteral("increase_volume") : QStringLiteral("decrease_volume"));
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
}

} // namespace KWin
