#include "keel/calendar.h"
#include "keel/format.h"
#include "keel/number.h"
#include "keel/utf8.h"

namespace keel {

namespace {

inline constexpr const char* kMonthShort[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

inline constexpr const char* kMonthLong[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

inline constexpr const char* kWeekdayShort[7] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
};

inline constexpr const char* kWeekdayLong[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday",
    "Thursday", "Friday", "Saturday"
};

inline constexpr const char* kLegacyDateForm[32] = {
    "dd-mmm-yyyy HH:MM:SS", // 0
    "dd-mmm-yyyy",          // 1
    "mm/dd/yy",             // 2
    "mmm",                  // 3
    "m",                    // 4
    "mm",                   // 5
    "mm/dd",                // 6
    "dd",                   // 7
    "ddd",                  // 8
    "d",                    // 9
    "yyyy",                 // 10
    "yy",                   // 11
    "mmmyy",                // 12
    "HH:MM:SS",             // 13
    "HH:MM:SS PM",          // 14
    "HH:MM",                // 15
    "HH:MM PM",             // 16
    "QQ-yy",                // 17
    "QQ",                   // 18
    "dd/mm",                // 19
    "dd/mm/yy",             // 20
    "mmm.dd,yyyy HH:MM:SS", // 21
    "mmm.dd,yyyy",          // 22
    "mm/dd/yyyy",           // 23
    "dd/mm/yyyy",           // 24
    "yy/mm/dd",             // 25
    "yyyy/mm/dd",           // 26
    "QQ-yyyy",              // 27
    "mmmyyyy",              // 28
    "yyyy-mm-dd",           // 29
    "yyyymmddTHHMMSS",      // 30
    "yyyy-mm-dd HH:MM:SS",  // 31
};

[[nodiscard]] i32 normalize_month_1based(i64 month) noexcept {
    const i64 m0 = ((month - 1) % 12 + 12) % 12;
    return as<i32>(m0 + 1);
}

[[nodiscard]] bool try_parse_legacy_format(
    StringRef s,
    StringRef fmt,
    i32 current_century,
    CivilDateTime& out
) noexcept {
    i64 y = 0;
    i32 mo = 1;
    i32 d = 1;
    i32 h = 0;
    i32 mi = 0;
    f64 sec = 0.0;
    usize si = 0;
    usize fi = 0;

    auto read_num = [&](i32 max_digits) noexcept -> i64 {
        i64 v = 0;
        i32 n = 0;
        while (si < s.size() && n < max_digits && is_ascii_digit(s[si])) {
            v = v * 10 + as<i64>(s[si] - '0');
            ++si;
            ++n;
        }
        return (n > 0) ? v : -1;
    };

    auto fmt_at = [&](StringRef tok) noexcept -> bool {
        return fmt.substr(fi).starts_with(tok);
    };

    while (fi < fmt.size()) {
        if (fmt_at("yyyy")) {
            const i64 v = read_num(4);
            if (v < 0) return false;
            y = v;
            fi += 4u;
        } else if (fmt_at("yy")) {
            const i64 v = read_num(2);
            if (v < 0) return false;
            y = as<i64>(current_century) + v;
            fi += 2u;
        } else if (fmt_at("mmmm") || fmt_at("mmm")) {
            const usize mlen = fmt_at("mmmm") ? 4u : 3u;
            if (si + 3u > s.size()) return false;
            const StringRef m3 = s.substr(si, 3u);
            i32 m_idx = -1;
            for (i32 k = 0; k < 12; ++k) {
                if (m3.equals_ignore_ascii_case(kMonthShort[k])) {
                    m_idx = k + 1;
                    break;
                }
            }
            if (m_idx < 0) return false;
            mo = m_idx;
            si += 3u;
            if (mlen == 4u) {
                while (si < s.size() && is_ascii_alpha(s[si])) {
                    ++si;
                }
            }
            fi += mlen;
        } else if (fmt_at("mm")) {
            const i64 v = read_num(2);
            if (v < 0) return false;
            mo = as<i32>(v);
            fi += 2u;
        } else if (fmt_at("dd")) {
            const i64 v = read_num(2);
            if (v < 0) return false;
            d = as<i32>(v);
            fi += 2u;
        } else if (fmt_at("HH")) {
            const i64 v = read_num(2);
            if (v < 0) return false;
            h = as<i32>(v);
            fi += 2u;
        } else if (fmt_at("MM")) {
            const i64 v = read_num(2);
            if (v < 0) return false;
            mi = as<i32>(v);
            fi += 2u;
        } else if (fmt_at("SS")) {
            const i64 v = read_num(2);
            if (v < 0) return false;
            sec = as<f64>(v);
            fi += 2u;
            if (si < s.size() && (s[si] == '.' || s[si] == ',')) {
                ++si;
                f64 scale = 0.1;
                while (si < s.size() && is_ascii_digit(s[si])) {
                    sec += as<f64>(s[si] - '0') * scale;
                    scale *= 0.1;
                    ++si;
                }
            }
        } else {
            if (si >= s.size() || s[si] != fmt[fi]) return false;
            ++si;
            ++fi;
        }
    }

    while (si < s.size() && is_ascii_space(s[si])) {
        ++si;
    }
    if (si != s.size()) return false;

    out.year = y;
    out.month = mo;
    out.day = d;
    out.hour = h;
    out.minute = mi;
    out.second = sec;
    out.is_nat = false;
    return true;
}

} // namespace

i32 week_of_year(
    i64 year,
    i32 month,
    i32 day,
    i32 week_start_1based,
    bool iso_four_day_rule
) noexcept {
    if (week_start_1based < 1 || week_start_1based > 7) {
        week_start_1based = ((week_start_1based - 1) % 7 + 7) % 7 + 1;
    }

    i64 norm_y = 0;
    i32 norm_m = 1;
    i32 norm_d = 1;
    civil_from_days(days_from_civil(year, month, day), norm_y, norm_m, norm_d);
    const i32 doy = day_of_year(norm_y, norm_m, norm_d);

    auto wd_jan1_1based = [](i64 yr) noexcept -> i32 {
        return day_of_week_sun0(days_from_civil(yr, 1, 1)) + 1;
    };

    const i32 offset = (wd_jan1_1based(norm_y) - week_start_1based + 7) % 7;
    if (!iso_four_day_rule) {
        return (doy - 1 + offset) / 7 + 1;
    }

    const i32 partial = (offset == 0) ? 0 : (7 - offset);
    const i32 first_ws = (offset == 0) ? 1 : (8 - offset);
    if (partial >= 4) {
        return (doy - 1 + offset) / 7 + 1;
    }
    if (doy >= first_ws) {
        return (doy - first_ws) / 7 + 1;
    }

    const i64 yp = norm_y - 1;
    const i32 doyp = is_leap_year(yp) ? 366 : 365;
    const i32 offp = (wd_jan1_1based(yp) - week_start_1based + 7) % 7;
    const i32 partp = (offp == 0) ? 0 : (7 - offp);
    const i32 fwp = (offp == 0) ? 1 : (8 - offp);
    if (partp >= 4) {
        return (doyp - 1 + offp) / 7 + 1;
    }
    return (doyp - fwp) / 7 + 1;
}

void calendar_add_months(
    i64 year,
    i32 month,
    i32 day,
    i64 delta_months,
    i64& out_year,
    i32& out_month,
    i32& out_day
) noexcept {
    const i64 m0 = as<i64>(month - 1) + delta_months;
    const i64 y_new = year + (m0 >= 0 ? (m0 / 12) : ((m0 - 11) / 12));
    const i32 m_new = as<i32>(m0 - (y_new - year) * 12 + 1);
    const i32 max_d = days_in_month(y_new, m_new);
    out_year = y_new;
    out_month = m_new;
    out_day = (day < max_d) ? day : max_d;
}

f64 compose_serial_day(f64 y, f64 m, f64 d, f64 h, f64 mi, f64 s) noexcept {
    if (is_nan(y) || is_nan(m) || is_nan(d) || is_nan(h) || is_nan(mi) || is_nan(s)) {
        return kNaN;
    }
    const i64 yi = as<i64>(floor(y));
    const i64 mi_i = as<i64>(floor(m));
    const i64 di = as<i64>(floor(d));
    const f64 frac_d = (d - as<f64>(di)) + (h * 3600.0 + mi * 60.0 + s) / kSecondsPerDay;
    const i64 days_since_1970 = days_from_civil(yi, mi_i, di);
    return as<f64>(days_since_1970) + kSerialDayUnixEpoch + frac_d;
}

CivilDateTime decompose_serial_day(f64 serial_day) noexcept {
    CivilDateTime out;
    if (!is_finite(serial_day)) {
        out.is_nat = true;
        return out;
    }
    const f64 shifted = serial_day - kSerialDayUnixEpoch;
    i64 whole_days = as<i64>(floor(shifted));
    const f64 rem_sec = (shifted - as<f64>(whole_days)) * kSecondsPerDay;
    f64 rounded_ms = round(rem_sec * 1000.0);
    if (rounded_ms >= 86400000.0) {
        whole_days += 1;
        rounded_ms -= 86400000.0;
    } else if (rounded_ms < 0.0) {
        whole_days -= 1;
        rounded_ms += 86400000.0;
    }
    civil_from_days(whole_days, out.year, out.month, out.day);
    const i64 total_whole_sec = as<i64>(rounded_ms / 1000.0);
    const f64 ms_part = rounded_ms - as<f64>(total_whole_sec) * 1000.0;
    out.hour = as<i32>(total_whole_sec / 3600);
    out.minute = as<i32>((total_whole_sec % 3600) / 60);
    out.second = as<f64>(total_whole_sec % 60) + ms_part / 1000.0;
    return out;
}

StringRef month_name_short(i32 month) noexcept {
    if (month < 1 || month > 12) return {};
    return StringRef(kMonthShort[month - 1]);
}

StringRef month_name_long(i32 month) noexcept {
    if (month < 1 || month > 12) return {};
    return StringRef(kMonthLong[month - 1]);
}

StringRef weekday_name_short(i32 sun0) noexcept {
    if (sun0 < 0 || sun0 > 6) return {};
    return StringRef(kWeekdayShort[sun0]);
}

StringRef weekday_name_long(i32 sun0) noexcept {
    if (sun0 < 0 || sun0 > 6) return {};
    return StringRef(kWeekdayLong[sun0]);
}

StringRef legacy_dateform_pattern(i32 code) noexcept {
    if (code < 0 || code > 31) return {};
    return StringRef(kLegacyDateForm[code]);
}

String format_legacy_datestr(const CivilDateTime& dt, StringRef fmt, Allocator* alloc) {
    Allocator* eff_alloc = alloc ? alloc : default_allocator();
    if (dt.is_nat) {
        return String::from("NaT", eff_alloc);
    }

    const i32 si = round_i32(dt.second);
    if (fmt.empty()) {
        const bool has_time = (dt.hour != 0 || dt.minute != 0 || si != 0);
        fmt = has_time ? StringRef("dd-mmm-yyyy HH:MM:SS") : StringRef("dd-mmm-yyyy");
    }

    bool hour12 = false;
    for (usize k = 0; k + 1u < fmt.size(); ++k) {
        const char a = to_ascii_lower(fmt[k]);
        const char b = to_ascii_lower(fmt[k + 1u]);
        if ((a == 'a' || a == 'p') && b == 'm') {
            hour12 = true;
            break;
        }
    }

    const i32 m1 = normalize_month_1based(dt.month);
    const StringRef m_short = month_name_short(m1);
    const StringRef m_long = month_name_long(m1);
    const i32 dow = day_of_week_sun0(days_from_civil(dt.year, dt.month, dt.day));
    const StringRef d_short = weekday_name_short(dow);
    const StringRef d_long = weekday_name_long(dow);
    const i32 hi = dt.hour;
    const i32 h12 = (hi % 12 == 0) ? 12 : (hi % 12);
    const i32 yy2 = as<i32>(((dt.year % 100) + 100) % 100);

    String out(eff_alloc);
    usize i = 0;
    auto at = [&](StringRef tok) noexcept -> bool {
        return fmt.substr(i).starts_with(tok);
    };

    while (i < fmt.size()) {
        if (at("yyyy")) {
            format_into(out, "{:04}", dt.year);
            i += 4u;
        } else if (at("yy")) {
            format_into(out, "{:02}", yy2);
            i += 2u;
        } else if (at("mmmm")) {
            out.append(m_long);
            i += 4u;
        } else if (at("mmm")) {
            out.append(m_short);
            i += 3u;
        } else if (at("mm")) {
            format_into(out, "{:02}", m1);
            i += 2u;
        } else if (at("m")) {
            out.push_back(m_short[0]);
            i += 1u;
        } else if (at("QQ")) {
            out.push_back('Q');
            out.push_back(as<char>('0' + ((m1 - 1) / 3 + 1)));
            i += 2u;
        } else if (at("dddd")) {
            out.append(d_long);
            i += 4u;
        } else if (at("ddd")) {
            out.append(d_short);
            i += 3u;
        } else if (at("dd")) {
            format_into(out, "{:02}", dt.day);
            i += 2u;
        } else if (at("d")) {
            out.push_back(d_short[0]);
            i += 1u;
        } else if (at("HH")) {
            if (hour12) {
                if (h12 >= 0 && h12 < 10) {
                    out.push_back(' ');
                }
                format_into(out, "{}", h12);
            } else {
                format_into(out, "{:02}", hi);
            }
            i += 2u;
        } else if (at("MM")) {
            format_into(out, "{:02}", dt.minute);
            i += 2u;
        } else if (at("SS")) {
            format_into(out, "{:02}", si);
            i += 2u;
        } else if (hour12 && i + 1u < fmt.size() &&
                   ((to_ascii_lower(fmt[i]) == 'a' || to_ascii_lower(fmt[i]) == 'p') &&
                    to_ascii_lower(fmt[i + 1u]) == 'm')) {
            out.append((hi < 12) ? "AM" : "PM");
            i += 2u;
        } else {
            out.push_back(fmt[i]);
            ++i;
        }
    }
    return out;
}

String format_iso_datetime(const CivilDateTime& dt, StringRef fmt, Allocator* alloc) {
    Allocator* eff_alloc = alloc ? alloc : default_allocator();
    if (dt.is_nat) {
        return String::from("NaT", eff_alloc);
    }

    StringRef f = fmt;
    if (f.empty()) {
        const bool has_time = (dt.hour != 0 || dt.minute != 0 || dt.second != 0.0);
        f = has_time ? StringRef("dd-MMM-uuuu HH:mm:ss") : StringRef("dd-MMM-uuuu");
    }

    const i32 m1 = normalize_month_1based(dt.month);
    const StringRef mmm = month_name_short(m1);
    const StringRef mmmm = month_name_long(m1);
    const i32 whole_sec = as<i32>(floor(dt.second + 1e-9));

    char y4_buf[32];
    char m2_buf[16];
    char d2_buf[16];
    char h2_buf[16];
    char mi2_buf[16];
    char s2_buf[16];
    const StringRef y4 = format_buf(MutStringRef(y4_buf, sizeof(y4_buf)), "{:04}", dt.year);
    const StringRef m2 = format_buf(MutStringRef(m2_buf, sizeof(m2_buf)), "{:02}", m1);
    const StringRef d2 = format_buf(MutStringRef(d2_buf, sizeof(d2_buf)), "{:02}", dt.day);
    const StringRef h2 = format_buf(MutStringRef(h2_buf, sizeof(h2_buf)), "{:02}", dt.hour);
    const StringRef mi2 = format_buf(MutStringRef(mi2_buf, sizeof(mi2_buf)), "{:02}", dt.minute);
    const StringRef s2 = format_buf(MutStringRef(s2_buf, sizeof(s2_buf)), "{:02}", whole_sec);

    if (f == "dd-MMM-uuuu" || f == "dd-MMM-yyyy") {
        return format_alloc(eff_alloc, "{}-{}-{}", d2, mmm, y4);
    }
    if (f == "dd-MMM-uuuu HH:mm:ss" || f == "dd-MMM-yyyy HH:mm:ss") {
        return format_alloc(eff_alloc, "{}-{}-{} {}:{}:{}", d2, mmm, y4, h2, mi2, s2);
    }
    if (f == "yyyy-MM-dd" || f == "uuuu-MM-dd") {
        return format_alloc(eff_alloc, "{}-{}-{}", y4, m2, d2);
    }
    if (f == "yyyy-MM-dd HH:mm:ss" || f == "uuuu-MM-dd HH:mm:ss") {
        return format_alloc(eff_alloc, "{}-{}-{} {}:{}:{}", y4, m2, d2, h2, mi2, s2);
    }

    String res(eff_alloc);
    auto match_at = [&](usize pos, StringRef tok) noexcept -> bool {
        return pos + tok.size() <= f.size() && f.substr(pos, tok.size()) == tok;
    };

    const i32 q = (m1 - 1) / 3 + 1;
    const i64 yy2 = ((dt.year % 100) + 100) % 100;

    for (usize i = 0; i < f.size();) {
        if (match_at(i, "uuuu") || match_at(i, "yyyy")) {
            res.append(y4);
            i += 4u;
        } else if (match_at(i, "uu") || match_at(i, "yy")) {
            format_into(res, "{:02}", yy2);
            i += 2u;
        } else if (match_at(i, "QQQ")) {
            format_into(res, "Q{}", q);
            i += 3u;
        } else if (match_at(i, "QQ")) {
            format_into(res, "Q{}", q);
            i += 2u;
        } else if (match_at(i, "MMMM")) {
            res.append(mmmm);
            i += 4u;
        } else if (match_at(i, "MMM")) {
            res.append(mmm);
            i += 3u;
        } else if (match_at(i, "MM")) {
            res.append(m2);
            i += 2u;
        } else if (match_at(i, "dd")) {
            res.append(d2);
            i += 2u;
        } else if (match_at(i, "HH")) {
            res.append(h2);
            i += 2u;
        } else if (match_at(i, "mm")) {
            res.append(mi2);
            i += 2u;
        } else if (match_at(i, "ss.SSS")) {
            const i64 total_ms = max(i64{0}, round_i64(dt.second * 1000.0));
            const i64 sec_part = total_ms / 1000;
            const i64 ms_part = total_ms % 1000;
            format_into(res, "{:02}.{:03}", sec_part, ms_part);
            i += 6u;
        } else if (match_at(i, "ss")) {
            res.append(s2);
            i += 2u;
        } else {
            res.push_back(f[i++]);
        }
    }
    return res;
}

Optional<CivilDateTime> parse_date_string(
    StringRef str,
    StringRef explicit_fmt,
    i32 current_century
) noexcept {
    CivilDateTime out;
    if (!explicit_fmt.empty()) {
        if (try_parse_legacy_format(str, explicit_fmt, current_century, out)) {
            return out;
        }
        return kNullOpt;
    }

    static constexpr const char* kAutoFmts[] = {
        "yyyy-mm-dd HH:MM:SS",
        "yyyy-mm-ddTHH:MM:SS",
        "yyyy-mm-dd",
        "dd-mmm-yyyy HH:MM:SS",
        "dd-mmm-yyyy",
        "yyyy/mm/dd HH:MM:SS",
        "yyyy/mm/dd",
        "mm/dd/yyyy HH:MM:SS",
        "mm/dd/yyyy",
        "HH:MM:SS",
        "dd-mmmm-yyyy",
    };

    for (usize i = 0; i < sizeof(kAutoFmts) / sizeof(kAutoFmts[0]); ++i) {
        if (try_parse_legacy_format(str, kAutoFmts[i], current_century, out)) {
            return out;
        }
    }
    return kNullOpt;
}

namespace {

[[nodiscard]] bool parse_fixed_2digits(StringRef str, usize pos, i32& out_val) noexcept {
    if (pos + 2u > str.size()) return false;
    const char c0 = str[pos];
    const char c1 = str[pos + 1u];
    if (!is_ascii_digit(c0) || !is_ascii_digit(c1)) return false;
    out_val = as<i32>(c0 - '0') * 10 + as<i32>(c1 - '0');
    return true;
}

} // namespace

ParseError keel_parse(StringRef str, CivilDateTime& out) noexcept {
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0u};
    if (str.equals_ignore_ascii_case("NaT")) {
        out = CivilDateTime{};
        out.is_nat = true;
        return ParseError::ok();
    }

