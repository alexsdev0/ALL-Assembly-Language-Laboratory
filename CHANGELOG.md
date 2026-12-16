# Changelog

## 1.0.0 — 2026-12-15

- Prima release della toolchain autonoma ALL per il sottoinsieme Assembly documentato
- Assembler ELF64 `ET_REL` con simboli globali, simboli esterni e relocation RELA
- Linker statico proprietario con concatenazione di `.text`, risoluzione simboli e output `ET_EXEC`
- Loader user-space con controlli ELF, mapping `PT_LOAD`, stack iniziale e trasferimento all'entry point
- Test d'integrazione per istruzioni, relocation, collegamento multi-oggetto e casi di errore
- Documentazione di architettura, formato ELF, limiti e modello di sicurezza
- ALL Studio: interfaccia desktop Tkinter con editor, syntax highlighting, esplorazione progetto e pipeline assembler/linker/loader
- Launcher desktop Linux, icona SVG e task VS Code per avviare l'interfaccia
