#ifndef FASTGREP_MATCHER_HPP
#define FASTGREP_MATCHER_HPP

#include <array>
#include <cstddef>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace fastgrep {

struct MatchSpan {
    std::size_t start = 0;
    std::size_t length = 0;

    bool operator==(const MatchSpan& other) const noexcept = default;
};

// Implementacao do algoritmo Boyer-Moore-Horspool para busca literal rapida.
class BoyerMooreHorspool {
public:
    explicit BoyerMooreHorspool(std::string pattern, bool ignore_case = false);

    std::vector<MatchSpan> find_all(std::string_view text) const;
    bool contains(std::string_view text) const;

    const std::string& pattern() const noexcept { return raw_pattern_; }
    bool ignore_case() const noexcept { return ignore_case_; }

private:
    static unsigned char normalize_byte(unsigned char c, bool ignore_case) noexcept;

    std::string raw_pattern_;
    std::string normalized_pattern_;
    bool ignore_case_;
    std::array<std::size_t, 256> shift_table_;
};

// Motor unificado de busca: literal (Boyer-Moore-Horspool) ou regex (std::regex).
class Matcher {
public:
    Matcher(std::string pattern, bool ignore_case = false, bool use_regex = false);

    std::vector<MatchSpan> find_all(std::string_view text) const;
    bool contains(std::string_view text) const;

    const std::string& pattern() const noexcept { return pattern_; }
    bool ignore_case() const noexcept { return ignore_case_; }
    bool is_regex() const noexcept { return use_regex_; }

private:
    std::string pattern_;
    bool ignore_case_;
    bool use_regex_;
    BoyerMooreHorspool bmh_;
    std::regex regex_;
};

} // namespace fastgrep

#endif // FASTGREP_MATCHER_HPP
