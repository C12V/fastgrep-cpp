#include "scanner.hpp"
#include "thread_pool.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <future>
#include <sstream>

namespace fastgrep {
namespace {

constexpr std::size_t kBinaryProbeBytes = 8192;

std::vector<std::string_view> split_lines(std::string_view content) {
    std::vector<std::string_view> lines;
    if (content.empty()) {
        return lines;
    }

    std::size_t start = 0;
    while (start < content.size()) {
        const std::size_t nl = content.find('\n', start);
        if (nl == std::string_view::npos) {
            std::string_view line = content.substr(start);
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            lines.push_back(line);
            break;
        }
        std::string_view line = content.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        start = nl + 1;
    }

    return lines;
}

struct FileTaskOutcome {
    bool ok = false;
    bool was_binary = false;
    bool has_error = false;
    FileResult result;
};

} // namespace

bool is_binary_buffer(std::string_view data) noexcept {
    return data.find('\0') != std::string_view::npos;
}

bool is_binary_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    std::array<char, kBinaryProbeBytes> buffer{};
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto read_count = static_cast<std::size_t>(file.gcount());
    return is_binary_buffer(std::string_view(buffer.data(), read_count));
}

bool should_skip_directory(const std::filesystem::path& dir_path) {
    const std::string name = dir_path.filename().string();
    return name == ".git";
}

bool matches_extension(const std::filesystem::path& path,
                       const std::unordered_set<std::string>& extensions) {
    if (extensions.empty()) {
        return true;
    }
    const std::string ext = normalize_extension(path.extension().string());
    if (ext.empty()) {
        return false;
    }
    return extensions.contains(ext);
}

FileResult scan_content(std::string path_label,
                        std::string_view content,
                        const Matcher& matcher,
                        std::size_t context_lines) {
    FileResult file_result;
    file_result.path = std::move(path_label);

    const std::vector<std::string_view> lines = split_lines(content);
    const std::size_t total_lines = lines.size();
    if (total_lines == 0) {
        return file_result;
    }

    std::vector<std::vector<MatchSpan>> line_matches(total_lines);
    std::vector<bool> include_line(total_lines, false);

    for (std::size_t i = 0; i < total_lines; ++i) {
        std::vector<MatchSpan> spans = matcher.find_all(lines[i]);
        if (!spans.empty()) {
            file_result.match_count += spans.size();
            file_result.matching_lines += 1;
            line_matches[i] = std::move(spans);

            const std::size_t ctx_start = (i > context_lines) ? (i - context_lines) : 0;
            const std::size_t ctx_end =
                std::min(total_lines - 1, i + std::min(context_lines, total_lines - 1 - i));
            for (std::size_t k = ctx_start; k <= ctx_end; ++k) {
                include_line[k] = true;
            }
        }
    }

    for (std::size_t i = 0; i < total_lines; ++i) {
        if (!include_line[i]) {
            continue;
        }
        LineResult lr;
        lr.line_number = i + 1;
        lr.content = std::string(lines[i]);
        lr.is_match = !line_matches[i].empty();
        lr.matches = std::move(line_matches[i]);
        file_result.lines.push_back(std::move(lr));
    }

    return file_result;
}

bool scan_file(const std::filesystem::path& path,
               const Matcher& matcher,
               std::size_t context_lines,
               FileResult& out_result,
               bool& was_binary,
               std::string& error_message) {
    was_binary = false;
    error_message.clear();

    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        error_message = "Nao foi possivel abrir o arquivo: " + path.string();
        return false;
    }

    std::array<char, kBinaryProbeBytes> probe{};
    file.read(probe.data(), static_cast<std::streamsize>(probe.size()));
    const auto probe_count = static_cast<std::size_t>(file.gcount());

    if (is_binary_buffer(std::string_view(probe.data(), probe_count))) {
        was_binary = true;
        return true;
    }

    std::string content;
    content.reserve(probe_count);
    content.append(probe.data(), probe_count);

    if (file) {
        std::ostringstream rest;
        rest << file.rdbuf();
        const std::string tail = rest.str();
        if (is_binary_buffer(tail)) {
            was_binary = true;
            return true;
        }
        content.append(tail);
    }

    out_result = scan_content(path.generic_string(), content, matcher, context_lines);
    return true;
}

ScanOutput scan_paths(const Options& options, const Matcher& matcher) {
    const auto start_time = std::chrono::steady_clock::now();

    ScanOutput output;
    std::vector<std::filesystem::path> candidate_files;

    std::error_code ec;
    for (const auto& root : options.paths) {
        ec.clear();
        if (!std::filesystem::exists(root, ec) || ec) {
            output.stats.files_errors += 1;
            continue;
        }

        if (std::filesystem::is_regular_file(root, ec) && !ec) {
            if (matches_extension(root, options.extensions)) {
                candidate_files.push_back(root);
            } else {
                output.stats.files_skipped_ext += 1;
            }
            continue;
        }

        if (std::filesystem::is_directory(root, ec) && !ec) {
            if (should_skip_directory(root)) {
                continue;
            }

            std::filesystem::recursive_directory_iterator it(
                root, std::filesystem::directory_options::skip_permission_denied, ec);
            const std::filesystem::recursive_directory_iterator end;

            for (; it != end; it.increment(ec)) {
                if (ec) {
                    output.stats.files_errors += 1;
                    ec.clear();
                    continue;
                }

                const std::filesystem::path entry_path = it->path();
                if (it->is_directory(ec) && !ec) {
                    if (should_skip_directory(entry_path)) {
                        it.disable_recursion_pending();
                    }
                    continue;
                }
                if (ec) {
                    ec.clear();
                    continue;
                }

                if (!it->is_regular_file(ec) || ec) {
                    ec.clear();
                    continue;
                }

                if (!matches_extension(entry_path, options.extensions)) {
                    output.stats.files_skipped_ext += 1;
                    continue;
                }

                candidate_files.push_back(entry_path);
            }
        }
    }

    // Ordena caminhos para manter saida deterministica entre execucoes paralelas.
    std::sort(candidate_files.begin(), candidate_files.end(),
              [](const std::filesystem::path& a, const std::filesystem::path& b) {
                  return a.generic_string() < b.generic_string();
              });

    const std::size_t num_threads = effective_threads(options);
    ThreadPool pool(num_threads);

    std::vector<std::future<FileTaskOutcome>> futures;
    futures.reserve(candidate_files.size());

    for (const auto& file_path : candidate_files) {
        futures.push_back(pool.enqueue([file_path, &matcher, ctx = options.context_lines]() {
            FileTaskOutcome outcome;
            std::string err;
            outcome.ok = scan_file(file_path, matcher, ctx, outcome.result, outcome.was_binary, err);
            outcome.has_error = !outcome.ok;
            return outcome;
        }));
    }

    for (auto& fut : futures) {
        FileTaskOutcome outcome = fut.get();
        if (outcome.has_error) {
            output.stats.files_errors += 1;
            continue;
        }
        if (outcome.was_binary) {
            output.stats.files_skipped_binary += 1;
            continue;
        }
        output.stats.files_scanned += 1;
        if (outcome.result.match_count > 0) {
            output.stats.files_matched += 1;
            output.stats.total_matches += outcome.result.match_count;
            output.stats.total_matching_lines += outcome.result.matching_lines;
            output.results.push_back(std::move(outcome.result));
        }
    }

    pool.shutdown();

    const auto end_time = std::chrono::steady_clock::now();
    output.stats.elapsed_ms =
        std::chrono::duration<double, std::milli>(end_time - start_time).count();

    return output;
}

} // namespace fastgrep
