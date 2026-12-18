#include "keel/time.h"
#include "keel/calendar.h"
#include "keel/utf8.h"

#if defined(_WIN32)
#include "win32_compat.h"
#else
#include <time.h>
#endif

namespace keel {

namespace {

#if defined(_WIN32)
[[nodiscard]] CalendarTime system_time_to_calendar(const SYSTEMTIME& st) noexcept {
    static constexpr i32 kDaysBeforeMonth[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    const i32 year = as<i32>(st.wYear);
    const i32 month = clamp(as<i32>(st.wMonth), 1, 12);
    const i32 day = clamp(as<i32>(st.wDay), 1, 31);
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    const i32 doy = kDaysBeforeMonth[month - 1] + day + ((leap && month > 2) ? 1 : 0);
    return CalendarTime{
        .year = year,
        .month = month,
        .day = day,
        .hour = clamp(as<i32>(st.wHour), 0, 23),
        .minute = clamp(as<i32>(st.wMinute), 0, 59),
        .second = clamp(as<i32>(st.wSecond), 0, 59),
        .millisecond = clamp(as<i32>(st.wMilliseconds), 0, 999),
        .day_of_week = clamp(as<i32>(st.wDayOfWeek), 0, 6),
        .day_of_year = clamp(doy, 1, 366),
    };
}
#else
[[nodiscard]] CalendarTime tm_to_calendar(const struct tm& t, i32 ms) noexcept {
    return CalendarTime{
        .year = as<i32>(t.tm_year) + 1900,
        .month = clamp(as<i32>(t.tm_mon) + 1, 1, 12),
        .day = clamp(as<i32>(t.tm_mday), 1, 31),
        .hour = clamp(as<i32>(t.tm_hour), 0, 23),
        .minute = clamp(as<i32>(t.tm_min), 0, 59),
        .second = clamp(as<i32>(t.tm_sec), 0, 59),
        .millisecond = clamp(ms, 0, 999),
        .day_of_week = clamp(as<i32>(t.tm_wday), 0, 6),
        .day_of_year = clamp(as<i32>(t.tm_yday) + 1, 1, 366),
    };
}
#endif

} // namespace

u64 monotonic_ns() noexcept {
#if defined(_WIN32)
    static const u64 s_freq = []() noexcept -> u64 {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f.QuadPart > 0 ? as<u64>(f.QuadPart) : 10000000ULL;
    }();
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    const u64 ticks = as<u64>(counter.QuadPart);
    const u64 whole_sec = ticks / s_freq;
    const u64 rem_ticks = ticks % s_freq;
    return whole_sec * 1000000000ULL + (rem_ticks * 1000000000ULL) / s_freq;
#else
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return as<u64>(ts.tv_sec) * 1000000000ULL + as<u64>(ts.tv_nsec);
#endif
}

i64 wall_clock_ns() noexcept {
#if defined(_WIN32)
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    // Windows FILETIME epoch is 1601-01-01 in 100ns ticks; Unix epoch is 1970-01-01.
    static constexpr u64 kUnixEpochTicks = 116444736000000000ULL;
    if (uli.QuadPart < kUnixEpochTicks) {
        return -as<i64>((kUnixEpochTicks - uli.QuadPart) * 100ULL);
    }
    return as<i64>((uli.QuadPart - kUnixEpochTicks) * 100ULL);
#else
    struct timespec ts {};
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return 0;
    }
    return as<i64>(ts.tv_sec) * 1000000000LL + as<i64>(ts.tv_nsec);
#endif
}

CalendarTime local_time() noexcept {
#if defined(_WIN32)
    SYSTEMTIME st{};
    GetLocalTime(&st);
    return system_time_to_calendar(st);
#else
    struct timespec ts {};
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return {};
    }
    struct tm local_tm {};
    if (!localtime_r(&ts.tv_sec, &local_tm)) {
        return {};
    }
    return tm_to_calendar(local_tm, as<i32>(ts.tv_nsec / 1000000L));
#endif
}

