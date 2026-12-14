// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/options_dialog.h"

#include "jetsked/core/callsign.h"
#include "jetsked/core/maidenhead.h"
#include "jetsked/elevation/downloader.h"
#include "jetsked/elevation/model.h"
#include "jetsked/net/kst/protocol.h"
#include "jetsked/planefeeds/opensky_feed.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>

namespace jetsked::gui {

namespace settings_check {

std::optional<QString> normalizedMirror(const QString &text)
{
    QUrl url(text.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != u"https" || url.host().isEmpty() || url.hasQuery() ||
        url.hasFragment() || !url.userInfo().isEmpty())
        return std::nullopt;
    if (!url.path().endsWith(u'/'))
        url.setPath(url.path() + u'/');
    return url.toString();
}

bool isServerName(const QString &name)
{
    if (name.isEmpty() || name.size() > 16)
        return false;
    return std::ranges::all_of(name,
                               [](QChar c) { return c.unicode() > 0x20 && c.unicode() < 0x7F && c != u'"'; });
}

bool isWebAddress(const QString &address)
{
    const QString text = address.trimmed();
    if (text.compare(u"localhost", Qt::CaseInsensitive) == 0)
        return true;
    QHostAddress a;
    return a.setAddress(text);
}

bool isHost(const QString &host)
{
    const QString text = host.trimmed();
    if (QHostAddress a; a.setAddress(text))
        return true;
    // a DNS name: labels of letters, digits and inner hyphens
    static const QRegularExpression name(
        QStringLiteral(R"(^(?=.{1,253}\.?$)[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)"
                       R"((?:\.[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)*\.?$)"));
    return name.match(text).hasMatch();
}

} // namespace settings_check

namespace {

/// The address in an address field; empty means this computer.
QString hostOrLocal(const QLineEdit *edit)
{
    const QString text = edit->text().trimmed();
    return text.isEmpty() ? QStringLiteral("127.0.0.1") : text;
}

/// How long a secret field waits for the keyring before it unlocks anyway.
constexpr std::chrono::seconds kKeyringTimeout{10};

QLabel *note(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
}

// A tab page inside a scroll area. Without it a page taller than the dialog
// is squeezed, and word-wrapped notes are drawn over each other.
QScrollArea *scrollable(QWidget *page, QWidget *parent)
{
    auto *area = new QScrollArea(parent);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidget(page);
    return area;
}

QSpinBox *portBox(quint16 value, QWidget *parent)
{
    auto *b = new QSpinBox(parent);
    b->setRange(1, 65535);
    b->setValue(value);
    return b;
}

} // namespace

OptionsDialog::OptionsDialog(const Settings &settings, SecretStore &secrets, QWidget *parent)
    : QDialog(parent), m_base(settings), m_secrets(secrets),
      m_os_centre(maidenhead::toLatLon(settings.my_loc.toStdString())
                      .value_or(geo::GeoPoint{.lat_deg = 50.0, .lon_deg = 0.0}))
{
    setWindowTitle(tr("Options"));
    setLocale(QLocale::c()); // numbers in the C locale (AGENTS.md §2)
    auto *layout = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    m_tabs->addTab(scrollable(elevationPage(settings), m_tabs), tr("&Elevation"));
    m_tabs->addTab(scrollable(serverPage(settings), m_tabs), tr("&Server"));
    m_tabs->addTab(scrollable(mapPage(), m_tabs), tr("&Map"));
    m_feeds_page = scrollable(feedsPage(settings), m_tabs);
    m_tabs->addTab(m_feeds_page, tr("&Plane Feeds"));
    m_chat_page = scrollable(chatPage(settings), m_tabs);
    m_tabs->addTab(m_chat_page, tr("&Chat"));
    m_hamlib_page = scrollable(hamlibPage(settings), m_tabs);
    m_tabs->addTab(m_hamlib_page, tr("Ham&lib"));
    layout->addWidget(m_tabs, 1);

    m_keyring_status = new QLabel(this);
    m_keyring_status->setTextFormat(Qt::PlainText);
    m_keyring_status->setWordWrap(true);
    m_keyring_status->hide();
    layout->addWidget(m_keyring_status);
    m_error = new QLabel(this);
    m_error->setTextFormat(Qt::PlainText);
    QPalette pal = m_error->palette();
    pal.setColor(QPalette::WindowText, Qt::darkRed);
    m_error->setPalette(pal);
    layout->addWidget(m_error);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &OptionsDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttons);