    usize pos = 0u;
    bool neg_year = false;
    if (str[pos] == '-') {
        neg_year = true;
        ++pos;
    } else if (str[pos] == '+') {
        ++pos;
    }

    const usize year_start = pos;
    const u64 pos_max = as<u64>(Limits<i64>::kMax);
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
        if (year_acc == pos_max + 1ULL) {
            year = Limits<i64>::kMin;
        } else {
            year = -as<i64>(year_acc);
        }
    } else {
        year = as<i64>(year_acc);
    }

    if (pos >= str.size() || str[pos] != '-') {
        return ParseError{ErrorCode::InvalidData, pos};
    }
    ++pos;

    const usize month_pos = pos;
    i32 month = 0;
    if (!parse_fixed_2digits(str, pos, month) || month < 1 || month > 12) {
        return ParseError{ErrorCode::InvalidData, month_pos};
    }
    pos += 2u;

    if (pos >= str.size() || str[pos] != '-') {
        return ParseError{ErrorCode::InvalidData, pos};
    }
    ++pos;

    const usize day_pos = pos;
    i32 day = 0;
    if (!parse_fixed_2digits(str, pos, day) || day < 1 || day > days_in_month(year, month)) {
        return ParseError{ErrorCode::InvalidData, day_pos};
    }
    pos += 2u;

