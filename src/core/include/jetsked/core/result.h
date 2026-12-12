// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include <QString>

#include <expected>
#include <utility>

namespace jetsked {

/// Error carried by Result<T>. Keep messages user-readable; never put secrets in them.
struct Error {
    QString message;

    explicit Error(QString msg) : message(std::move(msg)) {}
};

/// Return type for fallible operations (I/O, parsing, network).
template <typename T> using Result = std::expected<T, Error>;

/// Shorthand for returning a failure: `return fail(u"cannot open %1"_s.arg(path));`
[[nodiscard]] inline std::unexpected<Error> fail(QString message)
{
    return std::unexpected<Error>(Error{std::move(message)});
}

} // namespace jetsked
