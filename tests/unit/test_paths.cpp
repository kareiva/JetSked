// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors

#include "temp_home.h"

#include "jetsked/core/paths.h"

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

using jetsked::Paths;

namespace {
// Restores an environment variable when the test ends.
class EnvGuard {
public:
    explicit EnvGuard(const char *name) : m_name(name), m_had(qEnvironmentVariableIsSet(name)),
                                          m_old(qgetenv(name)) {}
    ~EnvGuard()
    {
        if (m_had)
            qputenv(m_name, m_old);
        else
            qunsetenv(m_name);
    }
    EnvGuard(const EnvGuard &) = delete;
    EnvGuard &operator=(const EnvGuard &) = delete;

private:
    const char *m_name;
    bool m_had;
    QByteArray m_old;
};
} // namespace

TEST_CASE("XDG variables decide the directories", "[core][paths]")
{
    EnvGuard home("JETSKED_HOME"), cfg("XDG_CONFIG_HOME"), data("XDG_DATA_HOME"),
        cache("XDG_CACHE_HOME"), state("XDG_STATE_HOME");
    qunsetenv("JETSKED_HOME");
    qputenv("XDG_CONFIG_HOME", "/x/config");
    qputenv("XDG_DATA_HOME", "/x/data");
    qputenv("XDG_CACHE_HOME", "/x/cache");
    qputenv("XDG_STATE_HOME", "relative/is/ignored");

    const Paths p = Paths::resolve();
    CHECK(p.config == "/x/config/jetsked");
    CHECK(p.data == "/x/data/jetsked");
    CHECK(p.cache == "/x/cache/jetsked");
    CHECK(p.state == QDir::home().filePath(".local/state/jetsked"));
    CHECK(p.settingsFile() == "/x/config/jetsked/jetsked.ini");
    CHECK(p.logDirectory() == p.state + "/log");
}

TEST_CASE("JETSKED_HOME selects portable mode", "[core][paths]")
{
    EnvGuard home("JETSKED_HOME");
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    qputenv("JETSKED_HOME", tmp.path().toUtf8());

    const Paths p = Paths::resolve();
    CHECK(p.config == tmp.filePath("config"));
    CHECK(p.data == tmp.filePath("data"));
    REQUIRE(p.ensureExist());
    CHECK(QDir(p.logDirectory()).exists());
}

TEST_CASE("TempHome gives each test its own tree", "[core][paths]")
{
    jetsked::test::TempHome home;
    REQUIRE(home.isValid());
    CHECK(Paths::resolve().data == home.paths().data);
    CHECK(QDir(home.paths().logDirectory()).exists());
}
