#include "matcher.hpp"

#include <cctype>
#include <stdexcept>

namespace fastgrep {

unsigned char BoyerMooreHorspool::normalize_byte(unsigned char c, bool ignore_case) noexcept {
    if (!ignore_case) {
        return c;
    }
    return static_cast<unsigned char>(std::tolower(c));
}

BoyerMooreHorspool::BoyerMooreHorspool(std::string pattern, bool ignore_case)
    : raw_pattern_(std::move(pattern)),
      ignore_case_(ignore_case),
      shift_table_{} {
    normalized_pattern_.reserve(raw_pattern_.size());
    for (char ch : raw_pattern_) {
        normalized_pattern_.push_back(
            static_cast<char>(normalize_byte(static_cast<unsigned char>(ch), ignore_case_)));
    }

    const std::size_t m = normalized_pattern_.size();
    const std::size_t default_shift = (m == 0) ? 1 : m;
    shift_table_.fill(default_shift);

    // Preenche tabela de deslocamento para todos os bytes exceto o ultimo.
    if (m > 1) {
        for (std::size_t i = 0; i < m - 1; ++i) {
            const auto byte = static_cast<unsigned char>(normalized_pattern_[i]);
            shift_table_[byte] = m - 1 - i;
        }
    }
}

std::vector<MatchSpan> BoyerMooreHorspool::find_all(std::string_view text) const {
    std::vector<MatchSpan> matches;
    const std::size_t m = normalized_pattern_.size();
    const std::size_t n = text.size();

    if (m == 0 || m > n) {
        return matches;
    }

    std::size_t pos = 0;
    while (pos <= n - m) {
        std::size_t j = m - 1;
        while (normalize_byte(static_cast<unsigned char>(text[pos + j]), ignore_case_) ==
               static_cast<unsigned char>(normalized_pattern_[j])) {
            if (j == 0) {
                matches.push_back(MatchSpan{pos, m});
                break;
            }
            --j;
        }

        if (j == 0 &&
            normalize_byte(static_cast<unsigned char>(text[pos]), ignore_case_) ==
                static_cast<unsigned char>(normalized_pattern_[0])) {
            // Avanca pelo tamanho do padrao para retornar ocorrencias nao sobrepostas.
            pos += m;
        } else {
            const auto bad_char =
                normalize_byte(static_cast<unsigned char>(text[pos + m - 1]), ignore_case_);
            pos += shift_table_[bad_char];
        }
    }

    return matches;
}

bool BoyerMooreHorspool::contains(std::string_view text) const {
    const std::size_t m = normalized_pattern_.size();
    const std::size_t n = text.size();

    if (m == 0 || m > n) {
        return false;
    }

    std::size_t pos = 0;
    while (pos <= n - m) {
        std::size_t j = m - 1;
        while (normalize_byte(static_cast<unsigned char>(text[pos + j]), ignore_case_) ==
               static_cast<unsigned char>(normalized_pattern_[j])) {
            if (j == 0) {
                return true;
            }
            --j;
        }
        const auto bad_char =
            normalize_byte(static_cast<unsigned char>(text[pos + m - 1]), ignore_case_);
        pos += shift_table_[bad_char];
    }

    return false;
}

Matcher::Matcher(std::string pattern, bool ignore_case, bool use_regex)
    : pattern_(std::move(pattern)),
      ignore_case_(ignore_case),
      use_regex_(use_regex),
      bmh_(use_regex ? std::string{} : pattern_, ignore_case_) {
    if (use_regex_) {
        std::regex_constants::syntax_option_type flags = std::regex_constants::ECMAScript;
        if (ignore_case_) {
            flags |= std::regex_constants::icase;
        }
        try {
            regex_.assign(pattern_, flags);
        } catch (const std::regex_error& e) {
            throw std::runtime_error("Expressao regular invalida '" + pattern_ + "': " + e.what());
        }
    }
}

std::vector<MatchSpan> Matcher::find_all(std::string_view text) const {
    if (!use_regex_) {
        return bmh_.find_all(text);
    }

    std::vector<MatchSpan> matches;
    const char* const begin = text.data();
    const char* const end = begin + text.size();

    std::cmatch match;
    const char* cursor = begin;
    while (cursor <= end) {
        const std::regex_constants::match_flag_type flags =
            (cursor == begin) ? std::regex_constants::match_default
                              : std::regex_constants::match_prev_avail;
        if (!std::regex_search(cursor, end, match, regex_, flags)) {
            break;
        }

        const auto offset = static_cast<std::size_t>(match[0].first - begin);
        const auto length = static_cast<std::size_t>(match[0].second - match[0].first);
        matches.push_back(MatchSpan{offset, length});

        if (length == 0) {
            if (match[0].second == end) {
                break;
            }
            cursor = match[0].second + 1;
        } else {
            cursor = match[0].second;
        }
    }

    return matches;
}

bool Matcher::contains(std::string_view text) const {
    if (!use_regex_) {
        return bmh_.contains(text);
    }
    return std::regex_search(text.data(), text.data() + text.size(), regex_);
}

} // namespace fastgrep
