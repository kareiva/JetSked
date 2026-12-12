// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <QMainWindow>

namespace jetsked::app {

/// Placeholder main window. The real UI (map, path, planes, charts) arrives in
/// Milestone 6.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

private:
    void showAbout();
};

} // namespace jetsked::app
