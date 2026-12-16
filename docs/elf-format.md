# Formati ELF emessi e accettati

## Oggetto (`all-tool`)

L'assembler emette ELF64 little-endian, `ET_REL`, `EM_X86_64` con queste sezioni:

| Sezione | Tipo | Contenuto |
|---|---|---|
| `.text` | `SHT_PROGBITS` | Codice macchina x86-64 |
| `.rela.text` | `SHT_RELA` | Relocation con addend esplicito |
| `.symtab` | `SHT_SYMTAB` | Simboli globali definiti e dichiarati esterni |
| `.strtab` | `SHT_STRTAB` | Nomi dei simboli |
| `.shstrtab` | `SHT_STRTAB` | Nomi delle sezioni |

Simboli definiti hanno `st_shndx` riferito a `.text`; i simboli dichiarati con `.extern` hanno `SHN_UNDEF`.

## Eseguibile (`all-ld`)

Il linker emette ELF64 `ET_EXEC` little-endian con un program header `PT_LOAD` per il codice, flag `PF_R | PF_X`, offset file `0x1000` e indirizzo virtuale `0x401000`. Il file conserva `.text`, `.symtab`, `.strtab` e `.shstrtab` per consentire ispezione e disassemblaggio.

Non vengono generati `PT_INTERP`, `PT_DYNAMIC`, GOT o PLT dinamiche. `R_X86_64_PLT32` è risolta staticamente come relocation PC-relative diretta.

## Relocation supportate

| Tipo | Formula | Uso |
|---|---|---|
| `R_X86_64_PC32` | `S + A - P` | `jmp`, `je`, `jne` |
| `R_X86_64_PLT32` | `S + A - P` | `call` statico |

Le destinazioni devono rientrare in un displacement signed a 32 bit. Le relocation verso simboli non definiti sono errori fatali del linker.