    for (const QLineEdit *e : {m_mirror, m_server_name, m_web_address, m_receiver_url, m_os_id, m_kst_call,
                               m_rot_host, m_rig_host})
        connect(e, &QLineEdit::textChanged, this, &OptionsDialog::updateState);
    for (const QCheckBox *b : {m_use_receiver, m_use_adsblol, m_use_opensky})
        connect(b, &QCheckBox::toggled, this, &OptionsDialog::updateState);
    for (const QSpinBox *b : {m_os_radius, m_os_interval})
        connect(b, &QSpinBox::valueChanged, this, &OptionsDialog::updateOpenSkyEstimate);
    updateOpenSkyEstimate();

    loadSecret(m_tf, QString(secret_keys::kThunderforestApiKey));
    loadSecret(m_os, QString(secret_keys::kOpenSkyClientSecret));
    loadSecret(m_kst, QString(secret_keys::kKstPassword));
    // never leave a secret field locked: the keyring may not answer at all
    m_keyring_timer = new QTimer(this);
    m_keyring_timer->setSingleShot(true);
    m_keyring_timer->setInterval(kKeyringTimeout);
    connect(m_keyring_timer, &QTimer::timeout, this, &OptionsDialog::keyringTimedOut);
    if (!m_tf.edit->isEnabled() || !m_os.edit->isEnabled() || !m_kst.edit->isEnabled())
        m_keyring_timer->start();
    updateState();
    resize(600, 600);
}

QWidget *OptionsDialog::elevationPage(const Settings &s)
{
    auto *page = new QWidget(this);
    auto *form = new QFormLayout(page);
    m_model = new QComboBox(page);
    m_model->addItem(tr("GLOBE (about 1 km)"), QStringLiteral("globe"));
    m_model->addItem(tr("Copernicus GLO-90 (about 90 m)"), QStringLiteral("glo90"));
    m_model->addItem(tr("Copernicus GLO-30 (about 30 m)"), QStringLiteral("glo30"));
    m_model->setCurrentIndex(std::max(0, m_model->findData(s.elevation_model)));
    m_model->setToolTip(tr("Finer models give better paths and horizons but need more disk space and "
                           "longer downloads."));
    form->addRow(tr("Elevation &model:"), m_model);
    m_mirror = new QLineEdit(s.elevation_mirror_url, page);
    m_mirror->setToolTip(tr("The JetSked elevation mirror. Change it only for your own copy of the "
                            "tiles; it must be an https address."));
    form->addRow(tr("Download &mirror:"), m_mirror);
    m_best_case = new QCheckBox(tr("Place stations known only by locator on the &highest point of their "
                                   "6-character square"),
                                page);
    m_best_case->setChecked(s.best_case_elevation);
    form->addRow(m_best_case);
    return page;
}

QWidget *OptionsDialog::serverPage(const Settings &s)
{
    auto *page = new QWidget(this);
    auto *form = new QFormLayout(page);
    m_server_name = new QLineEdit(s.server_name, page);
    m_server_name->setMaxLength(16);
    form->addRow(tr("Server &name:"), m_server_name);
    m_udp_port = portBox(s.server_udp_port, page);
    form->addRow(tr("Win-Test &UDP port:"), m_udp_port);
    const QString udp_tip =
        tr("The name and port other programs (Win-Test, loggers) use to talk to JetSked.");
    m_server_name->setToolTip(udp_tip);
    m_udp_port->setToolTip(udp_tip);
    m_web_address = new QLineEdit(s.web_address, page);
    form->addRow(tr("Web server &address:"), m_web_address);
    m_web_port = portBox(s.web_port, page);
    form->addRow(tr("Web server &port:"), m_web_port);
    m_web_address->setToolTip(tr("127.0.0.1 makes the web server reachable from this computer only. "
                                 "0.0.0.0 opens it to your network."));
    return page;
}

