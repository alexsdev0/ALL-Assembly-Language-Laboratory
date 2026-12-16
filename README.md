# ALL — Assembly Language Laboratory

[![Version](https://img.shields.io/badge/version-1.0.0-blue)](VERSION)
[![Platform](https://img.shields.io/badge/platform-Linux%20x86__64-informational)](#requirements)
[![Language](https://img.shields.io/badge/language-C17-00599C)](#build)
[![License](https://img.shields.io/badge/license-MIT-green)](LICENSE)

**ALL** is a native toolchain for a documented subset of x86-64 Assembly on Linux. It consists of an assembler, a static ELF linker, a user-space ELF loader, and a lightweight desktop IDE.

The project is intentionally scoped. It is not a general-purpose x86-64 assembler, a drop-in replacement for NASM or GAS, or a full Linux ELF toolchain.

## Components

| Component | Binary | Purpose |
|---|---|---|
| Assembler | `all-tool` | Translates `.asm` source files into ELF64 relocatable objects (`ET_REL`). |
| Linker | `all-ld` | Links ALL object files, resolves symbols and supported relocations, and emits a static ELF64 executable (`ET_EXEC`). |
| Loader | `all-loader` | Maps supported ELF load segments in user space, builds an initial stack, and transfers control to the executable entry point. |
| IDE | `all-studio` | Tkinter desktop interface for editing, assembling, linking, and running programs. |

All native toolchain components are written in C17. ALL Studio is written in Python 3 and Tkinter.

## Features

- ELF64 little-endian output for the Linux x86-64 System V environment.
- Relocatable object generation with symbol and RELA relocation tables.
- Static linking of multiple ALL object files.
- Global labels and external symbol declarations through `.extern`.
- PC-relative `call`, `jmp`, `je`, and `jne` relocations.
- A user-space loader for the static executable format emitted by `all-ld`.
- Command-line tools and a desktop workflow through ALL Studio.
- CMake build, CTest integration tests, and a GitHub Actions workflow.

## Requirements

- Linux on x86-64.
- GCC or Clang with C17 support.
- CMake 3.20 or newer.
- A POSIX-compatible shell for the integration test script.
- Python 3 and Tkinter for ALL Studio (optional for CLI-only use).
- A Linux kernel that supports `mmap()` with `MAP_FIXED_NOREPLACE` for `all-loader`.

On Fedora:

```sh
sudo dnf install gcc cmake make python3 python3-tkinter
```

GNU `as` and `ld` are not used by the ALL assembly/link/load pipeline. `readelf`, `objdump`, and `file` are optional utilities for inspecting generated artifacts.

## Build

Configure and build from the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Run the integration tests:

```sh
ctest --test-dir build --output-on-failure
```

The Makefile provides equivalent convenience targets:

```sh
make build
make test
```

## Quick start

Assemble, link, and load the included example:

```sh
./build/all-tool examples/hello.asm hello.o
./build/all-ld -e start -o hello hello.o
./build/all-loader ./hello
printf 'exit status: %s\n' "$?"
```

The executable entry symbol defaults to `start`, so `-e start` is optional.

### Linking multiple modules

`main.asm` can reference a symbol defined in another object file:

```asm
; examples/multi_module/main.asm
.extern increment

start:
    mov rdi, 41
    call increment
    mov rax, 60
    syscall
```

```asm
; examples/multi_module/helper.asm
increment:
    add rdi, 1
    ret
```

Assemble each source file, then pass both objects to the linker:

```sh
./build/all-tool examples/multi_module/main.asm main.o
./build/all-tool examples/multi_module/helper.asm helper.o
./build/all-ld -e start -o multi_module main.o helper.o
./build/all-loader ./multi_module
printf 'exit status: %s\n' "$?"
```

The example exits with status `42`.

## Command-line reference

### `all-tool` — assembler

```text
all-tool <input.asm> [output.o]
all-tool --help
all-tool --version
```

If no output path is supplied, the assembler writes `output.o` in the current directory.

### `all-ld` — static linker

```text
all-ld [-e symbol] [-o output] object.o [object2.o ...]
all-ld --help
all-ld --version
```

| Option | Description | Default |
|---|---|---|
| `-e`, `--entry SYMBOL` | Entry-point symbol | `start` |
| `-o FILE` | Output executable | `a.out` |
| `-h`, `--help` | Show help | — |
| `--version` | Print version | — |

### `all-loader` — user-space loader

```text
all-loader executable [program arguments ...]
all-loader --help
all-loader --version
```

The loader runs the executable in the loader process. It does not create a separate process or provide a sandbox.

## Assembly language

ALL implements the following instruction subset. Register names and labels are case-sensitive.

### Registers

The supported 64-bit general-purpose registers are:

```text
rax  rbx  rcx  rdx  rsp  rbp  rsi  rdi
```

### Instructions

| Instruction | Operands | Supported form |
|---|---|---|
| `mov` | `reg, immediate` | Signed 32-bit immediate, sign-extended to 64 bits. |
| `cmp` | `reg, reg` | 64-bit register comparison. |
| `add`, `sub` | `reg, reg` or `reg, immediate` | 64-bit operation; immediate is signed 32-bit. |
| `inc`, `dec` | `reg` | 64-bit register operation. |
| `and`, `or`, `xor` | `reg, reg` | 64-bit register operation. |
| `not` | `reg` | 64-bit bitwise complement. |
| `call`, `jmp` | `label` | Direct PC-relative branch. |
| `je`, `jne` | `label` | Conditional PC-relative branch. |
| `syscall`, `ret`, `nop` | none | No operands. |

### Source syntax

- One instruction or directive per line.
- Separate operands with commas.
- Define labels with a trailing colon, for example `start:`.
- Use `;` for comments. Text after the semicolon is ignored until the end of the line.
- Integer literals support the formats accepted by `strtoll()` with base `0`, including decimal, `0x` hexadecimal, and leading-zero octal notation.
- Identifiers may contain ASCII letters, digits, and underscores; the maximum identifier length is 63 characters.
- `.extern symbol` declares one symbol defined in another object file. Use one declaration per directive.
- Every label defined in an object is exported as a global symbol.

Example program:

```asm
; Exit with status 0 using the Linux x86-64 syscall ABI
start:
    mov rax, 60
    mov rdi, 0
    syscall
```

Linux x86-64 system calls use `rax` for the syscall number and `rdi` for the first argument. The examples use syscall `60` (`exit`) to terminate.

## ELF and linking model

### Assembler output

`all-tool` emits ELF64, little-endian, `ET_REL`, `EM_X86_64` objects containing:

| Section | Purpose |
|---|---|
| `.text` | Encoded machine instructions. |
| `.rela.text` | Relocation entries with explicit addends. |
| `.symtab` | Defined and external symbols. |
| `.strtab` | Symbol names. |
| `.shstrtab` | Section names. |

Defined labels are global symbols in `.text`. External declarations become undefined global symbols (`SHN_UNDEF`).

### Linker behavior

`all-ld` accepts ALL object files, concatenates their `.text` sections, resolves global and external symbols, rejects duplicate or unresolved definitions, and applies the supported relocations:

| Relocation | Instructions | Formula |
|---|---|---|
| `R_X86_64_PC32` | `jmp`, `je`, `jne` | `S + A - P` |
| `R_X86_64_PLT32` | `call` | `S + A - P` |

The relocation result must fit in a signed 32-bit displacement. `PLT32` calls are resolved directly at static link time; no dynamic PLT or GOT is generated.

The linker emits a static ELF64 `ET_EXEC` image with a read/execute `PT_LOAD` segment. The text image is placed at virtual address `0x401000`. Symbol and string tables are retained for inspection.

### Loader behavior

`all-loader` validates the executable headers and program headers, maps supported `PT_LOAD` segments at their requested virtual addresses using `MAP_FIXED_NOREPLACE`, creates an initial stack containing `argc`, `argv`, `envp`, and a minimal auxiliary vector, then jumps to the ELF entry point.

The loader does not invoke `execve()` for the target executable. The kernel starts `all-loader`; ALL then performs the target image mapping in user space.

## ALL Studio

ALL Studio is a lightweight desktop frontend built with Python 3 and Tkinter. It invokes the same `all-tool`, `all-ld`, and `all-loader` executables used by the command line.

Launch it from the project directory after building:

```sh
./all-studio
```

The IDE provides:

- A source editor with Assembly syntax highlighting and line numbers.
- Project and example-file navigation.
- Open, create, and save source files.
- Build, assemble, link, and run actions.
- An output panel for command output and diagnostics.

Useful shortcuts:

| Shortcut | Action |
|---|---|
| `Ctrl+N` | New source file. |
| `Ctrl+O` | Open source file. |
| `Ctrl+S` | Save source file. |
| `Ctrl+/` | Toggle comments for selected lines. |
| `F7` | Assemble the current source file. |
| `F5` | Run the last linked executable. |

See [`docs/gui.md`](docs/gui.md) for the full GUI workflow.

## Installation

Install to the default prefix (normally `/usr/local`):

```sh
sudo cmake --install build
```

To install under a user-owned prefix instead:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build --parallel
cmake --install build
```

The installation includes the CLI binaries, the `all-studio` launcher, GUI resources, headers, and project documentation. Add the chosen prefix's `bin` directory to `PATH` when needed.

## Tests and continuous integration

The CTest integration suite exercises:

- Basic programs, register handling, control flow, arithmetic, and bitwise instructions.
- Local branch relocations.
- Linking multiple object files with `.extern` symbols.
- Rejection of unresolved and duplicate global symbols.
- Rejection of duplicate labels and invalid ELF input.

GitHub Actions runs the CMake configure, build, and CTest steps on Linux x86-64 for pushes and pull requests. See [`.github/workflows/ci.yml`](.github/workflows/ci.yml).

## Project layout

```text
include/all/       C headers
src/               Assembler, linker, and loader implementation
gui/               ALL Studio implementation
assets/            Application icon
share/             Desktop application entry
examples/          Assembly examples
tests/             Integration tests and test programs
docs/              Architecture, ELF, loader, GUI, and limitation notes
.github/workflows/ Continuous integration workflow
```

## Scope and limitations

ALL 1.0.0 supports only the instruction and ELF subset described above. In particular:

- No memory operands, addressing modes, stack operands, or static data access.
- No `.data`, `.bss`, `.section`, `.global`, macro, or include directives.
- No register-to-register `mov`, immediate `cmp`, or immediate bitwise operations.
- No `r8`–`r15` or 8-, 16-, and 32-bit register forms.
- The linker handles ALL-generated `.text` sections and the listed relocation types only. It does not support arbitrary ELF objects, archives, shared libraries, linker scripts, GOT, or dynamic PLT.
- The loader accepts static x86-64 ELF64 `ET_EXEC` files with file-backed `PT_LOAD` segments. It rejects `PT_INTERP`, `PT_DYNAMIC`, `PT_TLS`, BSS (`p_memsz != p_filesz`), and writable/executable segments.
- No PIE, runtime relocations, TLS, vDSO setup, `brk`, shared-object loading, or complete libc process environment.
- Programs must follow the expected ABI and must not return from the entry point. Use a Linux system call such as `exit` to terminate.

See [`docs/limitations.md`](docs/limitations.md), [`docs/elf-format.md`](docs/elf-format.md), and [`docs/loader-design.md`](docs/loader-design.md) for implementation details.

## Security

**`all-loader` is not a sandbox.** A loaded program runs in the same process and with the privileges and file descriptors of the invoking process. Run only trusted binaries. The ELF validation performed by ALL is not a security boundary, and the project has not undergone an independent security audit. See [`SECURITY.md`](SECURITY.md).

## Contributing

Bug reports, focused improvements, and documentation contributions are welcome. Read [`CONTRIBUTING.md`](CONTRIBUTING.md) before submitting changes. Please include a minimal reproducer and build/compiler information when reporting a defect.

## License

ALL is distributed under the MIT License. See [`LICENSE`](LICENSE).
