#include "options.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>
#include <thread>

namespace fastgrep {
namespace {

bool parse_size_t(std::string_view value, std::size_t& out) {
    if (value.empty() || value.front() == '-' || value.front() == '+') {
        return false;
    }
    std::size_t parsed = 0;
    const char* begin = value.data();
    const char* end = begin + value.size();
    auto [ptr, ec] = std::from_chars(begin, end, parsed);
    if (ec != std::errc{} || ptr != end) {
        return false;
    }
    out = parsed;
    return true;
}

bool consume_value(int argc, char* argv[], int& index, std::string_view inline_value,
                   bool has_inline, std::string_view flag_name, std::string_view& out_value,
                   std::string& error) {
    if (has_inline) {
        out_value = inline_value;
        return true;
    }
    if (index + 1 >= argc) {
        error = "Opcao '" + std::string(flag_name) + "' requer um argumento.";
        return false;
    }
    ++index;
    out_value = argv[index];
    return true;
}

} // namespace

std::string normalize_extension(std::string_view ext) {
    // Remove espacos ao redor
    while (!ext.empty() && std::isspace(static_cast<unsigned char>(ext.front()))) {
        ext.remove_prefix(1);
    }
    while (!ext.empty() && std::isspace(static_cast<unsigned char>(ext.back()))) {
        ext.remove_suffix(1);
    }
    // Remove ponto(s) inicial(is)
    while (!ext.empty() && ext.front() == '.') {
        ext.remove_prefix(1);
    }

    std::string normalized;
    normalized.reserve(ext.size());
    for (char ch : ext) {
        normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return normalized;
}

void add_extensions(std::string_view raw, std::unordered_set<std::string>& out) {
    std::size_t start = 0;
    while (start <= raw.size()) {
        const std::size_t comma = raw.find(',', start);
        const std::string_view token =
            (comma == std::string_view::npos) ? raw.substr(start) : raw.substr(start, comma - start);
        std::string normalized = normalize_extension(token);
        if (!normalized.empty()) {
            out.insert(std::move(normalized));
        }
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
}

std::size_t effective_threads(const Options& options) noexcept {
    if (options.threads > 0) {
        return options.threads;
    }
    const unsigned int detected = std::thread::hardware_concurrency();
    return detected == 0 ? 1u : static_cast<std::size_t>(detected);
}

ParseResult parse_args(int argc, char* argv[]) {
    ParseResult result;
    std::vector<std::string> positionals;
    bool end_of_flags = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);

        if (!end_of_flags && arg == "--") {
            end_of_flags = true;
            continue;
        }

        if (!end_of_flags && arg.size() >= 2 && arg.front() == '-') {
            if (arg == "-h" || arg == "--help") {
                result.options.show_help = true;
                result.ok = true;
                return result;
            }
            if (arg == "-i" || arg == "--ignore-case") {
                result.options.ignore_case = true;
                continue;
            }
            if (arg == "-E" || arg == "--regex") {
                result.options.use_regex = true;
                continue;
            }
            if (arg == "--json") {
                result.options.json_output = true;
                continue;
            }
            if (arg == "--no-color") {
                result.options.no_color = true;
                continue;
            }

            if (arg == "-C" || arg == "--context" ||
                arg.starts_with("--context=") || (arg.starts_with("-C") && arg.size() > 2)) {
                const bool has_eq = arg.starts_with("--context=");
                const bool has_short_inline = arg.starts_with("-C") && arg.size() > 2;
                const bool has_inline = has_eq || has_short_inline;
                std::string_view inline_val;
                if (has_eq) {
                    inline_val = arg.substr(std::string_view("--context=").size());
                } else if (has_short_inline) {
                    inline_val = (arg[2] == '=') ? arg.substr(3) : arg.substr(2);
                }

                std::string_view val;
                if (!consume_value(argc, argv, i, inline_val, has_inline, "-C/--context", val,
                                   result.error)) {
                    return result;
                }
                std::size_t ctx = 0;
                if (!parse_size_t(val, ctx)) {
                    result.error = "Valor invalido para -C/--context: '" + std::string(val) + "'.";
                    return result;
                }
                result.options.context_lines = ctx;
                continue;
            }

            if (arg == "--ext" || arg.starts_with("--ext=")) {
                const bool has_eq = arg.starts_with("--ext=");
                const std::string_view inline_val =
                    has_eq ? arg.substr(std::string_view("--ext=").size()) : std::string_view{};
                std::string_view val;
                if (!consume_value(argc, argv, i, inline_val, has_eq, "--ext", val, result.error)) {
                    return result;
                }
                const std::size_t before = result.options.extensions.size();
                add_extensions(val, result.options.extensions);
                if (result.options.extensions.size() == before && normalize_extension(val).empty()) {
                    result.error = "Valor invalido para --ext: '" + std::string(val) + "'.";
                    return result;
                }
                continue;
            }

            if (arg == "-j" || arg == "--threads" ||
                arg.starts_with("--threads=") || (arg.starts_with("-j") && arg.size() > 2)) {
                const bool has_eq = arg.starts_with("--threads=");
                const bool has_short_inline = arg.starts_with("-j") && arg.size() > 2;
                const bool has_inline = has_eq || has_short_inline;
                std::string_view inline_val;
                if (has_eq) {
                    inline_val = arg.substr(std::string_view("--threads=").size());
                } else if (has_short_inline) {
                    inline_val = (arg[2] == '=') ? arg.substr(3) : arg.substr(2);
                }

                std::string_view val;
                if (!consume_value(argc, argv, i, inline_val, has_inline, "-j/--threads", val,
                                   result.error)) {
                    return result;
                }
                std::size_t thr = 0;
                if (!parse_size_t(val, thr) || thr == 0) {
                    result.error =
                        "Valor invalido para -j/--threads: '" + std::string(val) + "' (deve ser >= 1).";
                    return result;
                }
                result.options.threads = thr;
                continue;
            }

            result.error = "Opcao desconhecida: '" + std::string(arg) + "'.";
            return result;
        }

        positionals.emplace_back(arg);
    }

    if (positionals.empty()) {
        result.error = "Padrao de busca nao informado. Use --help para ver as opcoes.";
        return result;
    }

    result.options.pattern = std::move(positionals.front());
    if (result.options.pattern.empty()) {
        result.error = "O padrao de busca nao pode ser vazio.";
        return result;
    }

    if (positionals.size() == 1) {
        result.options.paths.emplace_back(".");
    } else {
        for (std::size_t i = 1; i < positionals.size(); ++i) {
            result.options.paths.emplace_back(std::move(positionals[i]));
        }
    }

    result.ok = true;
    return result;
}

std::string format_help(std::string_view program_name) {
    std::ostringstream oss;
    oss << "fastgrep-cpp - Buscador de texto multi-thread em C++20\n\n"
        << "Uso:\n"
        << "  " << program_name << " [OPCOES] <PADRAO> [CAMINHO...]\n\n"
        << "Opcoes:\n"
        << "  -i, --ignore-case     Busca sem diferenciar maiusculas e minusculas\n"
        << "  -E, --regex           Interpreta o padrao como expressao regular (std::regex)\n"
        << "  -C, --context N       Exibe N linhas de contexto antes e depois de cada ocorrencia\n"
        << "      --ext EXT         Filtra por extensao (ex.: --ext cpp,hpp ou multiplos --ext)\n"
        << "      --json            Emite saida em JSON estruturado\n"
        << "      --no-color        Desativa cores ANSI na saida\n"
        << "  -j, --threads N       Define o numero de threads trabalhadoras (>= 1)\n"
        << "  -h, --help            Exibe esta ajuda e encerra\n"
        << "      --                Encerra o parsing de flags\n\n"
        << "Exemplos:\n"
        << "  " << program_name << " \"ThreadPool\" src include\n"
        << "  " << program_name << " -i -C 2 --ext cpp,hpp \"boyer\" .\n"
        << "  " << program_name << " -E --json -j 4 \"std::[a-z_]+\" .\n";
    return oss.str();
}

} // namespace fastgrep