QWidget *OptionsDialog::mapPage()
{
    auto *page = new QWidget(this);
    auto *form = new QFormLayout(page);
    m_tf_key = secretEdit(m_tf, page);
    m_tf_key->setToolTip(tr("Thunderforest maps need your own API key from thunderforest.com. "
                            "It is kept in the desktop keyring, not in the settings file."));
    form->addRow(tr("&Thunderforest API key:"), m_tf_key);
    return page;
}

QWidget *OptionsDialog::feedsPage(const Settings &s)
{
    // The same switches as the Planes menu; the planes of all switched-on
    // feeds are combined.
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *receiver = new QGroupBox(tr("Own receiver (readsb, dump1090, tar1090)"), page);
    auto *rform = new QFormLayout(receiver);
    m_use_receiver = new QCheckBox(tr("&Use"), receiver);
    m_use_receiver->setChecked(s.feeds_enabled.contains(u"receiver"));
    m_receiver_url = new QLineEdit(s.feed_url, receiver);
    m_receiver_url->setPlaceholderText(QStringLiteral("http://192.168.1.10/dump1090"));
    rform->addRow(m_use_receiver);
    rform->addRow(tr("&URL:"), m_receiver_url);
    m_receiver_note = note(tr("The own receiver stays off until you enter its URL."), receiver);
    rform->addRow(m_receiver_note);
    layout->addWidget(receiver);

    auto *lol = new QGroupBox(QStringLiteral("adsb.lol"), page);
    auto *lform = new QFormLayout(lol);
    m_use_adsblol = new QCheckBox(tr("U&se"), lol);
    m_use_adsblol->setChecked(s.feeds_enabled.contains(u"adsblol"));
    m_use_adsblol->setToolTip(tr("Community network, data under ODbL 1.0. No account needed; JetSked "
                                 "asks for the planes around your station every 3 minutes."));
    lform->addRow(m_use_adsblol);
    layout->addWidget(lol);

    auto *os = new QGroupBox(QStringLiteral("OpenSky"), page);
    auto *oform = new QFormLayout(os);
    m_use_opensky = new QCheckBox(tr("Us&e"), os);
    m_use_opensky->setChecked(s.feeds_enabled.contains(u"opensky"));
    m_os_id = new QLineEdit(s.opensky_client_id, os);
    m_os_secret = secretEdit(m_os, os);
    oform->addRow(m_use_opensky);
    oform->addRow(tr("Client &ID:"), m_os_id);
    oform->addRow(tr("Client &secret:"), m_os_secret);
    m_opensky_note = note(tr("OpenSky stays off until you enter a client ID."), os);
    oform->addRow(m_opensky_note);
    m_os_radius = new QSpinBox(os);
    m_os_radius->setRange(50, 1000);
    m_os_radius->setSingleStep(50);
    m_os_radius->setValue(s.opensky_radius_km);
    oform->addRow(tr("&Radius around my locator [km]:"), m_os_radius);
    m_os_interval = new QSpinBox(os);
    m_os_interval->setRange(90, 3600);
    m_os_interval->setSingleStep(30);
    m_os_interval->setValue(s.opensky_interval_s);
    oform->addRow(tr("As&k every [s]:"), m_os_interval);
    m_os_estimate = note(QString(), os);
    oform->addRow(m_os_estimate);
    m_os_id->setToolTip(tr("An API client from your OpenSky account page (non-profit use only)."));
    m_os_secret->setToolTip(tr("Kept in the desktop keyring, not in the settings file."));
    layout->addWidget(os);
    layout->addStretch(1);
    return page;
}

void OptionsDialog::showFeedsPage()
{
    m_tabs->setCurrentWidget(m_feeds_page);
}

