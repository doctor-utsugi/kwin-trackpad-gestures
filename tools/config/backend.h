/*
    SPDX-FileCopyrightText: 2026 doctor-utsugi

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>
#include <QVariant>

// Reads and writes the gesture setup in kwinrc and tells KWin to apply it.
class Backend : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // {slots: {"3-up": {...}, ...}, overview: bool, desktopColumns: int, desktopRows: int}
    Q_INVOKABLE QVariantMap load() const;
    Q_INVOKABLE QString save(const QVariantMap &slotMap, bool overview);
    // [{component, shortcut, label}] for every global shortcut KDE knows about.
    Q_INVOKABLE QVariantList shortcuts() const;
};
