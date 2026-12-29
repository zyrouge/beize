# AGENTS.md

Guidance for contributors and coding agents working on Beize v1.

## Overview

Beize v1 is a C11/CMake rewrite of the Beize script language. CMake defines:

- `beize` — library target (static by default, shared when `BEIZE_BUILD_SHARED=ON`).
- `beize_cli` — CLI executable target.
- `BEIZE_BUILD_SHARED` — optional CMake option, defaults to `OFF`.

## Repository Layout

- `CMakeLists.txt` — project and target configuration.
- `include/common/` — shared public headers (`types.h`, `chunk.h`, `darray.h`, `constant.h`, `op_code.h`, `program.h`).
- `include/compiler/` — compiler-side public headers (`disassembler.h`).
- `src/common/` — shared implementation (`chunk.c`, `darray.c`, `constant.c`, `op_code.c`).
- `src/compiler/` — compiler-side implementation (`disassembler.c`).
- `src/cli/` — CLI entry point (`main.c`).
- `.vscode/settings.json` — editor formatter settings.

## Development Commands

Root `package.json` provides Node scripts wrapping CMake. `cmake` must be available on `PATH`:

- `npm run configure` — configure into `build/` with `-DBEIZE_BUILD_SHARED=OFF`.
- `npm run build` — build the configured targets.
- `npm run build:shared` — configure with `-DBEIZE_BUILD_SHARED=ON` and build in `build/`.
- `npm run rebuild` — clean, configure (shared `OFF`), then build.
- `npm run clean` — remove `build/`.
- `npm run start` — run `./build/beize_cli`, forwarding extra arguments after `--`. Requires a POSIX shell and a single-configuration CMake generator with the executable at `build/beize_cli`; multi-configuration generators (executables under `build/<Config>/`) and native Windows shells/`.exe` builds are unsupported, so run the built executable directly in those cases.

## Compatibility Limits and CLI Failure Behavior

- Numeric literal tokens are limited to `BEIZE_MAX_NUMBER_LITERAL_LENGTH` (512) raw characters, including any `0x` prefix, decimal point, exponent and sign, and leading zeros. Longer literals fail with `number literal too long`.
- CLI output failures: closed pipes retain the default SIGPIPE termination and print no diagnostic. Deferred stdout write failures such as `/dev/full` exit with status 1 and print exactly `error: failed to write output` to stderr.

## C11 and Warnings

- C11 is required (`CMAKE_C_STANDARD 11`, `CMAKE_C_STANDARD_REQUIRED ON`).
- Compiler extensions are disabled (`CMAKE_C_EXTENSIONS OFF`).
- The library target compiles with `-Wall -Wextra -Wpedantic`.

## Formatting

- `.vscode/settings.json` uses the `clang-format` fallback style
  `{ BasedOnStyle: Google, IndentWidth: 4, TabWidth: 4, UseTab: Never, ColumnLimit: 0 }`.
- `editor.formatOnSave` is enabled; C files use the `ms-vscode.cpptools` formatter and CMake files use `ms-vscode.cmake-tools`.
- Hand-authored JSON and JavaScript files use 4-space indentation and no tabs.

## Naming Conventions

- These conventions apply to new code.
- Functions and types use the `beize_` prefix (for example `beize_chunk`, `beize_chunk_init`). Existing exceptions are `darrary_grow_impl` and `darrary_reallocate_impl`.
- Constants, macros, and enum values use the `BEIZE_` prefix (for example `BEIZE_OP_RETURN`, `BEIZE_BUILD_SHARED`). Existing exceptions are the `DARRAY_GROW_CAPACITY`, `DARRAY_GROW`, and `DARRAY_FREE` macros in `include/common/darray.h`.

## Commits and Branches

- Use Conventional Commits, for example `chore:`, `feat:`, `fix:`, `refactor:`, `docs:`, `test:`.
- `v1` is the C rewrite branch; `main` is the legacy Dart implementation.
- Never push to or commit directly on `main` or `v1` without explicit owner approval; work on feature or chore branches.

## Known Baseline Issues (at 8f7074a)

These issues are pre-existing and were verified against commit `8f7074a`. Do not fix them as part of unrelated setup tasks.

- Headers under `include/` use include guards without defining the guard macro (for example `#ifndef BEIZE_CHUNK` ... `#endif` with no `#define`), so the guards are ineffective.
- `target_include_directories` only adds `include/`, so top-level includes such as `"chunk.h"`, `"darray.h"`, `"constant.h"`, `"disassembler.h"`, and `"op_code.h"` from `src/` and `include/compiler/` are unresolved because no include directory matches. Sibling includes of `"types.h"` under `include/common/` resolve relative to the including header's directory.
- `include/common/darray.h` declares `darrary_grow_impl` (typo `darrary`), while `DARRAY_GROW` calls `darrary_reallocate_impl` (undefined) and `DARRAY_FREE` calls `reallocate` (undefined).
- `src/common/chunk.c` defines `int beize_chunk_append` while `include/common/chunk.h` declares `void beize_chunk_append`; it also assigns the result of `DARRAY_GROW(int, ...)` to a `uint8_t*`.
- `src/common/constant.c` references undefined `beize_constant_init`, uses `return -1` in a `void` function, passes type `uint8_t` to `DARRAY_GROW` for `beize_constant*`, has unused parameter `line`, and has a mismatched `DARRAY_FREE` type.
- `src/common/darray.c` has unused parameter `old_size`.
- `src/common/op_code.c` is an empty translation unit, which triggers a `-Wpedantic` warning (not necessarily a fatal error unless warnings are treated as errors).
- `src/compiler/disassembler.c` calls `beize_disassemble_instruction_write` before its static definition, passes wrong arguments to `vfprintf` (should be `fprintf` or a `va_list` variant), and narrows `chunk->lines[offset]` from `int` to `uint8_t`.
- `src/cli/main.c` has unused parameters `argc` and `argv`.
- `cmake` and `clang-format` are not installed in the agent environment; `npm` and `node` are available.

## Verification and Approval

- Do not make C or CMake changes when the task is limited to Node/repository setup; do not fix the baseline errors above in such tasks.
- Never push to `v1` or `main` without explicit approval.
- In this environment `cmake` and `clang-format` are unavailable. `npm install --package-lock-only` and `npm run` cover manifest and script checks, and GCC syntax checks (for example `gcc -std=c11 -Wall -Wextra -Wpedantic -fsyntax-only <file.c>`) are available for C sources; baseline include errors still reproduce on unmodified sources.