QWidget *OptionsDialog::chatPage(const Settings &s)
{
    auto *page = new QWidget(this);
    auto *form = new QFormLayout(page);
    m_kst_call = new QLineEdit(s.kst_call, page);
    m_kst_call->setPlaceholderText(s.my_call.isEmpty() ? tr("my call") : s.my_call);
    m_kst_call->setToolTip(tr("Register the call and password at on4kst.org. JetSked connects only when "
                              "you press Connect on the chat tab under the map."));
    form->addRow(tr("ON4KST &call:"), m_kst_call);
    m_kst_password = secretEdit(m_kst, page);
    m_kst_password->setToolTip(tr("Kept in the desktop keyring. ON4KST does not encrypt the connection: "
                                  "the password and your messages cross the network as plain text, so do "
                                  "not use a password you use elsewhere."));
    form->addRow(tr("ON4KST pass&word:"), m_kst_password);
    m_kst_room = new QComboBox(page);
    for (int c = net::kst::kMinCategory; c <= net::kst::kMaxCategory; ++c)
        m_kst_room->addItem(net::kst::categoryName(c), c);
    m_kst_room->setCurrentIndex(std::max(0, m_kst_room->findData(s.kst_category)));
    form->addRow(tr("Chat &room:"), m_kst_room);
    return page;
}

void OptionsDialog::showChatPage()
{
    m_tabs->setCurrentWidget(m_chat_page);
}

QWidget *OptionsDialog::hamlibPage(const Settings &s)
{
    // mnemonics apart from the tabs' (E, S, M, P, C, L)
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *rot = new QGroupBox(tr("Rotator (rotctld)"), page);
    auto *rform = new QFormLayout(rot);
    m_rot_host = new QLineEdit(s.rotator_host, rot);
    m_rot_host->setPlaceholderText(QStringLiteral("127.0.0.1"));
    m_rot_host->setToolTip(tr("The hamlib rotctld you start yourself, for example \"rotctld -m <model> "
                              "-r /dev/ttyUSB0\". JetSked connects only while Rotor tracking is on."));
    rform->addRow(tr("&Address:"), m_rot_host);
    m_rot_port = portBox(s.rotator_port, rot);
    rform->addRow(tr("Por&t:"), m_rot_port);
    m_rot_interval = new QSpinBox(rot);
    m_rot_interval->setRange(1, 60);
    m_rot_interval->setSuffix(tr(" s"));
    m_rot_interval->setValue(s.rotator_interval_s);
    rform->addRow(tr("&Update a tracked plane every:"), m_rot_interval);
    m_rot_min_angle = new QDoubleSpinBox(rot);
    m_rot_min_angle->setRange(0.0, 45.0);
    m_rot_min_angle->setDecimals(1);
    m_rot_min_angle->setSingleStep(0.5);
    m_rot_min_angle->setSuffix(QStringLiteral("°"));
    m_rot_min_angle->setValue(s.rotator_min_angle_deg);
    m_rot_min_angle->setToolTip(tr("A new direction is sent only when it differs from the last one by at "
                                   "least this much."));
    rform->addRow(tr("Mi&nimum turn:"), m_rot_min_angle);
    m_rot_elevation = new QCheckBox(tr("The rotator turns in ele&vation too"), rot);
    m_rot_elevation->setChecked(s.rotator_elevation);
    m_rot_elevation->setToolTip(tr("Without it, 0° is sent as the elevation."));
    rform->addRow(m_rot_elevation);
    layout->addWidget(rot);

    auto *rig = new QGroupBox(tr("Radio (rigctld)"), page);
    auto *gform = new QFormLayout(rig);
    m_rig_host = new QLineEdit(s.rig_host, rig);
    m_rig_host->setPlaceholderText(QStringLiteral("127.0.0.1"));
    m_rig_host->setToolTip(tr("For the Doppler correction of a later JetSked version. JetSked does not "
                              "connect to rigctld yet."));
    gform->addRow(tr("Add&ress:"), m_rig_host);
    m_rig_port = portBox(s.rig_port, rig);
    gform->addRow(tr("P&ort:"), m_rig_port);
    layout->addWidget(rig);
    layout->addStretch(1);
    return page;
}

