// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#include "jetsked/gui/tab_action.h"

#include <QAction>
#include <QTabWidget>

namespace jetsked::gui {

void linkTabToAction(QTabWidget *tabs, int index, QAction *action)
{
    action->setCheckable(true);
    action->setChecked(tabs->currentIndex() == index);
    // triggered, not toggled: toggled also fires for the setChecked below,
    // so leaving the tab for any other one jumped back to the first tab
    QObject::connect(action, &QAction::triggered, tabs, [tabs, index](bool on) {
        if (on)
            tabs->setCurrentIndex(index);
        else if (tabs->currentIndex() == index)
            tabs->setCurrentIndex(0);
    });
    QObject::connect(tabs, &QTabWidget::currentChanged, action,
                     [action, index](int i) { action->setChecked(i == index); });
}

} // namespace jetsked::gui
