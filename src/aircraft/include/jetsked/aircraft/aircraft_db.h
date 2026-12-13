// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

// Aircraft reference data (aircraft.db3): aircraft by ICAO hex, type
// designators, airlines, airports and registration prefixes. Port of
// AirScout.Aircrafts/AircraftDatabase.cs (the Aircrafts, AircraftTypes,
// Airlines, Airports and AircraftRegistrations tables and their Find
// functions), Aircraft.cs, AircraftType.cs, Airline.cs, Airport.cs and
// AircraftRegistration.cs.
//
// The data is built by tools/aircraftdata/ and shipped by the distribution,
// or downloaded on request from tar1090-db (tar1090_db.h). No updater:
// upstream's AircraftDatabaseUpdater is not ported (AGENTS.md §4.6, D8).
// Every table may be empty: JetSked runs without reference data.

#include "jetsked/core/database.h"
#include "jetsked/core/geo.h"
#include "jetsked/core/plane.h"
#include "jetsked/core/result.h"

#include <QString>

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jetsked::aircraft {

using Clock = std::chrono::system_clock;
using Timestamp = std::chrono::sys_seconds;

/// One row of the Aircrafts table. Port of AircraftDesignator.
struct AircraftEntry {
    std::string hex;       ///< ICAO 24-bit address, 6 upper-case hex digits
    std::string call;      ///< last known flight callsign, may be empty
    std::string reg;       ///< registration, may be empty
    std::string type_code; ///< ICAO type designator, may be empty
    Timestamp last_updated;

    bool operator==(const AircraftEntry &) const = default;
};

/// One row of the AircraftTypes table. Port of AircraftTypeDesignator.
struct AircraftType {
    std::string icao; ///< ICAO type designator, e.g. "A320"
    std::string iata; ///< IATA type code, may be empty
    std::string manufacturer;
    std::string model;
    PlaneCategory category = PlaneCategory::None; ///< wake category
    Timestamp last_updated;

    bool operator==(const AircraftType &) const = default;
};

/// One row of the Airlines table. Port of AirlineDesignator.
struct Airline {
    std::string icao; ///< 3-letter ICAO airline designator
    std::string iata; ///< 2-character IATA code, may be empty
    std::string name;
    std::string country;
    Timestamp last_updated;

    bool operator==(const Airline &) const = default;
};

/// One row of the Airports table. Port of AirportDesignator.
struct Airport {
    std::string icao; ///< may be empty
    std::string iata; ///< may be empty
    geo::GeoPoint position;
    double alt_m = 0.0; ///< field elevation (upstream's Alt column; metres here, D31)
    std::string name;
    std::string country; ///< ISO 3166-1 alpha-2 code from OurAirports
    Timestamp last_updated;

    bool operator==(const Airport &) const = default;
};

/// One row of the AircraftRegistrations table: a registration prefix and
/// its country. Port of AircraftRegistrationDesignator.
struct RegistrationPrefix {
    std::string prefix; ///< e.g. "D", "N", "4X"
    std::string country;
    std::string remarks;
    Timestamp last_updated;

    bool operator==(const RegistrationPrefix &) const = default;
};

/// The ICAO airline designator of a flight callsign: its first 3 characters
/// if they are letters ("DLH4AB" → "DLH"), otherwise empty.
[[nodiscard]] std::string airlineDesignator(std::string_view call);

/// The registration prefixes to try for \p reg, longest first. Port of the
/// candidate loop of AircraftDatabase.AircraftRegistrationFindByReg: a US
/// registration "N12345" is treated as "N-12345"; the candidates are the
/// part up to and including the '-', without it, and one character shorter
/// ("4X-ABC" gives "4X-", "4X", "4"). Empty for anything that is not a
/// registration (D30).
[[nodiscard]] std::vector<std::string> registrationPrefixCandidates(std::string_view reg);

/// A connection to aircraft.db3. One per thread (AGENTS.md §2).
class AircraftDatabase {
public:
    /// $XDG_DATA_HOME/jetsked/aircraft.db3
    [[nodiscard]] static QString defaultFile(const QString &data_dir);
    /// $XDG_DATA_HOME/jetsked/airlines.db3: the OpenFlights airlines, kept
    /// apart because they are ODbL (docs/data-sources.md §3).
    [[nodiscard]] static QString defaultAirlinesFile(const QString &data_dir);

    /// Opens (creating and migrating if needed) \p file. If \p airlines_file
    /// names an existing file, its Airlines table is attached read-only and
    /// searched after the main database's own Airlines table.
    [[nodiscard]] static Result<AircraftDatabase> open(const QString &file,
                                                       const QString &airlines_file = {});

    // Lookups. Codes are trimmed and upper-cased; a miss is nullopt. Where a
    // key can match several rows, the most recently updated one wins, as upstream.
    [[nodiscard]] Result<std::optional<AircraftEntry>> aircraftByHex(std::string_view hex) const;
    [[nodiscard]] Result<std::optional<AircraftEntry>> aircraftByReg(std::string_view reg) const;
    [[nodiscard]] Result<std::optional<AircraftEntry>> aircraftByCall(std::string_view call) const;
    [[nodiscard]] Result<std::optional<AircraftType>> typeByIcao(std::string_view icao) const;
    [[nodiscard]] Result<std::optional<AircraftType>> typeByIata(std::string_view iata) const;
    [[nodiscard]] Result<std::optional<Airline>> airlineByIcao(std::string_view icao) const;
    [[nodiscard]] Result<std::optional<Airline>> airlineByIata(std::string_view iata) const;
    /// The airline of a flight callsign (airlineDesignator()).
    [[nodiscard]] Result<std::optional<Airline>> airlineForCallsign(std::string_view call) const;
    [[nodiscard]] Result<std::optional<Airport>> airportByIcao(std::string_view icao) const;
    [[nodiscard]] Result<std::optional<Airport>> airportByIata(std::string_view iata) const;
    /// Port of AircraftRegistrationFindByReg: the longest known prefix of \p reg.
    [[nodiscard]] Result<std::optional<RegistrationPrefix>> registrationPrefix(std::string_view reg) const;

    /// Fills the empty registration, type, manufacturer and model of \p plane
    /// and its category (if None) from the hex and type lookups. The values a
    /// feed reported are kept. Port of the database fallbacks in PlaneFeed.cs.
    [[nodiscard]] Result<void> enrich(PlaneInfo &plane) const;

    // Writes. Rows replace rows with the same key.
    [[nodiscard]] Result<void> putAircraft(const AircraftEntry &a);
    [[nodiscard]] Result<void> putType(const AircraftType &t);
    [[nodiscard]] Result<void> putAirline(const Airline &a);
    [[nodiscard]] Result<void> putAirport(const Airport &a);
    [[nodiscard]] Result<void> putRegistrationPrefix(const RegistrationPrefix &p);

    /// Bulk import in one transaction. An existing row is updated only if the
    /// new one is at least as recent; its Call is kept, and so are its Reg
    /// and TypeCode where the new row leaves them empty. Rows with an invalid
    /// hex are skipped. Returns the number of rows inserted or updated.
    /// Port of AircraftBulkInsertOrUpdateIfNewer.
    [[nodiscard]] Result<std::size_t> mergeAircraft(std::span<const AircraftEntry> rows);

    [[nodiscard]] Result<long long> aircraftCount() const;
    [[nodiscard]] Result<long long> typeCount() const;
    /// Airlines in the main database plus the attached airlines file.
    [[nodiscard]] Result<long long> airlineCount() const;
    [[nodiscard]] Result<long long> airportCount() const;

private:
    AircraftDatabase(Database db, bool has_airlines_file) : m_db(std::move(db)), m_airlines(has_airlines_file)
    {}

    Database m_db;
    bool m_airlines; ///< an airlines file is attached as schema "ol"
};

} // namespace jetsked::aircraft
