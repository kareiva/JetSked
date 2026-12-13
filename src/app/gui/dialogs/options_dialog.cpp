// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "jetsked/gui/options_dialog.h"

#include "jetsked/elevation/model.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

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

} // namespace settings_check

namespace {

QLabel *note(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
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
    : QDialog(parent), m_base(settings), m_secrets(secrets)
{
    setWindowTitle(tr("Options"));
    setLocale(QLocale::c()); // numbers in the C locale (AGENTS.md §2)
    auto *layout = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    m_tabs->addTab(elevationPage(settings), tr("&Elevation"));
    m_tabs->addTab(serverPage(settings), tr("&Server"));
    m_tabs->addTab(mapPage(), tr("&Map"));
    m_tabs->addTab(feedsPage(), tr("&Plane Feeds"));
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

    for (const QLineEdit *e : {m_mirror, m_server_name, m_web_address})
        connect(e, &QLineEdit::textChanged, this, &OptionsDialog::updateState);

    loadSecret(m_tf, QString(secret_keys::kThunderforestApiKey));
    loadSecret(m_os, QString(secret_keys::kOpenSkyClientSecret));
    updateState();
    resize(560, 420);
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
    form->addRow(tr("Elevation &model:"), m_model);
    form->addRow(note(tr("Finer models give better paths and horizons but need more disk space and "
                         "longer downloads."),
                      page));
    m_mirror = new QLineEdit(s.elevation_mirror_url, page);
    form->addRow(tr("Download &mirror:"), m_mirror);
    form->addRow(note(tr("The JetSked elevation mirror. Change it only for your own copy of the tiles; "
                         "it must be an https address."),
                      page));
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
    form->addRow(
        note(tr("The name and port other programs (Win-Test, loggers) use to talk to JetSked."), page));
    m_web_address = new QLineEdit(s.web_address, page);
    form->addRow(tr("Web server &address:"), m_web_address);
    m_web_port = portBox(s.web_port, page);
    form->addRow(tr("Web server &port:"), m_web_port);
    form->addRow(note(tr("127.0.0.1 makes the web server reachable from this computer only. "
                         "0.0.0.0 opens it to your network."),
                      page));
    return page;
}

QWidget *OptionsDialog::mapPage()
{
    auto *page = new QWidget(this);
    auto *form = new QFormLayout(page);
    m_tf_key = secretEdit(m_tf, page);
    form->addRow(tr("&Thunderforest API key:"), m_tf_key);
    form->addRow(note(tr("Thunderforest maps need your own API key from thunderforest.com. "
                         "It is kept in the desktop keyring, not in the settings file."),
                      page));
    return page;
}

QWidget *OptionsDialog::feedsPage()
{
    auto *page = new QWidget(this);
    auto *form = new QFormLayout(page);
    m_os_secret = secretEdit(m_os, page);
    form->addRow(tr("OpenSky &client secret:"), m_os_secret);
    form->addRow(note(tr("The client secret of your OpenSky API client. It is kept in the desktop keyring, "
                         "not in the settings file."),
                      page));
    return page;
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
    return s;
}

SecretChanges OptionsDialog::secretChanges() const
{
    return SecretChanges{.thunderforest_api_key = changed(m_tf), .opensky_client_secret = changed(m_os)};
}

std::optional<QString> OptionsDialog::inputError() const
{
    if (!settings_check::normalizedMirror(m_mirror->text()))
        return tr("The elevation mirror must be an https address.");
    if (!settings_check::isServerName(m_server_name->text().trimmed()))
        return tr("The server name must be 1 to 16 characters without spaces or quotes.");
    if (!settings_check::isWebAddress(m_web_address->text()))
        return tr("The web server address must be an IP address or localhost.");
    return std::nullopt;
}

void OptionsDialog::updateState()
{
    const auto error = inputError();
    m_error->setText(error.value_or(QString()));
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!error);
}

void OptionsDialog::accept()
{
    if (isInputValid())
        QDialog::accept();
}

} // namespace jetsked::gui
