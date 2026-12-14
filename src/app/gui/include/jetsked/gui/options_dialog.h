// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// The options dialog: edits a copy of jetsked::Settings, plus the secrets
// kept in the keyring. Rewrite of AirScout/OptionsDlg.cs for the settings
// JetSked has so far. The dialog saves nothing: after exec() == Accepted the
// caller saves settings() and passes secretChanges() to applySecretChanges().

#include "jetsked/core/settings.h"
#include "jetsked/gui/secret_store.h"

#include <QDialog>
#include <QString>

#include <optional>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QTabWidget;
class QTimer;
QT_END_NAMESPACE

namespace jetsked::gui {

class OptionsDialog : public QDialog {
    Q_OBJECT
public:
    /// Reads the secrets from \p secrets asynchronously; \p secrets must
    /// outlive the dialog.
    OptionsDialog(const Settings &settings, SecretStore &secrets, QWidget *parent = nullptr);

    /// The edited settings (only meaningful while isInputValid()).
    [[nodiscard]] Settings settings() const;
    /// The secrets the user changed.
    [[nodiscard]] SecretChanges secretChanges() const;
    /// An error message for the first invalid field, or nullopt.
    [[nodiscard]] std::optional<QString> inputError() const;
    [[nodiscard]] bool isInputValid() const { return !inputError(); }

    // For tests.
    [[nodiscard]] QTabWidget *tabs() const noexcept { return m_tabs; }
    [[nodiscard]] QComboBox *modelCombo() const noexcept { return m_model; }
    [[nodiscard]] QLineEdit *mirrorEdit() const noexcept { return m_mirror; }
    [[nodiscard]] QCheckBox *bestCaseBox() const noexcept { return m_best_case; }
    [[nodiscard]] QLineEdit *serverNameEdit() const noexcept { return m_server_name; }
    [[nodiscard]] QSpinBox *udpPortBox() const noexcept { return m_udp_port; }
    [[nodiscard]] QLineEdit *webAddressEdit() const noexcept { return m_web_address; }
    [[nodiscard]] QSpinBox *webPortBox() const noexcept { return m_web_port; }
    [[nodiscard]] QLineEdit *thunderforestKeyEdit() const noexcept { return m_tf_key; }
    [[nodiscard]] QLineEdit *openSkySecretEdit() const noexcept { return m_os_secret; }
    [[nodiscard]] QCheckBox *receiverBox() const noexcept { return m_use_receiver; }
    [[nodiscard]] QLineEdit *receiverUrlEdit() const noexcept { return m_receiver_url; }
    [[nodiscard]] QCheckBox *adsbLolBox() const noexcept { return m_use_adsblol; }
    [[nodiscard]] QCheckBox *openSkyBox() const noexcept { return m_use_opensky; }
    [[nodiscard]] QLineEdit *openSkyIdEdit() const noexcept { return m_os_id; }
    [[nodiscard]] QSpinBox *openSkyRadiusBox() const noexcept { return m_os_radius; }
    [[nodiscard]] QSpinBox *openSkyIntervalBox() const noexcept { return m_os_interval; }
    [[nodiscard]] QLabel *openSkyEstimateLabel() const noexcept { return m_os_estimate; }
    /// Fires when the keyring has not answered in time; it then enables the
    /// secret fields still waiting.
    [[nodiscard]] QTimer *keyringTimer() const noexcept { return m_keyring_timer; }
    [[nodiscard]] QLabel *keyringStatusLabel() const noexcept { return m_keyring_status; }

    /// Open the dialog on the Plane Feeds page.
    void showFeedsPage();
    /// Open the dialog on the Chat page.
    void showChatPage();
    [[nodiscard]] QLineEdit *kstCallEdit() const noexcept { return m_kst_call; }
    [[nodiscard]] QLineEdit *kstPasswordEdit() const noexcept { return m_kst_password; }
    [[nodiscard]] QComboBox *kstRoomCombo() const noexcept { return m_kst_room; }

