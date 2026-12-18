#pragma once

#include "keel/core.h"
#include "keel/error.h"
#include "keel/math.h"
#include "keel/optional.h"
#include "keel/string.h"

namespace keel {

// Reference-engine serial day epoch & astronomical/spreadsheet offsets.
// Serial day 1.0 corresponds to 0000-01-01 00:00:00 (proleptic Gregorian).
inline constexpr f64 kSerialDayUnixEpoch = 719529.0;
inline constexpr f64 kJulianDateFromSerial = 1721058.5;
inline constexpr f64 kModifiedJulianDateFromSerial = -678942.0;
inline constexpr f64 kExcelSerialOffset = 693960.0;
inline constexpr f64 kSecondsPerDay = 86400.0;
inline constexpr f64 kSecondsPerMeanYear = 365.2425 * 86400.0;

[[nodiscard]] constexpr bool is_leap_year(i64 year) noexcept {
    return (year % 4 == 0) && (year % 100 != 0 || year % 400 == 0);
}

// Normalizes month overflow/underflow into year before computing month length.
[[nodiscard]] constexpr i32 days_in_month(i64 year, i64 month) noexcept {
    const i64 m0 = month - 1;
    const i64 y_adj = year + (m0 >= 0 ? (m0 / 12) : ((m0 - 11) / 12));
    const i64 m_idx = m0 - (y_adj - year) * 12;
    constexpr i32 kDaysInMonth[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m_idx == 1 && is_leap_year(y_adj)) {
        return 29;
    }
    return kDaysInMonth[m_idx];
}

// Converts a proleptic Gregorian date to days since 1970-01-01 (1970-01-01 -> 0).
// Normalizes month overflow/underflow into year and day offsets.
[[nodiscard]] constexpr i64 days_from_civil(i64 year, i64 month, i64 day) noexcept {
    const i64 m0 = month - 1;
    const i64 y_adj = year + (m0 >= 0 ? (m0 / 12) : ((m0 - 11) / 12));
    const i64 m_adj = m0 - (y_adj - year) * 12 + 1;
    const i64 y = y_adj - ((m_adj <= 2) ? 1 : 0);
    const i64 era = (y >= 0 ? y : (y - 399)) / 400;
    const u32 yoe = as<u32>(y - era * 400);
    const u32 m_shift = (m_adj > 2) ? as<u32>(m_adj - 3) : as<u32>(m_adj + 9);
    const u32 doy = (153u * m_shift + 2u) / 5u;
    const u32 doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + as<i64>(doe) - 719468 + (day - 1);
}

// Converts days since 1970-01-01 back to proleptic Gregorian civil (year, month, day).
constexpr void civil_from_days(i64 days_since_1970, i64& year, i32& month, i32& day) noexcept {
    const i64 z = days_since_1970 + 719468;
    const i64 era = (z >= 0 ? z : (z - 146096)) / 146097;
    const u32 doe = as<u32>(z - era * 146097);
    const u32 yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    i64 y = as<i64>(yoe) + era * 400;
    const u32 doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const u32 mp = (5u * doy + 2u) / 153u;
    const i32 d = as<i32>(doy - (153u * mp + 2u) / 5u + 1u);
    const i32 m = (mp < 10u) ? as<i32>(mp + 3u) : as<i32>(mp - 9u);
    y += (m <= 2) ? 1 : 0;
    year = y;
    month = m;
    day = d;
}

struct CivilDateTime {
    i64 year = 0;
    i32 month = 1;
    i32 day = 1;
    i32 hour = 0;
    i32 minute = 0;
    f64 second = 0.0;
    bool is_nat = false;

    [[nodiscard]] constexpr bool operator==(const CivilDateTime&) const noexcept = default;

