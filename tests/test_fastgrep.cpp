#include "formatter.hpp"
#include "matcher.hpp"
#include "options.hpp"
#include "scanner.hpp"
#include "thread_pool.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_passed = 0;
int g_failed = 0;

struct TestFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

#define EXPECT_TRUE(cond)                                                                         \
    do {                                                                                          \
        if (!(cond)) {                                                                            \
            throw TestFailure("Esperado verdadeiro: " #cond " (linha " +                          \
                              std::to_string(__LINE__) + ")");                                    \
        }                                                                                         \
    } while (0)

#define EXPECT_FALSE(cond) EXPECT_TRUE(!(cond))

#define EXPECT_EQ(actual, expected)                                                               \
    do {                                                                                          \
        const auto& _a = (actual);                                                                \
        const auto& _e = (expected);                                                              \
        if (!(_a == _e)) {                                                                        \
            throw TestFailure("Igualdade falhou em " #actual " == " #expected " (linha " +        \
                              std::to_string(__LINE__) + ")");                                    \
        }                                                                                         \
    } while (0)

#define EXPECT_THROWS(expr)                                                                       \
    do {                                                                                          \
        bool _threw = false;                                                                      \
        try {                                                                                     \
            (void)(expr);                                                                         \
        } catch (const std::exception&) {                                                         \
            _threw = true;                                                                        \
        }                                                                                         \
        if (!_threw) {                                                                            \
            throw TestFailure("Esperava excecao em: " #expr " (linha " +                          \
                              std::to_string(__LINE__) + ")");                                    \
        }                                                                                         \
    } while (0)

void run_test(const std::string& name, const std::function<void()>& fn) {
    try {
        fn();
        ++g_passed;
        std::cout << "[PASS] " << name << "\n";
    } catch (const std::exception& e) {
        ++g_failed;
        std::cout << "[FAIL] " << name << " -> " << e.what() << "\n";
    }
}

class TempDir {
public:
    TempDir() {
        const auto stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = fs::temp_directory_path() / ("fastgrep_test_" + std::to_string(stamp));
        fs::create_directories(path_);
    }

    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }

    const fs::path& path() const noexcept { return path_; }

    void write_text(const fs::path& rel, const std::string& content) const {
        const fs::path full = path_ / rel;
        fs::create_directories(full.parent_path());
        std::ofstream out(full, std::ios::binary);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
    }

    void write_binary(const fs::path& rel, const std::vector<unsigned char>& bytes) const {
        const fs::path full = path_ / rel;
        fs::create_directories(full.parent_path());
        std::ofstream out(full, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }

private:
    fs::path path_;
};

// Validador sintatico JSON (RFC 8259) minimalista para assegurar integridade da saida --json.
class JsonValidator {
public:
    explicit JsonValidator(std::string_view input) : s_(input), pos_(0) {}