void OptionsDialog::showHamlibPage()
{
    m_tabs->setCurrentWidget(m_hamlib_page);
}

QLineEdit *OptionsDialog::secretEdit(SecretField &field, QWidget *parent)
{
    auto *edit = new QLineEdit(parent);
    edit->setEchoMode(QLineEdit::Password);
    edit->setPlaceholderText(tr("Reading the keyring…"));
    edit->setEnabled(false);
    field.edit = edit;
    connect(edit, &QLineEdit::textEdited, this, [&field] { field.edited = true; });
    return edit;
}

void OptionsDialog::loadSecret(SecretField &field, const QString &key)
{
    m_secrets.read(key, this, [this, &field](const std::optional<QString> &value, const QString &error) {
        field.loaded = value;
        field.edit->setEnabled(true);
        field.edit->setPlaceholderText(tr("not set"));
        if (!field.edited)
            field.edit->setText(value.value_or(QString()));
        if (!error.isEmpty()) {
            m_keyring_status->setText(tr("The desktop keyring is not available: %1").arg(error));
            m_keyring_status->show();
        }
    });
}

void OptionsDialog::keyringTimedOut()
{
    bool waiting = false;
    for (const SecretField *field : {&m_tf, &m_os, &m_kst}) {
        if (field->edit->isEnabled())
            continue;
        waiting = true;
        field->edit->setEnabled(true);
        field->edit->setPlaceholderText(tr("not read from the keyring"));
    }
    if (!waiting)
        return;
    m_keyring_status->setText(tr("The desktop keyring did not answer. Secrets stored there are not shown; "
                                 "a secret you enter here replaces the stored one."));
    m_keyring_status->show();
}

std::optional<QString> OptionsDialog::changed(const SecretField &field)
{
    if (!field.edited)
        return std::nullopt;
    QString now = field.edit->text().trimmed();
    if (now == field.loaded.value_or(QString()))
        return std::nullopt;
    return now;
}

Settings OptionsDialog::settings() const
{
    Settings s = m_base;
    s.elevation_model = m_model->currentData().toString();
    s.elevation_mirror_url =
        settings_check::normalizedMirror(m_mirror->text()).value_or(m_base.elevation_mirror_url);
    s.best_case_elevation = m_best_case->isChecked();
    s.server_name = m_server_name->text().trimmed();
    s.server_udp_port = static_cast<quint16>(m_udp_port->value());
    s.web_address = m_web_address->text().trimmed();
    s.web_port = static_cast<quint16>(m_web_port->value());
    s.feed_url = m_receiver_url->text().trimmed();
    s.opensky_client_id = m_os_id->text().trimmed();
    s.opensky_radius_km = m_os_radius->value();
    s.opensky_interval_s = m_os_interval->value();
    // an incomplete feed is saved switched off (UX.md rule 1)
    s.feeds_enabled.clear();
    if (m_use_receiver->isChecked() && receiverComplete())
        s.feeds_enabled.push_back(QStringLiteral("receiver"));
    if (m_use_adsblol->isChecked())
        s.feeds_enabled.push_back(QStringLiteral("adsblol"));
    if (m_use_opensky->isChecked() && openSkyComplete())
        s.feeds_enabled.push_back(QStringLiteral("opensky"));
    s.kst_call = m_kst_call->text().trimmed().toUpper();
    s.kst_category = m_kst_room->currentData().toInt();
    s.rotator_host = hostOrLocal(m_rot_host);
    s.rotator_port = static_cast<quint16>(m_rot_port->value());
    s.rotator_interval_s = m_rot_interval->value();
    s.rotator_min_angle_deg = m_rot_min_angle->value();
    s.rotator_elevation = m_rot_elevation->isChecked();
    s.rig_host = hostOrLocal(m_rig_host);
    s.rig_port = static_cast<quint16>(m_rig_port->value());
    return s;
}

