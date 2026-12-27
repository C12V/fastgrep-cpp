#ifndef FASTGREP_FORMATTER_HPP
#define FASTGREP_FORMATTER_HPP

#include "options.hpp"
#include "scanner.hpp"

#include <string>
#include <string_view>

namespace fastgrep {

// Escapa caracteres especiais para uso seguro em strings JSON (RFC 8259).
std::string escape_json(std::string_view input);

// Determina se cores ANSI devem ser usadas considerando --no-color, --json e TTY.
bool should_use_color(const Options& options, bool is_tty) noexcept;

// Formata o resultado da varredura em ANSI/texto ou JSON estruturado.
std::string format_output(const ScanOutput& output, const Options& options);

} // namespace fastgrep

#endif // FASTGREP_FORMATTER_HPP