    bool validate() {
        skip_ws();
        if (!parse_value()) {
            return false;
        }
        skip_ws();
        return pos_ == s_.size();
    }

private:
    void skip_ws() {
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) {
        if (pos_ < s_.size() && s_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool match_literal(std::string_view lit) {
        if (s_.substr(pos_, lit.size()) == lit) {
            pos_ += lit.size();
            return true;
        }
        return false;
    }

    bool parse_value() {
        skip_ws();
        if (pos_ >= s_.size()) {
            return false;
        }
        const char c = s_[pos_];
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') return parse_string();
        if (c == 't') return match_literal("true");
        if (c == 'f') return match_literal("false");
        if (c == 'n') return match_literal("null");
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        return false;
    }

    bool parse_object() {
        if (!consume('{')) return false;
        skip_ws();
        if (consume('}')) return true;
        for (;;) {
            skip_ws();
            if (!parse_string()) return false;
            skip_ws();
            if (!consume(':')) return false;
            if (!parse_value()) return false;
            skip_ws();
            if (consume('}')) return true;
            if (!consume(',')) return false;
        }
    }

    bool parse_array() {
        if (!consume('[')) return false;
        skip_ws();
        if (consume(']')) return true;
        for (;;) {
            if (!parse_value()) return false;
            skip_ws();
            if (consume(']')) return true;
            if (!consume(',')) return false;
        }
    }

    bool parse_string() {
        if (!consume('"')) return false;
        while (pos_ < s_.size()) {
            const auto ch = static_cast<unsigned char>(s_[pos_++]);
            if (ch == '"') return true;
            if (ch < 0x20) return false;
            if (ch == '\\') {
                if (pos_ >= s_.size()) return false;
                const char esc = s_[pos_++];
                if (esc == '"' || esc == '\\' || esc == '/' || esc == 'b' ||
                    esc == 'f' || esc == 'n' || esc == 'r' || esc == 't') {
                    continue;
                }
                if (esc == 'u') {
                    for (int i = 0; i < 4; ++i) {
                        if (pos_ >= s_.size()) return false;
                        const char h = s_[pos_++];
                        const bool is_hex = (h >= '0' && h <= '9') ||
                                            (h >= 'a' && h <= 'f') ||
                                            (h >= 'A' && h <= 'F');
                        if (!is_hex) return false;
                    }
                    continue;
                }
                return false;
            }
        }
        return false;
    }

    bool parse_number() {
        consume('-');
        if (pos_ >= s_.size()) return false;
        if (s_[pos_] == '0') {
            ++pos_;
        } else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        } else {
            return false;
        }
        if (consume('.')) {
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return false;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        return true;
    }

    std::string_view s_;
    std::size_t pos_;
};

std::string run_command_capture(const std::string& cmd, int& exit_code) {
    FILE* pipe = popen(cmd.c_str(), "r");
    if (pipe == nullptr) {
        exit_code = -1;
        return {};
    }
    std::string output;
    char buffer[512];
    while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }
    const int status = pclose(pipe);
    exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return output;
}

void test_bmh_exact_and_multiple() {
    fastgrep::BoyerMooreHorspool bmh("abc");
    auto matches = bmh.find_all("abc 123 abc xyz abc");
    EXPECT_EQ(matches.size(), std::size_t{3});
    EXPECT_EQ(matches[0], (fastgrep::MatchSpan{0, 3}));
    EXPECT_EQ(matches[1], (fastgrep::MatchSpan{8, 3}));
    EXPECT_EQ(matches[2], (fastgrep::MatchSpan{16, 3}));
    EXPECT_TRUE(bmh.contains("xyzabc"));
    EXPECT_FALSE(bmh.contains("ab c"));
}

void test_bmh_case_insensitive() {
    fastgrep::BoyerMooreHorspool bmh("FastGrep", true);
    auto matches = bmh.find_all("FASTGREP e fastgrep e FaStGrEp");
    EXPECT_EQ(matches.size(), std::size_t{3});
    EXPECT_EQ(matches[0], (fastgrep::MatchSpan{0, 8}));
    EXPECT_EQ(matches[1], (fastgrep::MatchSpan{11, 8}));
    EXPECT_EQ(matches[2], (fastgrep::MatchSpan{22, 8}));

    fastgrep::BoyerMooreHorspool sensitive("FastGrep", false);
    EXPECT_EQ(sensitive.find_all("FASTGREP e fastgrep").size(), std::size_t{0});
}

void test_bmh_edge_cases() {
    fastgrep::BoyerMooreHorspool longer("abcdef");
    EXPECT_EQ(longer.find_all("abc").size(), std::size_t{0});
    EXPECT_FALSE(longer.contains(""));

    fastgrep::BoyerMooreHorspool empty_pat("");
    EXPECT_EQ(empty_pat.find_all("abcdef").size(), std::size_t{0});
    EXPECT_FALSE(empty_pat.contains("abcdef"));

    fastgrep::BoyerMooreHorspool edge("end");
    auto m_start = edge.find_all("end here");
    EXPECT_EQ(m_start.size(), std::size_t{1});
    EXPECT_EQ(m_start[0], (fastgrep::MatchSpan{0, 3}));

    auto m_end = edge.find_all("at the end");
    EXPECT_EQ(m_end.size(), std::size_t{1});
    EXPECT_EQ(m_end[0], (fastgrep::MatchSpan{7, 3}));

    fastgrep::BoyerMooreHorspool rep("aa");
    auto m_rep = rep.find_all("aaaaa");
    EXPECT_EQ(m_rep.size(), std::size_t{2});
    EXPECT_EQ(m_rep[0], (fastgrep::MatchSpan{0, 2}));
    EXPECT_EQ(m_rep[1], (fastgrep::MatchSpan{2, 2}));
}

void test_regex_mode() {
    fastgrep::Matcher matcher(R"(foo[0-9]+)", false, true);
    auto matches = matcher.find_all("foo12 bar foo345 FOO99");
    EXPECT_EQ(matches.size(), std::size_t{2});
    EXPECT_EQ(matches[0], (fastgrep::MatchSpan{0, 5}));
    EXPECT_EQ(matches[1], (fastgrep::MatchSpan{10, 6}));

    fastgrep::Matcher icase(R"(foo[0-9]+)", true, true);
    auto ic_matches = icase.find_all("foo12 bar FOO99");
    EXPECT_EQ(ic_matches.size(), std::size_t{2});

    // Regex invalida deve lancar excecao.
    EXPECT_THROWS(fastgrep::Matcher("[unclosed", false, true));

    // Match de comprimento zero nao deve entrar em loop infinito.
    fastgrep::Matcher zero_len("^", false, true);
    auto z = zero_len.find_all("abc");
    EXPECT_TRUE(z.size() >= 1);
}

void test_thread_pool_concurrent() {
    fastgrep::ThreadPool pool(4);
    EXPECT_EQ(pool.size(), std::size_t{4});

    std::atomic<int> sum{0};
    std::vector<std::future<int>> futures;
    for (int i = 1; i <= 100; ++i) {
        futures.push_back(pool.enqueue([&sum, i]() {
            sum.fetch_add(i, std::memory_order_relaxed);
            return i * 2;
        }));
    }

    int doubled_sum = 0;
    for (auto& f : futures) {
        doubled_sum += f.get();
    }

    EXPECT_EQ(sum.load(), 5050);
    EXPECT_EQ(doubled_sum, 10100);

    pool.shutdown();
    EXPECT_THROWS(pool.enqueue([]() { return 1; }));
}

void test_binary_detection_and_git_skip() {
    TempDir tmp;
    tmp.write_text("normal.txt", "linha com segredo\n");
    tmp.write_binary("data.bin", {'s', 'e', 'g', 'r', 'e', 'd', 'o', '\0', 0x01, 0x02});
    tmp.write_text(".git/config", "linha com segredo dentro do git\n");

    EXPECT_FALSE(fastgrep::is_binary_buffer("texto normal utf8"));
    EXPECT_TRUE(fastgrep::is_binary_buffer(std::string_view("abc\0def", 7)));
    EXPECT_TRUE(fastgrep::is_binary_file(tmp.path() / "data.bin"));
    EXPECT_FALSE(fastgrep::is_binary_file(tmp.path() / "normal.txt"));
    EXPECT_TRUE(fastgrep::should_skip_directory(tmp.path() / ".git"));
    EXPECT_FALSE(fastgrep::should_skip_directory(tmp.path() / "src"));

    fastgrep::Options opts;
    opts.pattern = "segredo";
    opts.paths = {tmp.path()};
    opts.threads = 2;

    fastgrep::Matcher matcher(opts.pattern, false, false);
    auto output = fastgrep::scan_paths(opts, matcher);

    EXPECT_EQ(output.stats.files_scanned, std::size_t{1});
    EXPECT_EQ(output.stats.files_matched, std::size_t{1});
    EXPECT_EQ(output.stats.files_skipped_binary, std::size_t{1});
    EXPECT_EQ(output.stats.total_matches, std::size_t{1});
    EXPECT_EQ(output.results.size(), std::size_t{1});
    EXPECT_TRUE(output.results[0].path.find(".git") == std::string::npos);
}

void test_extension_filter() {
    EXPECT_EQ(fastgrep::normalize_extension(".CPP"), std::string("cpp"));
    EXPECT_EQ(fastgrep::normalize_extension(" hpp "), std::string("hpp"));

    std::unordered_set<std::string> exts;
    fastgrep::add_extensions(".cpp, HPP ,.h", exts);
    EXPECT_TRUE(exts.contains("cpp"));
    EXPECT_TRUE(exts.contains("hpp"));
    EXPECT_TRUE(exts.contains("h"));

    EXPECT_TRUE(fastgrep::matches_extension("src/main.cpp", exts));
    EXPECT_TRUE(fastgrep::matches_extension("include/a.HPP", exts));
    EXPECT_FALSE(fastgrep::matches_extension("README.md", exts));
    EXPECT_FALSE(fastgrep::matches_extension("Makefile", exts));

    TempDir tmp;
    tmp.write_text("a.cpp", "alvo aqui\n");
    tmp.write_text("b.hpp", "alvo ali\n");
    tmp.write_text("c.txt", "alvo ignorado\n");

    fastgrep::Options opts;
    opts.pattern = "alvo";
    opts.paths = {tmp.path()};
    opts.extensions = exts;

    fastgrep::Matcher matcher(opts.pattern, false, false);
    auto out = fastgrep::scan_paths(opts, matcher);
    EXPECT_EQ(out.stats.files_scanned, std::size_t{2});
    EXPECT_EQ(out.stats.files_skipped_ext, std::size_t{1});
    EXPECT_EQ(out.stats.total_matches, std::size_t{2});
}

void test_context_lines_and_overlap() {
    const std::string text =
        "linha 1\n"
        "linha 2 match\n"
        "linha 3\n"
        "linha 4 match\n"
        "linha 5\n"
        "linha 6\n"
        "linha 7\n"
        "linha 8 match\n";

    fastgrep::Matcher matcher("match", false, false);
    auto res = fastgrep::scan_content("doc.txt", text, matcher, 1);

    EXPECT_EQ(res.match_count, std::size_t{3});
    EXPECT_EQ(res.matching_lines, std::size_t{3});
    // Linhas incluidas: 1,2,3,4,5 (sem duplicar linha 3) e 7,8
    EXPECT_EQ(res.lines.size(), std::size_t{7});
    EXPECT_EQ(res.lines[0].line_number, std::size_t{1});
    EXPECT_FALSE(res.lines[0].is_match);
    EXPECT_EQ(res.lines[1].line_number, std::size_t{2});
    EXPECT_TRUE(res.lines[1].is_match);
    EXPECT_EQ(res.lines[2].line_number, std::size_t{3});
    EXPECT_FALSE(res.lines[2].is_match);
    EXPECT_EQ(res.lines[3].line_number, std::size_t{4});
    EXPECT_TRUE(res.lines[3].is_match);
    EXPECT_EQ(res.lines[4].line_number, std::size_t{5});
    EXPECT_EQ(res.lines[5].line_number, std::size_t{7});
    EXPECT_EQ(res.lines[6].line_number, std::size_t{8});
}

void test_json_escape_and_formatting() {
    const std::string escaped = fastgrep::escape_json("a\"b\\c\nd\re\tf\x01");
    EXPECT_EQ(escaped, std::string("a\\\"b\\\\c\\nd\\re\\tf\\u0001"));

    fastgrep::ScanOutput output;
    fastgrep::FileResult file;
    file.path = "dir/arq\"teste\\1.cpp";
    file.match_count = 1;
    file.matching_lines = 1;
    file.lines.push_back(fastgrep::LineResult{
        3,
        "const char* s = \"needle\\path\";",
        true,
        {fastgrep::MatchSpan{17, 6}}
    });
    output.results.push_back(std::move(file));
    output.stats.files_scanned = 4;
    output.stats.files_matched = 1;
    output.stats.files_skipped_binary = 1;
    output.stats.total_matches = 1;
    output.stats.total_matching_lines = 1;
    output.stats.elapsed_ms = 2.5;

    // Formato JSON valido
    fastgrep::Options json_opts;
    json_opts.json_output = true;
    const std::string json = fastgrep::format_output(output, json_opts);
    JsonValidator validator(json);
    EXPECT_TRUE(validator.validate());
    EXPECT_TRUE(json.find("\"files_scanned\": 4") != std::string::npos);
    EXPECT_TRUE(json.find("\"total_matches\": 1") != std::string::npos);
    EXPECT_TRUE(json.find("\"elapsed_ms\": 2.500") != std::string::npos);
    EXPECT_TRUE(json.find("\033[") == std::string::npos);

    // Formato ANSI com cor
    fastgrep::Options color_opts;
    color_opts.no_color = false;
    const std::string colored = fastgrep::format_output(output, color_opts);
    EXPECT_TRUE(colored.find("\033[1;31m") != std::string::npos);
    EXPECT_TRUE(colored.find("Resumo: 4 arquivos varridos") != std::string::npos);

    // Formato sem cor
    fastgrep::Options plain_opts;
    plain_opts.no_color = true;
    const std::string plain = fastgrep::format_output(output, plain_opts);
    EXPECT_TRUE(plain.find("\033[") == std::string::npos);
    EXPECT_TRUE(plain.find("Resumo: 4 arquivos varridos") != std::string::npos);

    EXPECT_TRUE(fastgrep::should_use_color(color_opts, true));
    EXPECT_FALSE(fastgrep::should_use_color(color_opts, false));
    EXPECT_FALSE(fastgrep::should_use_color(plain_opts, true));
    EXPECT_FALSE(fastgrep::should_use_color(json_opts, true));
}

void test_recursive_multithread_scan() {
    TempDir tmp;
    for (int i = 0; i < 12; ++i) {
        const std::string dir = "sub" + std::to_string(i % 4);
        tmp.write_text(dir + "/file_" + std::to_string(i) + ".cpp",
                       "cabecalho\nencontrar token_" + std::to_string(i) + " e token_x\nrodape\n");
    }
    tmp.write_text("sub0/ignore.log", "token_x nao entra no filtro\n");
    tmp.write_binary("sub1/blob.cpp", {'t', 'o', 'k', 'e', 'n', '_', 'x', '\0', 0xFF});
    tmp.write_text(".git/objects/abc", "token_x dentro do git\n");

    fastgrep::Options opts;
    opts.pattern = "token_x";
    opts.paths = {tmp.path()};
    opts.extensions = {"cpp"};
    opts.threads = 4;
    opts.context_lines = 1;

    fastgrep::Matcher matcher(opts.pattern, false, false);
    const fastgrep::ScanOutput out = fastgrep::scan_paths(opts, matcher);

    EXPECT_EQ(out.stats.files_scanned, std::size_t{12});
    EXPECT_EQ(out.stats.files_matched, std::size_t{12});
    EXPECT_EQ(out.stats.files_skipped_binary, std::size_t{1});
    EXPECT_EQ(out.stats.files_skipped_ext, std::size_t{1});
    EXPECT_EQ(out.stats.total_matches, std::size_t{12});
    EXPECT_TRUE(out.stats.elapsed_ms >= 0.0);

    // Saida deve estar ordenada deterministicamente por caminho.
    for (std::size_t i = 1; i < out.results.size(); ++i) {
        EXPECT_TRUE(out.results[i - 1].path < out.results[i].path);
    }
}

void test_cli_parser() {
    auto parse_vec = [](std::vector<std::string> args) {
        std::vector<char*> argv;
        argv.reserve(args.size());
        for (auto& s : args) {
            argv.push_back(s.data());
        }
        return fastgrep::parse_args(static_cast<int>(argv.size()), argv.data());
    };

    auto r = parse_vec({"fastgrep", "-i", "-E", "-C", "2", "--ext", "cpp,.hpp",
                        "--ext", "h", "--json", "--no-color", "-j", "4", "pat.*", "src", "include"});
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.options.ignore_case);
    EXPECT_TRUE(r.options.use_regex);
    EXPECT_EQ(r.options.context_lines, std::size_t{2});
    EXPECT_TRUE(r.options.json_output);
    EXPECT_TRUE(r.options.no_color);
    EXPECT_EQ(r.options.threads, std::size_t{4});
    EXPECT_EQ(r.options.extensions.size(), std::size_t{3});
    EXPECT_EQ(r.options.pattern, std::string("pat.*"));
    EXPECT_EQ(r.options.paths.size(), std::size_t{2});