CalendarTime utc_time() noexcept {
#if defined(_WIN32)
    SYSTEMTIME st{};
    GetSystemTime(&st);
    return system_time_to_calendar(st);
#else
    struct timespec ts {};
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return {};
    }
    struct tm utc_tm {};
    if (!gmtime_r(&ts.tv_sec, &utc_tm)) {
        return {};
    }
    return tm_to_calendar(utc_tm, as<i32>(ts.tv_nsec / 1000000L));
#endif
}

void sleep_ns(u64 ns) noexcept {
    if (ns == 0) return;
#if defined(__EMSCRIPTEN__)
    keel::unused(ns);
#elif defined(_WIN32)
    const u64 target = monotonic_ns() + ns;
    for (;;) {
        const u64 now = monotonic_ns();
        if (now >= target) break;
        const u64 rem = target - now;
        if (rem >= 2000000ULL) {
            Sleep(static_cast<DWORD>(rem / 1000000ULL));
        }
    }
#else
    const u64 target = monotonic_ns() + ns;
    for (;;) {
        const u64 now = monotonic_ns();
        if (now >= target) break;
        const u64 rem = target - now;
        struct timespec ts {};
        ts.tv_sec = static_cast<time_t>(rem / 1000000000ULL);
        ts.tv_nsec = as<long>(rem % 1000000000ULL);
        nanosleep(&ts, nullptr);
    }
#endif
}

namespace {

[[nodiscard]] bool parse_cal_2digits(StringRef str, usize pos, i32& out_val) noexcept {
    if (pos + 2u > str.size()) return false;
    const char c0 = str[pos];
    const char c1 = str[pos + 1u];
    if (!is_ascii_digit(c0) || !is_ascii_digit(c1)) return false;
    out_val = as<i32>(c0 - '0') * 10 + as<i32>(c1 - '0');
    return true;
}

} // namespace

