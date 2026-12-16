# Architettura di ALL 1.0.0

ALL è suddiviso in tre programmi indipendenti, collegati da file ELF standard.

## 1. Assembler (`all-tool`)

1. `main.c` carica il sorgente e coordina la pipeline.
2. `lexer.c` riconosce identificatori, registri, numeri, direttive `.extern`, virgole, due punti e newline.
3. `parser.c` costruisce il programma, registra label e simboli esterni e calcola gli offset delle istruzioni.
4. `encoder.c` genera byte x86-64 e relocation.
5. `elf_writer.c` scrive un ELF64 `ET_REL` con `.text`, `.rela.text`, `.symtab`, `.strtab` e `.shstrtab`.

Le label definite sono simboli globali in `.text`; `.extern name` crea un simbolo globale `SHN_UNDEF`. Le istruzioni `call`, `jmp`, `je` e `jne` producono relocation `R_X86_64_PLT32` o `R_X86_64_PC32` con addend `-4`.

## 2. Linker (`all-ld`)

Il linker legge e valida gli oggetti ELF64 `ET_REL` generati da ALL, concatena le sezioni `.text` rispettando il loro allineamento, crea la tabella dei simboli globali, rifiuta definizioni duplicate e risolve i simboli `SHN_UNDEF`.

Per `R_X86_64_PC32` e `R_X86_64_PLT32` applica:

```text
R = S + A - P
```

Dove `S` è l'offset del simbolo nel testo collegato, `A` è l'addend ELF e `P` è l'offset del campo di relocation. Il risultato deve essere rappresentabile in signed 32 bit.

Il linker produce un ELF64 `ET_EXEC` statico con un segmento `PT_LOAD` read/execute, `.text` a `0x401000`, entry point configurabile (predefinito `start`) e sezioni di simboli per l'ispezione.

## 3. Loader (`all-loader`)

Il loader valida header e program headers ELF, rifiuta ELF dinamici e segmenti non supportati, mappa ogni segmento `PT_LOAD` all'indirizzo virtuale richiesto con `mmap(MAP_FIXED_NOREPLACE)`, crea uno stack user-space con `argc`, `argv`, `envp` e un insieme essenziale di auxiliary vector entries, quindi trasferisce il controllo all'entry point.

Il loader non invoca `execve` e non delega la mappatura del programma al kernel. Il kernel ha comunque avviato il processo del loader stesso; la mappatura del programma ALL viene effettuata dal loader in user space.

## ABI e syscall

Gli esempi usano Linux x86-64. La syscall `exit` ha numero 60 in `rax` e codice di uscita in `rdi`. Il loader fornisce uno stack iniziale con layout argc/argv/envp/auxv di base. Non fornisce TLS, dynamic linker, vDSO personalizzato o un ambiente libc completo.
