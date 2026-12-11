/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "trackpadactionseffect.h"

#include "effect/effecthandler.h"

#include <KConfigGroup>

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>

#include <cmath>

namespace KWin
{

// Fraction of the swipe that makes one volume or brightness step.
static constexpr qreal STEP = 0.12;

static void invokeShortcut(const QString &component, const QString &name)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.kglobalaccel"),
                                                      QStringLiteral("/component/") + component,
                                                      QStringLiteral("org.kde.kglobalaccel.Component"),
                                                      QStringLiteral("invokeShortcut"));
    msg << name;
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
}

static SwipeDirection parseDirection(const QString &name)
{
    if (name == QLatin1String("down")) {
        return SwipeDirection::Down;
    }
    if (name == QLatin1String("left")) {
        return SwipeDirection::Left;
    }
    if (name == QLatin1String("right")) {
        return SwipeDirection::Right;
    }
    return SwipeDirection::Up;
}

TrackpadActionsEffect::TrackpadActionsEffect()
    : m_idle(new QTimer(this))
{
    // A cancelled swipe never triggers its action, so a pause also ends the stepping.
    m_idle->setSingleShot(true);
    m_idle->setInterval(400);
    connect(m_idle, &QTimer::timeout, this, [this] {
        for (Binding *b : std::as_const(m_bindings)) {
            b->steps = 0;
        }
    });
    reconfigure(ReconfigureAll);
}

TrackpadActionsEffect::~TrackpadActionsEffect()
{
    clear();
}

bool TrackpadActionsEffect::supported()
{
    return true;
}

bool TrackpadActionsEffect::isActive() const
{
    return false;
}

void TrackpadActionsEffect::clear()
{
    // Deleting the action is what unregisters its gesture in KWin.
    for (Binding *b : std::as_const(m_bindings)) {
        delete b->trigger;
        delete b;
    }
    m_bindings.clear();
}

void TrackpadActionsEffect::reconfigure(ReconfigureFlags)
{
    clear();
    const KConfigGroup group = effects->config()->group(QStringLiteral("Effect-trackpadactions"));
    const QJsonArray list = QJsonDocument::fromJson(group.readEntry("Gestures", QString()).toUtf8()).array();

    for (const QJsonValue &value : list) {
        const QJsonObject o = value.toObject();
        auto *b = new Binding;
        b->fingers = o.value(QStringLiteral("fingers")).toInt(3);
        b->direction = parseDirection(o.value(QStringLiteral("direction")).toString());
        b->action = o.value(QStringLiteral("action")).toString();
        b->component = o.value(QStringLiteral("component")).toString();
        b->shortcut = o.value(QStringLiteral("shortcut")).toString();
        b->command = o.value(QStringLiteral("command")).toString();
        if (b->action.isEmpty() || b->fingers < 3 || b->fingers > 5) {
            delete b;
            continue;
        }
        b->trigger = new QAction(this);
        connect(b->trigger, &QAction::triggered, this, [this, b] {
            onRelease(*b);
        });
        effects->registerTouchpadSwipeShortcut(b->direction, b->fingers, b->trigger, [this, b](qreal progress) {
            onProgress(*b, progress);
        });
        m_bindings.append(b);
    }
}

void TrackpadActionsEffect::onProgress(Binding &b, qreal progress)
{
    if (b.action != QLatin1String("volume") && b.action != QLatin1String("brightness")) {
        return;
    }
    m_idle->start();
    const int target = int(std::floor(progress / STEP));
    while (b.steps < target) {
        step(b, 1);
        ++b.steps;
    }
    while (b.steps > target) {
        step(b, -1);
        --b.steps;
    }
}

void TrackpadActionsEffect::onRelease(Binding &b)
{
    b.steps = 0;
    if (b.action == QLatin1String("shortcut") && !b.component.isEmpty()) {
        invokeShortcut(b.component, b.shortcut);
    } else if (b.action == QLatin1String("command") && !b.command.isEmpty()) {
        QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), b.command});
    }
}

void TrackpadActionsEffect::step(const Binding &b, int sign)
{
    // Up and right make it louder or brighter; down and left the opposite.
    const bool positive = b.direction == SwipeDirection::Up || b.direction == SwipeDirection::Right;
    const bool raise = (sign > 0) == positive;
    if (b.action == QLatin1String("volume")) {
        invokeShortcut(QStringLiteral("kmix"), raise ? QStringLiteral("increase_volume") : QStringLiteral("decrease_volume"));
    } else {
        invokeShortcut(QStringLiteral("org_kde_powerdevil"),
                       raise ? QStringLiteral("Increase Screen Brightness") : QStringLiteral("Decrease Screen Brightness"));
    }
}

} // namespace KWin