    template <typename W>
    friend void keel_format(const W& out, const CivilDateTime& dt) {
        if (dt.is_nat || !is_finite(dt.second)) {
            out.write("NaT");
            return;
        }
        const i64 sec_ms = round_i64(dt.second * 1000.0);
        i64 y = dt.year;
        i32 mo = dt.month;
        i32 d = dt.day;
        i32 h = dt.hour;
        i32 mi = dt.minute;
        i64 whole_sec = 0;
        i64 msec = 0;
        if (sec_ms >= 0 && sec_ms < 60000 && mo >= 1 && mo <= 12 &&
            d >= 1 && d <= days_in_month(y, mo) &&
            h >= 0 && h <= 23 && mi >= 0 && mi <= 59) {
            whole_sec = sec_ms / 1000;
            msec = sec_ms % 1000;
        } else {
            const i64 base_days = days_from_civil(y, mo, d);
            const i64 day_ms = (as<i64>(h) * 3600LL + as<i64>(mi) * 60LL) * 1000LL + sec_ms;
            constexpr i64 kMsPerDay = 86400000LL;
            const i64 day_carry =
                (day_ms >= 0) ? (day_ms / kMsPerDay) : ((day_ms - (kMsPerDay - 1LL)) / kMsPerDay);
            const i64 rem_ms = day_ms - day_carry * kMsPerDay;
            civil_from_days(base_days + day_carry, y, mo, d);
            const i64 rem_sec = rem_ms / 1000LL;
            msec = rem_ms % 1000LL;
            h = as<i32>(rem_sec / 3600LL);
            mi = as<i32>((rem_sec % 3600LL) / 60LL);
            whole_sec = rem_sec % 60LL;
        }
        u64 uy = 0ULL;
        if (y < 0) {
            out.put('-');
            uy = 0ULL - as<u64>(y);
        } else {
            uy = as<u64>(y);
        }
        if (msec > 0) {
            out.format("{:04u}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}.{:03d}",
                       uy, mo, d, h, mi, whole_sec, msec);
        } else {
            out.format("{:04u}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}",
                       uy, mo, d, h, mi, whole_sec);
        }
    }
};

// Returns day of week in [0..6] (0 = Sunday .. 6 = Saturday) for days since 1970-01-01.
[[nodiscard]] constexpr i32 day_of_week_sun0(i64 days_since_1970) noexcept {
    const i64 r = (days_since_1970 + 4) % 7;
    return as<i32>(r < 0 ? (r + 7) : r);
}

// Returns 1-based day of year (1..366).
[[nodiscard]] constexpr i32 day_of_year(i64 year, i32 month, i32 day) noexcept {
    return as<i32>(days_from_civil(year, month, day) - days_from_civil(year, 1, 1) + 1);
}

// Computes week number of the year (1..53).
// `week_start_1based` follows 1=Sunday .. 7=Saturday.
// When `iso_four_day_rule` is true, applies the 4-day first-week rule (falling back to prior year).
[[nodiscard]] i32 week_of_year(
    i64 year,
    i32 month,
    i32 day,
    i32 week_start_1based = 1,
    bool iso_four_day_rule = false
) noexcept;

// Adds `delta_months` to (year, month, day), clamping `out_day` to `days_in_month(out_year, out_month)`.
void calendar_add_months(
    i64 year,
    i32 month,
    i32 day,
    i64 delta_months,
    i64& out_year,
    i32& out_month,
    i32& out_day
) noexcept;

// Composes a serial day number from civil date/time components (fractional day/time supported).
[[nodiscard]] f64 compose_serial_day(
    f64 y,
    f64 m,
    f64 d,
    f64 h = 0.0,
    f64 mi = 0.0,
    f64 s = 0.0
) noexcept;

// Decomposes a serial day number into millisecond-rounded CivilDateTime components.
[[nodiscard]] CivilDateTime decompose_serial_day(f64 serial_day) noexcept;

// English month and weekday name lookups (empty StringRef if index is out of range).
[[nodiscard]] StringRef month_name_short(i32 month) noexcept;
[[nodiscard]] StringRef month_name_long(i32 month) noexcept;
[[nodiscard]] StringRef weekday_name_short(i32 sun0) noexcept;
[[nodiscard]] StringRef weekday_name_long(i32 sun0) noexcept;

// Legacy numeric format code table (0..31); returns empty StringRef if out of range.
[[nodiscard]] StringRef legacy_dateform_pattern(i32 code) noexcept;

// Formats `dt` using legacy date-string tokens (`yyyy`, `yy`, `mmmm`, `mmm`, `mm`, `m`, `QQ`,
// `dddd`, `ddd`, `dd`, `d`, `HH`, `MM`, `SS`, and 12h `AM`/`PM`).
[[nodiscard]] String format_legacy_datestr(
    const CivilDateTime& dt,
    StringRef fmt,
    Allocator* alloc = default_allocator()
);

// Formats `dt` using ISO-style datetime tokens (`uuuu`/`yyyy`, `uu`/`yy`, `QQQ`/`QQ`,
// `MMMM`, `MMM`, `MM`, `dd`, `HH`, `mm`, `ss.SSS`, `ss`), or auto-default when `fmt` is empty.
[[nodiscard]] String format_iso_datetime(
    const CivilDateTime& dt,
    StringRef fmt,
    Allocator* alloc = default_allocator()
);

// Parses a date/time string with an explicit legacy format pattern or auto-detection.
[[nodiscard]] Optional<CivilDateTime> parse_date_string(
    StringRef str,
    StringRef explicit_fmt = "",
    i32 current_century = 2000
) noexcept;

[[nodiscard]] ParseError keel_parse(StringRef str, CivilDateTime& out) noexcept;

} // namespace keel
