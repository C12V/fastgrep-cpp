#include "formatter.hpp"

#include <algorithm>
#include <iomanip>
#include <locale>
#include <sstream>

namespace fastgrep {
namespace {

constexpr std::string_view kAnsiReset = "\033[0m";
constexpr std::string_view kAnsiFile = "\033[1;35m";
constexpr std::string_view kAnsiLineMatch = "\033[32m";
constexpr std::string_view kAnsiLineContext = "\033[36m";
constexpr std::string_view kAnsiMatch = "\033[1;31m";
constexpr std::string_view kAnsiSep = "\033[2m";

std::string highlight_line(const LineResult& line, bool use_color) {
    if (!use_color || !line.is_match || line.matches.empty()) {
        return line.content;
    }

    std::string out;
    out.reserve(line.content.size() + line.matches.size() * 12);

    std::size_t cursor = 0;
    for (const MatchSpan& span : line.matches) {
        if (span.start > line.content.size()) {
            break;
        }
        const std::size_t start = std::max(span.start, cursor);
        if (start > cursor) {
            out.append(line.content, cursor, start - cursor);
        }
        const std::size_t max_len = line.content.size() - start;
        const std::size_t len = std::min(span.length, max_len);
        if (len > 0) {
            out.append(kAnsiMatch);
            out.append(line.content, start, len);
            out.append(kAnsiReset);
        }
        cursor = start + len;
    }

    if (cursor < line.content.size()) {
        out.append(line.content, cursor, line.content.size() - cursor);
    }

    return out;
}

std::string format_json(const ScanOutput& output) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(3);

    oss << "{\n";
    oss << "  \"results\": [";
    if (!output.results.empty()) {
        oss << "\n";
    }

    for (std::size_t i = 0; i < output.results.size(); ++i) {
        const FileResult& file = output.results[i];
        oss << "    {\n";
        oss << "      \"file\": \"" << escape_json(file.path) << "\",\n";
        oss << "      \"matches_count\": " << file.match_count << ",\n";
        oss << "      \"matching_lines\": " << file.matching_lines << ",\n";
        oss << "      \"lines\": [";
        if (!file.lines.empty()) {
            oss << "\n";
        }

        for (std::size_t j = 0; j < file.lines.size(); ++j) {
            const LineResult& line = file.lines[j];
            oss << "        {\n";
            oss << "          \"line\": " << line.line_number << ",\n";
            oss << "          \"is_match\": " << (line.is_match ? "true" : "false") << ",\n";
            oss << "          \"text\": \"" << escape_json(line.content) << "\",\n";
            oss << "          \"spans\": [";
            for (std::size_t k = 0; k < line.matches.size(); ++k) {
                const MatchSpan& span = line.matches[k];
                if (k > 0) {
                    oss << ", ";
                }
                oss << "{\"start\": " << span.start << ", \"length\": " << span.length << "}";
            }
            oss << "]\n";
            oss << "        }" << (j + 1 < file.lines.size() ? "," : "") << "\n";
        }

        if (!file.lines.empty()) {
            oss << "      ";
        }
        oss << "]\n";
        oss << "    }" << (i + 1 < output.results.size() ? "," : "") << "\n";
    }

    if (!output.results.empty()) {
        oss << "  ";
    }
    oss << "],\n";

    oss << "  \"stats\": {\n";
    oss << "    \"files_scanned\": " << output.stats.files_scanned << ",\n";
    oss << "    \"files_matched\": " << output.stats.files_matched << ",\n";
    oss << "    \"files_skipped_binary\": " << output.stats.files_skipped_binary << ",\n";
    oss << "    \"files_skipped_ext\": " << output.stats.files_skipped_ext << ",\n";
    oss << "    \"files_errors\": " << output.stats.files_errors << ",\n";
    oss << "    \"total_matches\": " << output.stats.total_matches << ",\n";
    oss << "    \"total_matching_lines\": " << output.stats.total_matching_lines << ",\n";
    oss << "    \"elapsed_ms\": " << output.stats.elapsed_ms << "\n";
    oss << "  }\n";
    oss << "}\n";

    return oss.str();
}

std::string format_text(const ScanOutput& output, const Options& options) {
    const bool use_color = !options.no_color;
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(3);

    for (std::size_t i = 0; i < output.results.size(); ++i) {
        const FileResult& file = output.results[i];
        if (i > 0 && options.context_lines > 0) {
            oss << "\n";
        }

        std::size_t prev_line = 0;
        for (const LineResult& line : file.lines) {
            if (options.context_lines > 0 && prev_line > 0 && line.line_number > prev_line + 1) {
                if (use_color) {
                    oss << kAnsiSep << "--" << kAnsiReset << "\n";
                } else {
                    oss << "--\n";
                }
            }
            prev_line = line.line_number;

            if (use_color) {
                oss << kAnsiFile << file.path << kAnsiReset << ":";
                if (line.is_match) {
                    oss << kAnsiLineMatch << line.line_number << kAnsiReset << ":";
                } else {
                    oss << kAnsiLineContext << line.line_number << kAnsiReset << "-";
                }
            } else {
                oss << file.path << ":" << line.line_number << (line.is_match ? ":" : "-");
            }

            oss << highlight_line(line, use_color) << "\n";
        }
    }

    oss << "Resumo: " << output.stats.files_scanned << " arquivos varridos, "
        << output.stats.total_matches << " ocorrencias encontradas em "
        << output.stats.files_matched << " arquivos";
    if (output.stats.files_skipped_binary > 0) {
        oss << ", " << output.stats.files_skipped_binary << " binarios ignorados";
    }
    oss << " (" << output.stats.elapsed_ms << " ms)\n";

    return oss.str();
}

} // namespace

std::string escape_json(std::string_view input) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() + 8);

    for (char ch : input) {
        const auto byte = static_cast<unsigned char>(ch);
        switch (byte) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (byte < 0x20) {
                    out += "\\u00";
                    out.push_back(kHexDigits[(byte >> 4) & 0x0F]);
                    out.push_back(kHexDigits[byte & 0x0F]);
                } else {
                    out.push_back(static_cast<char>(byte));
                }
                break;
        }
    }

    return out;
}

bool should_use_color(const Options& options, bool is_tty) noexcept {
    if (options.json_output || options.no_color) {
        return false;
    }
    return is_tty;
}

std::string format_output(const ScanOutput& output, const Options& options) {
    if (options.json_output) {
        return format_json(output);
    }
    return format_text(output, options);
}

} // namespace fastgrep
