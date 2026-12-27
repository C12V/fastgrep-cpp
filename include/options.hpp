#ifndef FASTGREP_OPTIONS_HPP
#define FASTGREP_OPTIONS_HPP

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fastgrep {

struct Options {
    std::string pattern;
    std::vector<std::filesystem::path> paths;
    bool ignore_case = false;
    bool use_regex = false;
    std::size_t context_lines = 0;
    std::unordered_set<std::string> extensions;
    bool json_output = false;
    bool no_color = false;
    std::size_t threads = 0; // 0 = autodetectar via hardware_concurrency()
    bool show_help = false;
};

struct ParseResult {
    Options options;
    bool ok = false;
    std::string error;
};

// Normaliza uma extensao para lowercase sem ponto inicial (ex.: ".CPP" -> "cpp").
std::string normalize_extension(std::string_view ext);

// Adiciona extensoes de uma lista separada por virgulas (ex.: "cpp,.hpp,h").
void add_extensions(std::string_view raw, std::unordered_set<std::string>& out);

// Retorna o numero efetivo de threads a usar.
std::size_t effective_threads(const Options& options) noexcept;

// Faz o parse dos argumentos da linha de comando.
ParseResult parse_args(int argc, char* argv[]);

// Texto de ajuda exibido com -h / --help.
std::string format_help(std::string_view program_name);

} // namespace fastgrep

#endif // FASTGREP_OPTIONS_HPP
