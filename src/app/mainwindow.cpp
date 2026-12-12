// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "mainwindow.h"

#include "jetsked/version.h"

#include <QApplication>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>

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
    QMessageBox::about(
        this, tr("About JetSked"),
        tr("<h3>JetSked %1</h3>"
           "<p>Aircraft-scatter propagation prediction for amateur radio.</p>"
           "<p>Copyright © 2026 The JetSked contributors.<br>"
           "JetSked is free software, licensed under the GNU General Public License, "
           "version 3 only. It comes with ABSOLUTELY NO WARRANTY.</p>"
           "<p>JetSked is a modified, rewritten version of "
           "<a href=\"https://github.com/dl2alf/AirScout\">AirScout</a> by DL2ALF.</p>"
           "<p><a href=\"https://github.com/kareiva/JetSked\">github.com/kareiva/JetSked</a></p>")
            .arg(QString::fromLatin1(jetsked::kVersionFull)));
}

} // namespace jetsked::app