ParseError keel_parse(StringRef str, CalendarTime& out) noexcept {
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0u};

    usize pos = 0u;
    bool neg_year = false;
    if (str[pos] == '-') {
        neg_year = true;
        ++pos;
    } else if (str[pos] == '+') {
        ++pos;
    }

    const usize year_start = pos;
    const u64 pos_max = as<u64>(Limits<i32>::kMax);
    const u64 max_abs = neg_year ? (pos_max + 1ULL) : pos_max;
    const u64 cutoff = max_abs / 10ULL;
    const u64 cutlim = max_abs % 10ULL;

    u64 year_acc = 0ULL;
    while (pos < str.size() && is_ascii_digit(str[pos])) {
        const u64 ud = as<u64>(str[pos] - '0');
        if (year_acc > cutoff || (year_acc == cutoff && ud > cutlim)) {
            return ParseError{ErrorCode::Overflow, pos};
        }
        year_acc = year_acc * 10ULL + ud;
        ++pos;
    }
    if (pos - year_start < 4u) {
        return ParseError{ErrorCode::InvalidData, pos};
    }

    i64 year = 0;
    if (neg_year) {
        year = (year_acc == pos_max + 1ULL) ? as<i64>(Limits<i32>::kMin) : -as<i64>(year_acc);
    } else {
        year = as<i64>(year_acc);
    }

    if (pos >= str.size() || str[pos] != '-') {
        return ParseError{ErrorCode::InvalidData, pos};
    }
    ++pos;

    const usize month_pos = pos;
    i32 month = 0;
    if (!parse_cal_2digits(str, pos, month) || month < 1 || month > 12) {
        return ParseError{ErrorCode::InvalidData, month_pos};
    }
    pos += 2u;

    if (pos >= str.size() || str[pos] != '-') {
        return ParseError{ErrorCode::InvalidData, pos};
    }
    ++pos;

    const usize day_pos = pos;
    i32 day = 0;
    if (!parse_cal_2digits(str, pos, day) || day < 1 || day > days_in_month(year, month)) {
        return ParseError{ErrorCode::InvalidData, day_pos};
    }
    pos += 2u;

    i32 hour = 0;
    i32 minute = 0;
    i32 second = 0;
    i32 millisecond = 0;

    if (pos < str.size()) {
        const char sep = str[pos];
        if (sep != 'T' && sep != 't' && sep != ' ') {
            return ParseError{ErrorCode::InvalidData, pos};
        }
        ++pos;

        const usize hour_pos = pos;
        if (!parse_cal_2digits(str, pos, hour) || hour < 0 || hour > 23) {
            return ParseError{ErrorCode::InvalidData, hour_pos};
        }
        pos += 2u;

        if (pos >= str.size() || str[pos] != ':') {
            return ParseError{ErrorCode::InvalidData, pos};
        }
        ++pos;

        const usize min_pos = pos;
        if (!parse_cal_2digits(str, pos, minute) || minute < 0 || minute > 59) {
            return ParseError{ErrorCode::InvalidData, min_pos};
        }
        pos += 2u;

        if (pos >= str.size() || str[pos] != ':') {
            return ParseError{ErrorCode::InvalidData, pos};
        }
        ++pos;

        const usize sec_pos = pos;
        if (!parse_cal_2digits(str, pos, second) || second < 0 || second > 59) {
            return ParseError{ErrorCode::InvalidData, sec_pos};
        }
        pos += 2u;

        if (pos < str.size() && str[pos] == '.') {
            ++pos;
            const usize frac_start = pos;
            if (pos >= str.size() || !is_ascii_digit(str[pos])) {
                return ParseError{ErrorCode::InvalidData, pos};
            }
            i32 ms_digits = 0;
            i32 ms_val = 0;
            bool round_up = false;
            while (pos < str.size() && is_ascii_digit(str[pos])) {
                const i32 d = as<i32>(str[pos] - '0');
                if (ms_digits < 3) {
                    ms_val = ms_val * 10 + d;
                } else if (ms_digits == 3 && d >= 5) {
                    round_up = true;
                }
                ++ms_digits;
                ++pos;
            }
            if (ms_digits == 1) {
                ms_val *= 100;
            } else if (ms_digits == 2) {
                ms_val *= 10;
            }
            if (round_up) {
                ++ms_val;
            }
            if (ms_val >= 1000) {
                ms_val = 0;
                const i64 base_days = days_from_civil(year, month, day);
                const i64 total_sec = as<i64>(hour) * 3600LL + as<i64>(minute) * 60LL + as<i64>(second) + 1LL;
                constexpr i64 kSecPerDay = 86400LL;
                const i64 day_carry = total_sec / kSecPerDay;
                const i64 rem_sec = total_sec % kSecPerDay;
                civil_from_days(base_days + day_carry, year, month, day);
                if (year < as<i64>(Limits<i32>::kMin) || year > as<i64>(Limits<i32>::kMax)) {
                    return ParseError{ErrorCode::Overflow, frac_start};
                }
                hour = as<i32>(rem_sec / 3600LL);
                minute = as<i32>((rem_sec % 3600LL) / 60LL);
                second = as<i32>(rem_sec % 60LL);
            }
            millisecond = ms_val;
        }

        if (pos < str.size() && (str[pos] == 'Z' || str[pos] == 'z')) {
            ++pos;
        }
        if (pos != str.size()) {
            return ParseError{ErrorCode::InvalidData, pos};
        }
    }

    const i64 days = days_from_civil(year, month, day);
    out = CalendarTime{
        .year = as<i32>(year),
        .month = month,
        .day = day,
        .hour = hour,
        .minute = minute,
        .second = second,
        .millisecond = millisecond,
        .day_of_week = day_of_week_sun0(days),
        .day_of_year = day_of_year(year, month, day),
    };
    return ParseError::ok();
}

} // namespace keel