    i32 hour = 0;
    i32 minute = 0;
    f64 second = 0.0;

    if (pos < str.size()) {
        const char sep = str[pos];
        if (sep != 'T' && sep != 't' && sep != ' ') {
            return ParseError{ErrorCode::InvalidData, pos};
        }
        ++pos;

        const usize hour_pos = pos;
        if (!parse_fixed_2digits(str, pos, hour) || hour < 0 || hour > 23) {
            return ParseError{ErrorCode::InvalidData, hour_pos};
        }
        pos += 2u;

        if (pos >= str.size() || str[pos] != ':') {
            return ParseError{ErrorCode::InvalidData, pos};
        }
        ++pos;

        const usize min_pos = pos;
        if (!parse_fixed_2digits(str, pos, minute) || minute < 0 || minute > 59) {
            return ParseError{ErrorCode::InvalidData, min_pos};
        }
        pos += 2u;

        if (pos >= str.size() || str[pos] != ':') {
            return ParseError{ErrorCode::InvalidData, pos};
        }
        ++pos;

        const usize sec_pos = pos;
        i32 sec_whole = 0;
        if (!parse_fixed_2digits(str, pos, sec_whole) || sec_whole < 0 || sec_whole > 59) {
            return ParseError{ErrorCode::InvalidData, sec_pos};
        }
        pos += 2u;
        second = as<f64>(sec_whole);

        if (pos < str.size() && str[pos] == '.') {
            ++pos;
            if (pos >= str.size() || !is_ascii_digit(str[pos])) {
                return ParseError{ErrorCode::InvalidData, pos};
            }
            u64 frac_num = 0ULL;
            f64 frac_div = 1.0;
            usize frac_digits = 0u;
            while (pos < str.size() && is_ascii_digit(str[pos])) {
                if (frac_digits < 15u) {
                    frac_num = frac_num * 10ULL + as<u64>(str[pos] - '0');
                    frac_div *= 10.0;
                    ++frac_digits;
                }
                ++pos;
            }
            second += as<f64>(frac_num) / frac_div;
        }

        if (pos < str.size() && (str[pos] == 'Z' || str[pos] == 'z')) {
            ++pos;
        }
        if (pos != str.size()) {
            return ParseError{ErrorCode::InvalidData, pos};
        }
    }

    out.year = year;
    out.month = month;
    out.day = day;
    out.hour = hour;
    out.minute = minute;
    out.second = second;
    out.is_nat = false;
    return ParseError::ok();
}

} // namespace keel