    auto help = parse_vec({"fastgrep", "--help"});
    EXPECT_TRUE(help.ok);
    EXPECT_TRUE(help.options.show_help);

    auto dash = parse_vec({"fastgrep", "--", "-pattern", "."});
    EXPECT_TRUE(dash.ok);
    EXPECT_EQ(dash.options.pattern, std::string("-pattern"));

    auto bad_threads = parse_vec({"fastgrep", "-j", "0", "abc"});
    EXPECT_FALSE(bad_threads.ok);

    auto bad_ctx = parse_vec({"fastgrep", "-C", "-1", "abc"});
    EXPECT_FALSE(bad_ctx.ok);

    auto missing_pat = parse_vec({"fastgrep", "-i"});
    EXPECT_FALSE(missing_pat.ok);
}

void test_cli_end_to_end() {
    const fs::path bin = "./build/fastgrep";
    EXPECT_TRUE(fs::exists(bin));

    TempDir tmp;
    tmp.write_text("alpha.cpp", "linha A\nBuscando Alpha123 aqui\nlinha C\n");
    tmp.write_text("beta.hpp", "sem match\n");
    tmp.write_text("skip.txt", "Alpha999 ignorado\n");
    tmp.write_binary("raw.cpp", {'A', 'l', 'p', 'h', 'a', '1', '\0'});
    tmp.write_text(".git/HEAD", "Alpha000\n");

    int exit_code = -1;
    const std::string cmd_json = bin.string() + " -i -E -C 1 --ext cpp,hpp --json -j 2 \"alpha[0-9]+\" \"" +
                                 tmp.path().string() + "\"";
    const std::string json_out = run_command_capture(cmd_json, exit_code);
    EXPECT_EQ(exit_code, 0);

    JsonValidator validator(json_out);
    EXPECT_TRUE(validator.validate());
    EXPECT_TRUE(json_out.find("\"files_scanned\": 2") != std::string::npos);
    EXPECT_TRUE(json_out.find("\"files_matched\": 1") != std::string::npos);
    EXPECT_TRUE(json_out.find("\"files_skipped_binary\": 1") != std::string::npos);
    EXPECT_TRUE(json_out.find("\"total_matches\": 1") != std::string::npos);
    EXPECT_TRUE(json_out.find("\"elapsed_ms\":") != std::string::npos);
    EXPECT_TRUE(json_out.find("linha A") != std::string::npos);
    EXPECT_TRUE(json_out.find("linha C") != std::string::npos);

    // Teste de --no-color em modo texto
    const std::string cmd_text = bin.string() + " --no-color -i --ext cpp \"alpha123\" \"" +
                                 tmp.path().string() + "\"";
    const std::string text_out = run_command_capture(cmd_text, exit_code);
    EXPECT_EQ(exit_code, 0);
    EXPECT_TRUE(text_out.find("\033[") == std::string::npos);
    EXPECT_TRUE(text_out.find("Resumo: ") != std::string::npos);
    EXPECT_TRUE(text_out.find("1 ocorrencias encontradas") != std::string::npos);

    // Teste de --help
    const std::string help_out = run_command_capture(bin.string() + " --help", exit_code);
    EXPECT_EQ(exit_code, 0);
    EXPECT_TRUE(help_out.find("fastgrep-cpp") != std::string::npos);
}

} // namespace

int main() {
    run_test("BMH exact and multiple matches", test_bmh_exact_and_multiple);
    run_test("BMH case-insensitive (-i)", test_bmh_case_insensitive);
    run_test("BMH edge cases (longer, empty, start/end, repetitive)", test_bmh_edge_cases);
    run_test("Regex mode (-E) with and without -i", test_regex_mode);
    run_test("ThreadPool concurrent execution and shutdown", test_thread_pool_concurrent);
    run_test("Binary file detection and .git skip", test_binary_detection_and_git_skip);
    run_test("Extension filter (--ext)", test_extension_filter);
    run_test("Context lines (-C N) and overlap deduplication", test_context_lines_and_overlap);
    run_test("JSON escaping, valid JSON output and ANSI colors", test_json_escape_and_formatting);
    run_test("Recursive multi-thread scan and stats", test_recursive_multithread_scan);
    run_test("CLI argument parser", test_cli_parser);
    run_test("CLI end-to-end integration", test_cli_end_to_end);

    std::cout << "\nResumo dos testes: " << g_passed << " passaram, " << g_failed << " falharam.\n";
    return (g_failed == 0) ? 0 : 1;
}
