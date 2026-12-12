// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include "jetsked/core/paths.h"

#include <QByteArray>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

namespace jetsked::test {

/// A throw-away JetSked home for one test: sets JETSKED_HOME to a temporary
/// directory (so Paths::resolve() points there) and restores it afterwards.
class TempHome {
public:
    TempHome() : m_had(qEnvironmentVariableIsSet("JETSKED_HOME")), m_old(qgetenv("JETSKED_HOME"))
    {
        qputenv("JETSKED_HOME", m_dir.path().toUtf8());
        m_paths = Paths::portable(m_dir.path());
        (void)m_paths.ensureExist();
    }
    ~TempHome()
    {
        if (m_had)
            qputenv("JETSKED_HOME", m_old);
        else
            qunsetenv("JETSKED_HOME");
    }
    TempHome(const TempHome &) = delete;
    TempHome &operator=(const TempHome &) = delete;

    [[nodiscard]] const Paths &paths() const { return m_paths; }
    [[nodiscard]] bool isValid() const { return m_dir.isValid(); }

private:
    QTemporaryDir m_dir;
    bool m_had;
    QByteArray m_old;
    Paths m_paths;
};

} // namespace jetsked::test
