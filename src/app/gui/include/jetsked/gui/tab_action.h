// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// A checkable menu action that mirrors one tab of a tab widget, like
// View ▸ Profile: terrain and line of sight for the chart tabs.

#include <QtGlobal>

QT_BEGIN_NAMESPACE
class QAction;
class QTabWidget;
QT_END_NAMESPACE

namespace jetsked::gui {

/// Checking `action` shows tab `index`, unchecking it goes back to the first
/// tab; the action stays checked while that tab is shown, however it was
/// chosen. Only the user's own toggles move the tabs: a click on a third tab
/// unchecks the action without sending the tabs back to the first one.
void linkTabToAction(QTabWidget *tabs, int index, QAction *action);

} // namespace jetsked::gui
