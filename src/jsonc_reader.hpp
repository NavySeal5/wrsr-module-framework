#pragma once
#include "definitions.hpp"
#include "identifier.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <utility>
namespace mbf::jsonc {
class Reader {
    std::string_view file_, text_;
    std::size_t pos_ = 0;

  public:
    Reader(std::string_view file, std::string_view text) : file_(file), text_(text) {
        if (text.size() > std::size_t{4} * 1024 * 1024)
            fail("Definition file exceeds 4 MiB");
        if (text.starts_with("\xef\xbb\xbf"))
            text_.remove_prefix(3);
        check_encoding();
    }
    std::pair<std::size_t, std::size_t> coordinates(std::size_t at) const {
        std::size_t row = 1, col = 1;
        for (std::size_t i = 0; i < at; ++i) {
            if (text_[i] == '\r' || text_[i] == '\n') {
                if (text_[i] != '\n' || !i || text_[i - 1] != '\r')
                    ++row;
                col = 1;
            } else if ((static_cast<unsigned char>(text_[i]) & 0xc0) != 0x80)
                ++col;
        }
        return {row, col};
    }
    std::string location(std::size_t at) const {
        const auto place = coordinates(at);
        return std::string(file_) + ":" + std::to_string(place.first) + ":" + std::to_string(place.second);
    }
    [[noreturn]] void error_at(std::size_t at, std::string_view why) const {
        const auto place = coordinates(at);
        throw DefinitionError(file_, place.first, place.second, why);
    }
    [[noreturn]] void fail(std::string_view why) const {
        error_at(pos_, why);
    }
    std::size_t position() const {
        return pos_;
    }
    bool at(char c) const {
        return pos_ < text_.size() && text_[pos_] == c;
    }
    bool boolean() {
        const auto rest = text_.substr(pos_);
        if (!rest.starts_with("true") && !rest.starts_with("false"))
            fail("Expected a boolean");
        const bool value = rest.starts_with("true");
        pos_ += value ? 4 : 5;
        skip();
        return value;
    }
    bool at_string() const {
        return pos_ < text_.size() && text_[pos_] == '"';
    }
    void end() {
        skip();
        if (pos_ != text_.size())
            fail("Unexpected data after the root object");
    }
    template <class F> void object(F field) {
        expect('{');
        Names keys;
        if (take('}'))
            return;
        do {
            const auto start = pos_;
            const auto key = string();
            if (!keys.insert(key).second)
                error_at(start, "Duplicate property");
            expect(':');
            field(key, start);
            if (take('}'))
                return;
            expect(',');
        } while (!take('}'));
    }
    template <class F> void array(F element) {
        expect('[');
        if (take(']'))
            return;
        do {
            element();
            if (take(']'))
                return;
            expect(',');
        } while (!take(']'));
    }
    std::string string() {
        if (!match('"'))
            fail("Expected a quoted string");
        std::string out;
        while (pos_ < text_.size()) {
            const auto c = text_[pos_++];
            if (c == '"') {
                skip();
                return out;
            }
            if (static_cast<unsigned char>(c) < 32)
                error_at(pos_ - 1, "Control character in string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ == text_.size())
                fail("Incomplete escape");
            const auto code = text_[pos_++];
            switch (code) {
            case '"':
            case '\\':
            case '/':
                out += code;
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u':
                unicode(out);
                break;
            default:
                error_at(pos_ - 1, "Unknown string escape");
            }
        }
        fail("Unterminated string");
    }
    std::string label() {
        const auto start = pos_;
        auto value = string();
        if (value.empty())
            error_at(start, "Empty text");
        return value;
    }
    std::string id() {
        const auto start = pos_;
        auto value = label();
        if (identifier(value.c_str()) != value)
            error_at(start, "Expected a namespaced identifier of at most 127 bytes");
        return value;
    }
    double number(bool* integer = nullptr) {
        const auto start = pos_;
        match('-');
        if (!match('0'))
            digits();
        if (match('.'))
            digits();
        if (match('e') || match('E')) {
            if (!match('-'))
                match('+');
            digits();
        }
        const auto* begin = text_.data() + start;
        const auto* end = text_.data() + pos_;
        double value = 0;
        const auto parsed = std::from_chars(begin, end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(value))
            error_at(start, "Number outside supported range");
        if (integer)
            *integer = exact_integer(text_.substr(start, pos_ - start));
        skip();
        return value;
    }
    std::uint32_t count() {
        const auto start = pos_;
        bool exact = false;
        const auto n = number(&exact);
        if (!exact || n < 1 || n > std::numeric_limits<std::uint32_t>::max() || std::trunc(n) != n)
            error_at(start, "Expected a positive 32-bit integer");
        return static_cast<std::uint32_t>(n);
    }
    void skip() {
        while (pos_ < text_.size()) {
            const auto c = text_[pos_];
            if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
                ++pos_;
                continue;
            }
            if (c != '/')
                return;
            if (text_.substr(pos_, 2) == "//") {
                const auto e = text_.find_first_of("\r\n", pos_ + 2);
                pos_ = std::min(e, text_.size());
            } else if (text_.substr(pos_, 2) == "/*") {
                const auto e = text_.find("*/", pos_ + 2);
                if (e == std::string_view::npos)
                    fail("Unterminated block comment");
                pos_ = e + 2;
            } else
                fail("Invalid comment");
        }
    }

