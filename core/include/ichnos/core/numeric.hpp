#pragma once

/// Portable numeric parsing helpers for SVG-style input.
///
/// std::from_chars for floating-point types is not implemented by every
/// standard library (libc++, used on macOS, only provides the integral
/// overloads), so parsing goes through strtod on a bounded, NUL-terminated
/// copy instead. The token scanner mirrors the grammar std::from_chars
/// accepts (optional sign, digits with at most one decimal point, optional
/// exponent) so path data and attribute lists parse identically everywhere.

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string_view>

namespace ichnos::core {

[[nodiscard]] inline bool is_number_digit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

/// Scans one SVG-style number token starting at sv[start] and returns its end
/// index. Returns start when the input does not begin with a number. An
/// incomplete exponent ("1e", "1e+") is not part of the token, matching
/// std::from_chars, which stops after the mantissa there.
[[nodiscard]] inline std::size_t scan_number_token(std::string_view sv,
                                                   std::size_t start) noexcept {
    std::size_t i = start;
    if (i < sv.size() && (sv[i] == '+' || sv[i] == '-')) {
        ++i;
    }
    std::size_t int_digits = 0;
    while (i < sv.size() && is_number_digit(sv[i])) {
        ++i;
        ++int_digits;
    }
    std::size_t frac_digits = 0;
    if (i < sv.size() && sv[i] == '.') {
        ++i;
        while (i < sv.size() && is_number_digit(sv[i])) {
            ++i;
            ++frac_digits;
        }
    }
    if (int_digits == 0 && frac_digits == 0) {
        return start;
    }
    if (i < sv.size() && (sv[i] == 'e' || sv[i] == 'E')) {
        std::size_t j = i + 1;
        if (j < sv.size() && (sv[j] == '+' || sv[j] == '-')) {
            ++j;
        }
        std::size_t exp_digits = 0;
        while (j < sv.size() && is_number_digit(sv[j])) {
            ++j;
            ++exp_digits;
        }
        if (exp_digits > 0) {
            i = j;
        }
    }
    return i;
}

/// Parses sv completely as a finite decimal number (leading '+' and exponents
/// allowed). Returns false when sv is empty, has stray characters, is a hex
/// literal, or overflows/underflows past the representable range (subnormal
/// results are kept). Never consults the locale beyond the default "C" one
/// (the app never calls setlocale).
[[nodiscard]] inline bool parse_double(std::string_view sv, double& out) noexcept {
    if (sv.empty() || sv.size() > 512 || std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        return false;
    }
    // strtod also accepts C-style hex floats ("0x1p3"); std::from_chars used
    // before does not, so reject hex literals to keep the grammar unchanged.
    if (sv.size() >= 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
        return false;
    }
    char buffer[513];
    for (std::size_t i = 0; i < sv.size(); ++i) {
        buffer[i] = sv[i];
    }
    buffer[sv.size()] = '\0';
    errno = 0;
    char* end = nullptr;
    const double val = std::strtod(buffer, &end);
    // Overflow yields ±inf (ERANGE); reject it.
    if (end != buffer + sv.size() || !std::isfinite(val)) {
        return false;
    }
    // Match std::from_chars: exponents underflowing past the smallest
    // subnormal (to exactly zero) are rejected, subnormal results are kept.
    if (errno == ERANGE && val == 0.0) {
        bool nonzero_mantissa = false;
        for (std::size_t i = 0; i < sv.size(); ++i) {
            if (sv[i] >= '1' && sv[i] <= '9') {
                nonzero_mantissa = true;
                break;
            }
        }
        if (nonzero_mantissa) {
            return false;
        }
    }
    out = val;
    return true;
}

}  // namespace ichnos::core