    /// Open the dialog on the Hamlib page (rotctld, rigctld).
    void showHamlibPage();
    [[nodiscard]] QLineEdit *rotatorHostEdit() const noexcept { return m_rot_host; }
    [[nodiscard]] QSpinBox *rotatorPortBox() const noexcept { return m_rot_port; }
    [[nodiscard]] QSpinBox *rotatorIntervalBox() const noexcept { return m_rot_interval; }
    [[nodiscard]] QDoubleSpinBox *rotatorMinAngleBox() const noexcept { return m_rot_min_angle; }
    [[nodiscard]] QCheckBox *rotatorElevationBox() const noexcept { return m_rot_elevation; }
    [[nodiscard]] QLineEdit *rigHostEdit() const noexcept { return m_rig_host; }
    [[nodiscard]] QSpinBox *rigPortBox() const noexcept { return m_rig_port; }

    void accept() override;

private:
    /// A secret field: what the keyring had, and whether the user touched it.
    struct SecretField {
        QLineEdit *edit = nullptr;
        std::optional<QString> loaded;
        bool edited = false;
    };

    QWidget *elevationPage(const Settings &s);
    QWidget *serverPage(const Settings &s);
    QWidget *mapPage();
    QWidget *feedsPage(const Settings &s);
    QWidget *chatPage(const Settings &s);
    QWidget *hamlibPage(const Settings &s);
    QLineEdit *secretEdit(SecretField &field, QWidget *parent);
    void loadSecret(SecretField &field, const QString &key);
    void keyringTimedOut();
    void updateState();
    void updateOpenSkyEstimate();
    [[nodiscard]] bool receiverComplete() const;
    [[nodiscard]] bool openSkyComplete() const;
    [[nodiscard]] static std::optional<QString> changed(const SecretField &field);

    Settings m_base;
    SecretStore &m_secrets;
    QTabWidget *m_tabs = nullptr;
    QComboBox *m_model = nullptr;
    QLineEdit *m_mirror = nullptr;
    QCheckBox *m_best_case = nullptr;
    QLineEdit *m_server_name = nullptr;
    QSpinBox *m_udp_port = nullptr;
    QLineEdit *m_web_address = nullptr;
    QSpinBox *m_web_port = nullptr;
    QLineEdit *m_tf_key = nullptr;
    QLineEdit *m_os_secret = nullptr;
    QCheckBox *m_use_receiver = nullptr;
    QLineEdit *m_receiver_url = nullptr;
    QCheckBox *m_use_adsblol = nullptr;
    QCheckBox *m_use_opensky = nullptr;
    QLineEdit *m_os_id = nullptr;
    QSpinBox *m_os_radius = nullptr;
    QSpinBox *m_os_interval = nullptr;
    QLabel *m_os_estimate = nullptr; ///< credits a day; dark red over the quota
    geo::GeoPoint m_os_centre;       ///< my locator, else 50° N: the box's size depends on the latitude
    QWidget *m_feeds_page = nullptr;
    QLabel *m_receiver_note = nullptr; ///< "stays off until …" (UX.md rule 1)
    QLabel *m_opensky_note = nullptr;
    SecretField m_tf;
    SecretField m_os;
    SecretField m_kst;
    QWidget *m_chat_page = nullptr;
    QLineEdit *m_kst_call = nullptr;
    QLineEdit *m_kst_password = nullptr;
    QComboBox *m_kst_room = nullptr;
    QWidget *m_hamlib_page = nullptr;
    QLineEdit *m_rot_host = nullptr;
    QSpinBox *m_rot_port = nullptr;
    QSpinBox *m_rot_interval = nullptr;
    QDoubleSpinBox *m_rot_min_angle = nullptr;
    QCheckBox *m_rot_elevation = nullptr;
    QLineEdit *m_rig_host = nullptr;
    QSpinBox *m_rig_port = nullptr;
    QLabel *m_error = nullptr;
    QLabel *m_keyring_status = nullptr;
    QTimer *m_keyring_timer = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};

/// Settings validation shared by the options dialog and the first-run wizard.
namespace settings_check {
/// https base URL with a host, no query, fragment or user info; returned
/// ending in "/". Same rule as Settings::load.
[[nodiscard]] std::optional<QString> normalizedMirror(const QString &text);
/// 1–16 printable ASCII characters, no space or '"' (Server_Name).
[[nodiscard]] bool isServerName(const QString &name);
/// "localhost" or an IPv4/IPv6 address, as WebServer::start accepts.
[[nodiscard]] bool isWebAddress(const QString &address);
/// An IPv4/IPv6 address or a DNS host name (rotctld, rigctld).
[[nodiscard]] bool isHost(const QString &host);
} // namespace settings_check

} // namespace jetsked::gui