  private:
    // Do not accept fractional counts that round to an integer in binary64.
    static bool exact_integer(std::string_view token) {
        const auto marker = token.find_first_of("eE");
        const auto digits = token.substr(0, marker);
        const auto last = digits.find_last_of("123456789");
        if (last == std::string_view::npos)
            return true;
        const auto point = digits.find('.');
        int exponent = 0;
        if (marker != std::string_view::npos) {
            auto exp = token.substr(marker + 1);
            const bool negative = exp.front() == '-';
            if (negative || exp.front() == '+')
                exp.remove_prefix(1);
            for (char c : exp)
                exponent = std::min(5000000, exponent * 10 + (c - '0'));
            if (negative)
                exponent = -exponent;
        }
        const int boundary = static_cast<int>(std::min(point, digits.size()));
        const int needed = static_cast<int>(last) + (last < point ? 1 : 0) - boundary;
        return exponent >= needed;
    }
    void check_encoding() const {
        for (std::size_t i = 0; i < text_.size();) {
            const auto start = i;
            const auto c = static_cast<unsigned char>(text_[i++]);
            if (!c)
                error_at(start, "Unexpected NUL");
            if (c < 128)
                continue;
            if (c < 0xc2 || c > 0xf4)
                error_at(start, "Invalid UTF-8 start");
            const int count = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            for (int j = 0; j < count; ++j) {
                if (i == text_.size())
                    error_at(start, "Truncated UTF-8");
                const auto next = static_cast<unsigned char>(text_[i++]);
                if (next < 0x80 || next > 0xbf ||
                    (!j && ((c == 0xe0 && next < 0xa0) || (c == 0xed && next >= 0xa0) ||
                            (c == 0xf0 && next < 0x90) || (c == 0xf4 && next >= 0x90))))
                    error_at(start, "Invalid UTF-8 sequence");
            }
        }
    }
    bool match(char wanted) {
        if (pos_ == text_.size() || text_[pos_] != wanted)
            return false;
        ++pos_;
        return true;
    }
    bool take(char wanted) {
        if (!match(wanted))
            return false;
        skip();
        return true;
    }
    void expect(char wanted) {
        if (!take(wanted))
            fail(std::string("Expected '") + wanted + "'");
    }
    void digits() {
        const auto start = pos_;
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9')
            ++pos_;
        if (start == pos_)
            fail("Expected digits");
    }
    unsigned quad() {
        if (text_.size() - pos_ < 4)
            fail("Incomplete Unicode escape");
        unsigned value = 0;
        const auto* first = text_.data() + pos_;
        const auto result = std::from_chars(first, first + 4, value, 16);
        if (result.ec != std::errc{} || result.ptr != first + 4)
            fail("Expected four hexadecimal digits");
        pos_ += 4;
        return value;
    }
    void unicode(std::string& out) {
        auto cp = quad();
        if (cp >= 0xd800 && cp <= 0xdbff) {
            if (!match('\\') || !match('u'))
                fail("Missing low surrogate");
            const auto tail = quad();
            if (tail < 0xdc00 || tail > 0xdfff)
                error_at(pos_ - 4, "Invalid low surrogate");
            cp = 0x10000 + ((cp - 0xd800) << 10) + (tail - 0xdc00);
        } else if (!cp || (cp >= 0xdc00 && cp <= 0xdfff))
            error_at(pos_ - 4, "Invalid Unicode scalar");
        if (cp < 128) {
            out += static_cast<char>(cp);
            return;
        }
        const int remaining = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
        const unsigned prefix = remaining == 1 ? 0xc0u : remaining == 2 ? 0xe0u : 0xf0u;
        out += static_cast<char>(prefix | (cp >> (6 * remaining)));
        for (int i = remaining - 1; i >= 0; --i)
            out += static_cast<char>(0x80 | ((cp >> (6 * i)) & 63));
    }
};

} // namespace mbf::jsonc
