#include "formatter.hpp"
#include "matcher.hpp"
#include "options.hpp"
#include "scanner.hpp"

#include <exception>
#include <iostream>
#include <unistd.h>

int main(int argc, char* argv[]) {
    fastgrep::ParseResult parsed = fastgrep::parse_args(argc, argv);

    if (parsed.options.show_help) {
        const char* prog = (argc > 0 && argv[0] != nullptr) ? argv[0] : "fastgrep";
        std::cout << fastgrep::format_help(prog);
        return 0;
    }

    if (!parsed.ok) {
        std::cerr << "Erro: " << parsed.error << "\n";
        return 2;
    }

    fastgrep::Options options = std::move(parsed.options);
    const bool is_tty = (isatty(STDOUT_FILENO) == 1);
    if (!fastgrep::should_use_color(options, is_tty)) {
        options.no_color = true;
    }

    try {
        const fastgrep::Matcher matcher(options.pattern, options.ignore_case, options.use_regex);
        const fastgrep::ScanOutput output = fastgrep::scan_paths(options, matcher);
        std::cout << fastgrep::format_output(output, options);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Erro: " << e.what() << "\n";
        return 2;
    }
}
