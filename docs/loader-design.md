# Design e modello di sicurezza di ALL-loader

`all-loader` è un loader user-space dimostrativo per il formato statico prodotto da `all-ld`.

## Controlli preliminari

- ELF magic, classe 64 bit, little-endian e versione corrente
- `ET_EXEC` e `EM_X86_64`
- tabella program headers entro i limiti del file
- massimo 128 program headers
- almeno un `PT_LOAD` e entry point compreso in un segmento eseguibile
- nessun `PT_INTERP`, `PT_DYNAMIC` o `PT_TLS`
- `p_filesz == p_memsz`, segmenti file-backed e allineamento coerente
- rifiuto di segmenti contemporaneamente writable ed executable
- mapping non sovrascrivente tramite `MAP_FIXED_NOREPLACE`

## Mapping ed entry point

Ogni segmento `PT_LOAD` è mappato direttamente dal file con i permessi ELF. Lo stack è allocato separatamente e contiene argc, argv, envp e un auxiliary vector minimo (`AT_PAGESZ`, `AT_ENTRY`, UID/GID, `AT_RANDOM`, `AT_EXECFN`, `AT_NULL`). Il loader azzera `rbp` e salta all'indirizzo `e_entry`.

Il programma caricato prende il posto logico del loader nello stesso processo. Il percorso di terminazione previsto è una syscall Linux, non un `ret` dall'entry point.

## Limiti e sicurezza

Non sono implementati BSS, TLS, interpreter dinamici, relocation runtime, caricamento PIE, vDSO, `brk`, signal setup dedicato o setup completo di un processo libc. Il loader non è un sandbox. Il codice eseguito eredita UID, GID, capabilities, file descriptor e privilegi del processo che ha avviato ALL-loader.

Non usare il loader per eseguire file non fidati. Il formato supportato è ristretto intenzionalmente e i controlli ELF non sostituiscono un isolamento di sicurezza a livello OS.
