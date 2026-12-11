/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "backend.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

static const QStringList DIRECTIONS = {QStringLiteral("up"), QStringLiteral("down"), QStringLiteral("left"), QStringLiteral("right")};

static QString key(int fingers, const QString &dir)
{
    return QString::number(fingers) + QLatin1Char('-') + dir;
}

static QDBusMessage kwinEffects(const QString &method, const QString &effect)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"),
                                                      QStringLiteral("org.kde.kwin.Effects"), method);
    msg << effect;
    return QDBusConnection::sessionBus().call(msg);
}

QVariantMap Backend::load() const
{
    KConfig kwinrc(QStringLiteral("kwinrc"));
    const KConfigGroup plugins = kwinrc.group(QStringLiteral("Plugins"));
    QVariantMap slotMap;

    auto fingersOf = [&](const QString &effect) {
        return kwinrc.group(QStringLiteral("Effect-") + effect).readEntry("FingerCount", 3);
    };

    if (plugins.readEntry("trackpadexposeEnabled", false)) {
        slotMap[key(fingersOf(QStringLiteral("trackpadexpose")), QStringLiteral("up"))] = QVariantMap{{QStringLiteral("action"), QStringLiteral("expose")}};
    }
    if (plugins.readEntry("trackpadshowdesktopEnabled", false)) {
        slotMap[key(fingersOf(QStringLiteral("trackpadshowdesktop")), QStringLiteral("down"))] = QVariantMap{{QStringLiteral("action"), QStringLiteral("showdesktop")}};
    }
    if (plugins.readEntry("activityslideEnabled", false)) {
        const int f = fingersOf(QStringLiteral("activityslide"));
        slotMap[key(f, QStringLiteral("left"))] = QVariantMap{{QStringLiteral("action"), QStringLiteral("activities")}};
        slotMap[key(f, QStringLiteral("right"))] = QVariantMap{{QStringLiteral("action"), QStringLiteral("activities")}};
    }
    // The single-purpose volume effect of v0.2.0 becomes two volume gestures.
    if (plugins.readEntry("trackpadvolumeEnabled", false)) {
        slotMap[key(4, QStringLiteral("up"))] = QVariantMap{{QStringLiteral("action"), QStringLiteral("volume")}};
        slotMap[key(4, QStringLiteral("down"))] = QVariantMap{{QStringLiteral("action"), QStringLiteral("volume")}};
    }
    if (plugins.readEntry("trackpadactionsEnabled", false)) {
        const QString json = kwinrc.group(QStringLiteral("Effect-trackpadactions")).readEntry("Gestures", QString());
        for (const QJsonValue &v : QJsonDocument::fromJson(json.toUtf8()).array()) {
            const QJsonObject o = v.toObject();
            slotMap[key(o.value(QStringLiteral("fingers")).toInt(3), o.value(QStringLiteral("direction")).toString())] = o.toVariantMap();
        }
    }

    const KConfigGroup desktops = kwinrc.group(QStringLiteral("Desktops"));
    const int count = desktops.readEntry("Number", 1);
    const int rows = std::max(1, desktops.readEntry("Rows", 1));
    const int columns = (count + rows - 1) / rows;

    return {
        {QStringLiteral("slots"), slotMap},
        {QStringLiteral("overview"), plugins.readEntry("overviewEnabled", true)},
        {QStringLiteral("desktopColumns"), columns},
        {QStringLiteral("desktopRows"), rows},
    };
}

