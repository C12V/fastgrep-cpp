#ifndef FASTGREP_SCANNER_HPP
#define FASTGREP_SCANNER_HPP

#include "matcher.hpp"
#include "options.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fastgrep {

struct LineResult {
    std::size_t line_number = 0; // 1-based
    std::string content;
    bool is_match = false;
    std::vector<MatchSpan> matches;
};

struct FileResult {
    std::string path;
    std::vector<LineResult> lines;
    std::size_t match_count = 0;
    std::size_t matching_lines = 0;
};

struct ScanStats {
    std::size_t files_scanned = 0;
    std::size_t files_matched = 0;
    std::size_t files_skipped_binary = 0;
    std::size_t files_skipped_ext = 0;
    std::size_t files_errors = 0;
    std::size_t total_matches = 0;
    std::size_t total_matching_lines = 0;
    double elapsed_ms = 0.0;
};

struct ScanOutput {
    std::vector<FileResult> results;
    ScanStats stats;
};

// Detecta se um buffer contem bytes nulos indicando conteudo binario.
bool is_binary_buffer(std::string_view data) noexcept;

// Le os primeiros bytes de um arquivo para detectar se e binario.
bool is_binary_file(const std::filesystem::path& path);

// Retorna true se o diretorio deve ser ignorado automaticamente (ex.: .git).
bool should_skip_directory(const std::filesystem::path& dir_path);

// Verifica se o caminho atende ao filtro de extensoes (vazio = aceita todos).
bool matches_extension(const std::filesystem::path& path,
                       const std::unordered_set<std::string>& extensions);

// Varre conteudo textual em memoria e extrai linhas com match e contexto (-C N).
FileResult scan_content(std::string path_label,
                        std::string_view content,
                        const Matcher& matcher,
                        std::size_t context_lines);

// Varre um unico arquivo no disco.
bool scan_file(const std::filesystem::path& path,
               const Matcher& matcher,
               std::size_t context_lines,
               FileResult& out_result,
               bool& was_binary,
               std::string& error_message);

// Executa busca recursiva multi-thread sobre todos os caminhos em Options.
ScanOutput scan_paths(const Options& options, const Matcher& matcher);

} // namespace fastgrep

#endif // FASTGREP_SCANNER_HPP
