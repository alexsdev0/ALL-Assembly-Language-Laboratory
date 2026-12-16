# Limitazioni ALL 1.0.0

ALL 1.0.0 è una toolchain autonoma per un sottoinsieme intenzionalmente ristretto dell'Assembly x86-64. La release non implementa l'intera architettura Intel/AMD né un ambiente ELF Linux completo.

## Assembler

- Nessun operando in memoria o modo di indirizzamento
- Nessuna direttiva `.data`, `.bss`, `.section`, `.global`, macro o include
- Nessun `mov` registro-registro, confronto con immediato o bitwise con immediato
- Nessun registro `r8`–`r15`, né varianti a 8/16/32 bit
- Immediati signed a 32 bit per `mov`, `add` e `sub`

## Linker

- Accetta gli oggetti ELF64 ET_REL creati da ALL con `.text`, `.symtab`, `.strtab` e relocation RELA compatibili
- Collega `.text` di più oggetti e risolve simboli globali ed `.extern`
- Supporta `R_X86_64_PC32` e `R_X86_64_PLT32` con displacement signed a 32 bit
- Non implementa sezioni dati, common symbols, weak symbols, archive, shared objects, GOT, PLT dinamiche o linker script

## Loader

- Accetta ELF64 ET_EXEC statici x86-64 con segmenti file-backed e senza interprete dinamico
- Rifiuta `PT_INTERP`, `PT_DYNAMIC`, `PT_TLS`, BSS (`p_memsz != p_filesz`) e segmenti W+X
- Non implementa PIE, relocation runtime, TLS, vDSO, `brk`, caricamento condiviso o setup completo di un processo libc
- Esegue il programma nello stesso processo e con gli stessi privilegi del loader

Per i contratti ELF e i controlli eseguiti vedere `elf-format.md` e `loader-design.md`.
