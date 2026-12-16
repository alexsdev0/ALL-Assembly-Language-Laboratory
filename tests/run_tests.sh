#!/bin/sh
set -eu

if [ "$#" -ne 4 ]; then
    echo "uso: $0 all-tool all-ld all-loader directory-test" >&2
    exit 2
fi
TOOL=$1
LD=$2
LOADER=$3
TESTS=$4
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

run_test() {
    name=$1
    expected=$2
    "$TOOL" "$TESTS/$name.asm" "$TMP/$name.o" >/dev/null
    "$LD" -e start -o "$TMP/$name" "$TMP/$name.o" >/dev/null
    set +e
    "$LOADER" "$TMP/$name"
    actual=$?
    set -e
    if [ "$actual" -ne "$expected" ]; then
        echo "[FAIL] $name: atteso $expected, ottenuto $actual" >&2
        exit 1
    fi
    echo "[PASS] $name"
}

run_test hello 0
run_test call_jmp 0
run_test conditional 0
run_test arithmetic 0
run_test bitwise 0
run_test registers 0

"$TOOL" "$TESTS/external_main.asm" "$TMP/external_main.o" >/dev/null
"$TOOL" "$TESTS/external_helper.asm" "$TMP/external_helper.o" >/dev/null
"$LD" -e start -o "$TMP/external" "$TMP/external_main.o" "$TMP/external_helper.o" >/dev/null
set +e
"$LOADER" "$TMP/external"
actual=$?
set -e
if [ "$actual" -ne 42 ]; then
    echo "[FAIL] external-link: atteso 42, ottenuto $actual" >&2
    exit 1
fi
echo "[PASS] external-link"

cat > "$TMP/unresolved.asm" <<'ASM'
.extern missing_symbol
start:
    call missing_symbol
    mov rax, 60
    mov rdi, 0
    syscall
ASM
"$TOOL" "$TMP/unresolved.asm" "$TMP/unresolved.o" >/dev/null
if "$LD" -e start -o "$TMP/unresolved" "$TMP/unresolved.o" >/dev/null 2>&1; then
    echo "[FAIL] unresolved-symbol: il linker ha accettato un simbolo irrisolto" >&2
    exit 1
fi
echo "[PASS] unresolved-symbol"


"$TOOL" "$TESTS/external_duplicate.asm" "$TMP/external_duplicate.o" >/dev/null
if "$LD" -e start -o "$TMP/duplicate" \
    "$TMP/external_main.o" "$TMP/external_helper.o" "$TMP/external_duplicate.o" >/dev/null 2>&1; then
    echo "[FAIL] duplicate-symbol: il linker ha accettato una definizione duplicata" >&2
    exit 1
fi
echo "[PASS] duplicate-symbol"

printf 'not an ELF file\n' > "$TMP/not-elf"
set +e
"$LOADER" "$TMP/not-elf" >/dev/null 2>&1
actual=$?
set -e
if [ "$actual" -ne 126 ]; then
    echo "[FAIL] loader-invalid-input: atteso 126, ottenuto $actual" >&2
    exit 1
fi
echo "[PASS] loader-invalid-input"

cat > "$TMP/duplicate-label.asm" <<'ASM'
start:
    nop
start:
    mov rax, 60
    mov rdi, 0
    syscall
ASM
if "$TOOL" "$TMP/duplicate-label.asm" "$TMP/duplicate-label.o" >/dev/null 2>&1; then
    echo "[FAIL] duplicate-label: l'assembler ha accettato una label duplicata" >&2
    exit 1
fi
echo "[PASS] duplicate-label"

echo "Tutti i test ALL sono superati"
