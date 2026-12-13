// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The terms of a plane feed, which the user must accept before the feed is
// used (AGENTS.md §1 rule 4; upstream IPlaneFeedPlugin.Disclaimer /
// DisclaimerAccepted and AirScout/PlaneFeedDisclaimerDlg.cs). Acceptance is
// remembered per feed name and version, so a new version of a feed's terms
// is asked for again.

#include <QDialog>
#include <QString>
#include <QStringList>

#include <optional>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QPushButton;
QT_END_NAMESPACE

namespace jetsked::planefeeds {
class IPlaneFeed;
}

namespace jetsked::gui {

/// What the GUI shows of a feed, copied from its IPlaneFeed.
struct FeedDescriptor {
    QString name;
    QString version;
    QString info;
    QString disclaimer; ///< empty: nothing to accept (e.g. the user's own receiver)

    [[nodiscard]] static FeedDescriptor from(const planefeeds::IPlaneFeed &feed);
    bool operator==(const FeedDescriptor &) const = default;
};

/// The user accepted the terms of one feed version.
struct DisclaimerAcceptance {
    QString feed_name;
    QString feed_version;

    /// "<name>/<version>": the form to remember in a list of accepted terms.
    [[nodiscard]] QString key() const;
    bool operator==(const DisclaimerAcceptance &) const = default;
};

/// Whether \p feed has terms that are not in \p accepted_keys (DisclaimerAcceptance::key()).
[[nodiscard]] bool needsAcceptance(const FeedDescriptor &feed, const QStringList &accepted_keys);

class DisclaimerDialog : public QDialog {
    Q_OBJECT
public:
    explicit DisclaimerDialog(const FeedDescriptor &feed, QWidget *parent = nullptr);

    /// Set only after the user ticked the box and pressed Accept.
    [[nodiscard]] std::optional<DisclaimerAcceptance> acceptance() const;

    /// Show the dialog modally; the acceptance, or nullopt if declined.
    [[nodiscard]] static std::optional<DisclaimerAcceptance> ask(const FeedDescriptor &feed,
                                                                 QWidget *parent = nullptr);

    [[nodiscard]] QCheckBox *confirmBox() const noexcept { return m_confirm; }
    [[nodiscard]] QPushButton *acceptButton() const noexcept { return m_accept; }
    [[nodiscard]] QPushButton *declineButton() const noexcept { return m_decline; }

private:
    FeedDescriptor m_feed;
    QCheckBox *m_confirm = nullptr;
    QPushButton *m_accept = nullptr;
    QPushButton *m_decline = nullptr;
};

} // namespace jetsked::gui
