// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/disclaimer_dialog.h"

#include "jetsked/planefeeds/iplanefeed.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace jetsked::gui {

FeedDescriptor FeedDescriptor::from(const planefeeds::IPlaneFeed &feed)
{
    return FeedDescriptor{
        .name = feed.name(), .version = feed.version(), .info = feed.info(), .disclaimer = feed.disclaimer()};
}

QString DisclaimerAcceptance::key() const
{
    return QStringLiteral("%1/%2").arg(feed_name, feed_version);
}

bool needsAcceptance(const FeedDescriptor &feed, const QStringList &accepted_keys)
{
    if (feed.disclaimer.trimmed().isEmpty())
        return false;
    return !accepted_keys.contains(
        DisclaimerAcceptance{.feed_name = feed.name, .feed_version = feed.version}.key());
}

DisclaimerDialog::DisclaimerDialog(const FeedDescriptor &feed, QWidget *parent)
    : QDialog(parent), m_feed(feed)
{
    setWindowTitle(tr("Plane Feed Terms"));
    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(tr("Before %1 (version %2) can be used, read its terms of use and accept them.")
                                 .arg(feed.name, feed.version),
                             this);
    intro->setWordWrap(true);
    intro->setTextFormat(Qt::PlainText);
    layout->addWidget(intro);

    auto *text = new QPlainTextEdit(this); // plain text: the feed's terms are not markup
    text->setReadOnly(true);
    text->setPlainText(feed.disclaimer);
    layout->addWidget(text, 1);

    m_confirm = new QCheckBox(tr("I have read these terms and accept them."), this);
    layout->addWidget(m_confirm);

    auto *buttons = new QDialogButtonBox(this);
    m_accept = buttons->addButton(tr("&Accept"), QDialogButtonBox::AcceptRole);
    m_decline = buttons->addButton(tr("&Decline"), QDialogButtonBox::RejectRole);
    m_accept->setEnabled(false);
    m_decline->setDefault(true);
    layout->addWidget(buttons);

    connect(m_confirm, &QCheckBox::toggled, m_accept, &QPushButton::setEnabled);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (m_confirm->isChecked())
            accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(560, 420);
}

std::optional<DisclaimerAcceptance> DisclaimerDialog::acceptance() const
{
    if (result() != QDialog::Accepted || !m_confirm->isChecked())
        return std::nullopt;
    return DisclaimerAcceptance{.feed_name = m_feed.name, .feed_version = m_feed.version};
}

std::optional<DisclaimerAcceptance> DisclaimerDialog::ask(const FeedDescriptor &feed, QWidget *parent)
{
    DisclaimerDialog dialog(feed, parent);
    dialog.exec();
    return dialog.acceptance();
}

} // namespace jetsked::gui
