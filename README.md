# fastgrep-cpp

![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat&logo=cplusplus&logoColor=white)
![Zero Dependencies](https://img.shields.io/badge/dependencies-zero%20(STL%20%2B%20pthread)-success?style=flat)
![Build](https://img.shields.io/badge/build-Makefile%20(g%2B%2B)-blue?style=flat)
![License](https://img.shields.io/badge/license-MIT-green?style=flat)

**fastgrep-cpp** é uma ferramenta de linha de comando para busca textual recursiva e multi-thread escrita em **Modern C++20**, sem dependências externas (apenas STL + `pthread`). Combina o algoritmo **Boyer-Moore-Horspool** para buscas literais de alto desempenho com suporte a expressões regulares via `std::regex`, filtro por extensão, extração de linhas de contexto, detecção automática de arquivos binários e saída colorida ANSI ou JSON estruturado.

---

## Arquitetura

```mermaid
flowchart TD
    A["CLI (src/main.cpp)"] --> B["Parser de Opções (options.cpp)"]
    B --> C["Motor de Busca (matcher.cpp)"]
    C --> C1["Boyer-Moore-Horspool (literal / -i)"]
    C --> C2["std::regex (modo -E / -i)"]
    B --> D["Scanner Recursivo (scanner.cpp)"]
    D --> D1["Filtro .git e --ext"]
    D1 --> D2["Fila de Arquivos (ordenada)"]
    D2 --> E["ThreadPool (thread_pool.hpp)"]
    E --> F["Detecção de Binário (bytes nulos)"]
    F --> G["Varredura e Contexto (-C N)"]
    C --> G
    G --> H["Agregação de Resultados e Estatísticas"]
    H --> I["Formatter (formatter.cpp)"]
    I --> I1["Saída ANSI Colorida / Texto (--no-color)"]
    I --> I2["Saída JSON Estruturada (--json)"]
```

---

## Funcionalidades

- **Busca literal veloz (Boyer-Moore-Horspool):** tabela de deslocamento de 256 bytes pré-computada com suporte a modo *case-insensitive* (`-i`).
- **Suporte a expressões regulares (`-E`):** baseado em `std::regex` (ECMAScript), combinável com `-i` e validação segura contra expressões inválidas.
- **Execução multi-thread (`-j N`):** `ThreadPool` próprio baseado em `std::thread`, `std::mutex`, `std::condition_variable` e `std::future`, com *shutdown* gracioso e ordenação determinística dos resultados.
- **Navegação inteligente:** busca recursiva via `std::filesystem`, ignorando automaticamente diretórios `.git` e pulando arquivos binários detectados por presença de bytes nulos (`\0`).
- **Filtro por extensão (`--ext`):** aceita extensões com ou sem ponto inicial, listas separadas por vírgula (`--ext cpp,hpp`) ou múltiplas ocorrências da flag.
- **Linhas de contexto (`-C N`):** exibe `N` linhas antes e depois de cada ocorrência, deduplicando janelas sobrepostas e inserindo separador `--` entre blocos não contíguos.
- **Formatação flexível:** saída colorida ANSI com detecção automática de TTY (`--no-color` para desativar) ou JSON válido (`--json`) com escape completo conforme RFC 8259.
- **Estatísticas detalhadas:** arquivos varridos, ocorrências encontradas, arquivos binários ignorados e tempo total de execução em milissegundos.

---

## Opções da CLI

| Flag | Descrição |
| :--- | :--- |
| `-i`, `--ignore-case` | Ignora diferença entre maiúsculas e minúsculas |
| `-E`, `--regex` | Interpreta o padrão como expressão regular (`std::regex`) |
| `-C N`, `--context N` | Exibe `N` linhas de contexto antes e depois de cada match |
| `--ext EXT` | Filtra arquivos por extensão (ex.: `--ext cpp,hpp` ou múltiplos `--ext`) |
| `--json` | Emite saída em JSON estruturado com resultados e estatísticas |
| `--no-color` | Desativa cores ANSI na saída textual |
| `-j N`, `--threads N` | Define o número de threads trabalhadoras (`>= 1`) |
| `-h`, `--help` | Exibe a mensagem de ajuda e encerra |
| `--` | Encerra o parsing de flags (permite padrões iniciando com `-`) |

**Códigos de saída:** `0` para execução concluída com sucesso; `2` para erro de argumento ou expressão regular inválida.

---

## Exemplos de Uso

```bash
# Busca literal simples no diretório atual
./build/fastgrep "ThreadPool"

# Busca case-insensitive com 2 linhas de contexto filtrando C++
./build/fastgrep -i -C 2 --ext cpp,hpp "boyer" src include

# Busca por regex com saída JSON e 4 threads
./build/fastgrep -E --json -j 4 "std::[a-z_]+" .

# Busca sem cores ANSI em um diretório específico
./build/fastgrep --no-color "escape_json" src
```

---

## Compilação, Execução e Testes

### Pré-requisitos
- Compilador com suporte a **C++20** (`g++ >= 11`)
- `make` e biblioteca padrão POSIX threads (`-pthread`)

### Comandos

```bash
# Compilar o projeto (gera build/fastgrep)
make

# Compilar e executar toda a suíte de testes unitários e de integração
make test

# Limpar arquivos compilados, objetos e diretório build/
make clean
```

---

## Estrutura de Pastas

```text
fastgrep-cpp/
├── include/
│   ├── formatter.hpp      # Formatação ANSI/texto, escape e geração de JSON
│   ├── matcher.hpp        # Boyer-Moore-Horspool e wrapper unificado com std::regex
│   ├── options.hpp        # Struct de opções e parsing da CLI
│   ├── scanner.hpp        # Busca recursiva multi-thread, filtro .git/ext/binário e contexto
│   └── thread_pool.hpp    # Pool de threads genérico com futures e shutdown gracioso
├── src/
│   ├── formatter.cpp
│   ├── main.cpp
│   ├── matcher.cpp
│   ├── options.cpp
│   └── scanner.cpp
├── tests/
│   └── test_fastgrep.cpp  # Suíte completa de testes unitários e end-to-end
├── Makefile
├── .gitignore
├── LICENSE
└── README.md
```

---

## Licença

Este projeto está licenciado sob a licença **MIT** — veja o arquivo [LICENSE](LICENSE) para mais detalhes.