SecretChanges OptionsDialog::secretChanges() const
{
    return SecretChanges{.thunderforest_api_key = changed(m_tf),
                         .opensky_client_secret = changed(m_os),
                         .kst_password = changed(m_kst)};
}

std::optional<QString> OptionsDialog::inputError() const
{
    if (!settings_check::normalizedMirror(m_mirror->text()))
        return tr("The elevation mirror must be an https address.");
    if (!settings_check::isServerName(m_server_name->text().trimmed()))
        return tr("The server name must be 1 to 16 characters without spaces or quotes.");
    if (!settings_check::isWebAddress(m_web_address->text()))
        return tr("The web server address must be an IP address or localhost.");
    const QString url = m_receiver_url->text().trimmed();
    if (!url.isEmpty()) {
        const QUrl u(url);
        if (!u.isValid() || (u.scheme() != u"http" && u.scheme() != u"https") || u.host().isEmpty())
            return tr("The receiver URL must start with http:// or https://.");
    }
    if (m_os_id->text().trimmed().contains(u' '))
        return tr("The OpenSky client ID has no spaces.");
    if (const QString call = m_kst_call->text().trimmed();
        !call.isEmpty() && !callsign::isValid(call.toStdString()))
        return tr("The ON4KST call is not a valid call.");
    if (!settings_check::isHost(hostOrLocal(m_rot_host)))
        return tr("The rotctld address must be an IP address or a host name.");
    if (!settings_check::isHost(hostOrLocal(m_rig_host)))
        return tr("The rigctld address must be an IP address or a host name.");
    return std::nullopt;
}

bool OptionsDialog::receiverComplete() const
{
    return !m_receiver_url->text().trimmed().isEmpty();
}

bool OptionsDialog::openSkyComplete() const
{
    return !m_os_id->text().trimmed().isEmpty();
}

void OptionsDialog::updateState()
{
    m_receiver_note->setVisible(m_use_receiver->isChecked() && !receiverComplete());
    m_opensky_note->setVisible(m_use_opensky->isChecked() && !openSkyComplete());
    const auto error = inputError();
    m_error->setText(error.value_or(QString()));
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!error);
}

void OptionsDialog::updateOpenSkyEstimate()
{
    const auto e = planefeeds::openSkyDailyEstimate(elevation::boxAround(m_os_centre, m_os_radius->value()),
                                                    std::chrono::seconds{m_os_interval->value()});
    const QString estimate = tr("Box of %1 square degrees: %2 credits per request, %3 requests and %4 "
                                "credits a day (an OpenSky account has %5).")
                                 .arg(e.area_sq_deg, 0, 'f', 0)
                                 .arg(e.credits_per_request)
                                 .arg(e.requests_per_day)
                                 .arg(e.credits_per_day)
                                 .arg(planefeeds::kOpenSkyDailyCredits);
    // the numbers are in the tooltips; the dialog shows text only as a warning
    m_os_radius->setToolTip(tr("A smaller radius costs fewer credits per request.") + u'\n' + estimate);
    m_os_interval->setToolTip(tr("A longer interval needs fewer requests.") + u'\n' + estimate);
    QString warning;
    if (e.over_quota)
        warning = tr("That is more than your daily credits: OpenSky will stop answering for the rest of the "
                     "day. Choose a smaller radius or a longer interval.");
    else if (e.near_quota)
        warning = tr("That is close to your daily credits: restarts and other use of the same account may "
                     "use them up. Choose a smaller radius or a longer interval.");
    m_os_estimate->setText(warning.isEmpty() ? QString() : estimate + u' ' + warning);
    m_os_estimate->setVisible(!warning.isEmpty());
    // a warning, not an error: it does not block OK (UX.md rule 2)
    QPalette pal = palette();
    pal.setColor(QPalette::WindowText, Qt::darkRed);
    m_os_estimate->setPalette(pal);
}

void OptionsDialog::accept()
{
    if (isInputValid())
        QDialog::accept();
}

} // namespace jetsked::gui
