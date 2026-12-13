// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "mainwindow.h"

#include "jetsked/gui/about_dialog.h"
#include "jetsked/version.h"

#include <QApplication>
#include <QLabel>
#include <QMenuBar>

namespace jetsked::app {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(tr("JetSked %1").arg(QString::fromLatin1(jetsked::kVersion)));
    auto *label = new QLabel(tr("JetSked is under construction."), this);
    label->setAlignment(Qt::AlignCenter);
    setCentralWidget(label);
    resize(800, 600);

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&About JetSked"), this, &MainWindow::showAbout);
    help->addAction(tr("About &Qt"), qApp, &QApplication::aboutQt);
}

void MainWindow::showAbout()
{
    jetsked::gui::AboutDialog dlg(this);
    dlg.exec();
}

} // namespace jetsked::app