QString Backend::save(const QVariantMap &slotMap, bool overview)
{
    KSharedConfig::Ptr kwinrc = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    KConfigGroup plugins = kwinrc->group(QStringLiteral("Plugins"));

    QMap<QString, int> fingers; // animated effect -> finger count, absent = off
    QJsonArray custom;
    for (int f = 3; f <= 5; ++f) {
        for (const QString &dir : DIRECTIONS) {
            const QVariantMap s = slotMap.value(key(f, dir)).toMap();
            const QString action = s.value(QStringLiteral("action")).toString();
            if (action == QLatin1String("expose")) {
                fingers[QStringLiteral("trackpadexpose")] = f;
            } else if (action == QLatin1String("showdesktop")) {
                fingers[QStringLiteral("trackpadshowdesktop")] = f;
            } else if (action == QLatin1String("activities")) {
                fingers[QStringLiteral("activityslide")] = f;
            } else if (!action.isEmpty() && action != QLatin1String("none")) {
                QJsonObject o = QJsonObject::fromVariantMap(s);
                o[QStringLiteral("fingers")] = f;
                o[QStringLiteral("direction")] = dir;
                custom.append(o);
            }
        }
    }

    const QStringList animated = {QStringLiteral("trackpadexpose"), QStringLiteral("trackpadshowdesktop"), QStringLiteral("activityslide")};
    QStringList reload;
    for (const QString &effect : animated) {
        KConfigGroup g = kwinrc->group(QStringLiteral("Effect-") + effect);
        const bool on = fingers.contains(effect);
        if (on != plugins.readEntry(effect + QStringLiteral("Enabled"), false) || (on && g.readEntry("FingerCount", 3) != fingers[effect])) {
            reload << effect;
        }
        plugins.writeEntry(effect + QStringLiteral("Enabled"), on);
        if (on) {
            g.writeEntry("FingerCount", fingers[effect]);
        }
    }
    kwinrc->group(QStringLiteral("Effect-trackpadactions")).writeEntry("Gestures", QString::fromUtf8(QJsonDocument(custom).toJson(QJsonDocument::Compact)));
    plugins.writeEntry("trackpadactionsEnabled", !custom.isEmpty());
    plugins.writeEntry("trackpadvolumeEnabled", false);
    plugins.writeEntry("overviewEnabled", overview);
    kwinrc->sync();

    // Gestures are registered when an effect loads, so a changed one is loaded again.
    for (const QString &effect : reload) {
        kwinEffects(QStringLiteral("unloadEffect"), effect);
        if (fingers.contains(effect)) {
            kwinEffects(QStringLiteral("loadEffect"), effect);
        }
    }
    kwinEffects(QStringLiteral("unloadEffect"), QStringLiteral("trackpadvolume"));
    kwinEffects(QStringLiteral("unloadEffect"), QStringLiteral("trackpadactions"));
    if (!custom.isEmpty()) {
        kwinEffects(QStringLiteral("loadEffect"), QStringLiteral("trackpadactions"));
    }
    kwinEffects(overview ? QStringLiteral("loadEffect") : QStringLiteral("unloadEffect"), QStringLiteral("overview"));

    QDBusMessage reconf = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"),
                                                         QStringLiteral("org.kde.KWin"), QStringLiteral("reconfigure"));
    const QDBusMessage reply = QDBusConnection::sessionBus().call(reconf);
    return reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : QString();
}

QVariantList Backend::shortcuts() const
{
    QVariantList out;
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.kde.kglobalaccel"), QStringLiteral("/kglobalaccel"),
                                                       QStringLiteral("org.kde.KGlobalAccel"), QStringLiteral("allComponents"));
    const QDBusReply<QList<QDBusObjectPath>> components = QDBusConnection::sessionBus().call(call);
    if (!components.isValid()) {
        return out;
    }
    for (const QDBusObjectPath &path : components.value()) {
        QDBusInterface comp(QStringLiteral("org.kde.kglobalaccel"), path.path(), QStringLiteral("org.kde.kglobalaccel.Component"));
        const QString unique = comp.property("uniqueName").toString();
        const QString friendly = comp.property("friendlyName").toString();
        const QDBusReply<QStringList> names = comp.call(QStringLiteral("shortcutNames"));
        if (!names.isValid()) {
            continue;
        }
        for (const QString &name : names.value()) {
            out << QVariantMap{
                {QStringLiteral("component"), unique},
                {QStringLiteral("shortcut"), name},
                {QStringLiteral("label"), (friendly.isEmpty() ? unique : friendly) + QStringLiteral(": ") + name},
            };
        }
    }
    return out;
}
