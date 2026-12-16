#define _POSIX_C_SOURCE 200809L
#include <elf.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define ALL_BASE_ADDRESS UINT64_C(0x400000)
#define ALL_TEXT_ADDRESS UINT64_C(0x401000)
#define ALL_PAGE_SIZE UINT64_C(4096)
#define ALL_MAX_TEXT_SIZE (UINT64_C(512) * 1024 * 1024)

typedef struct
{
    const char *path;
    unsigned char *file_data;
    size_t file_size;
    Elf64_Ehdr header;
    Elf64_Shdr *sections;
    size_t section_count;
    size_t text_index;
    size_t symtab_index;
    size_t strtab_index;
    size_t rela_index;
    Elf64_Shdr text;
    Elf64_Shdr symtab;
    Elf64_Shdr strtab;
    Elf64_Shdr rela;
    size_t text_base;
} InputObject;

typedef struct
{
    char *name;
    uint64_t text_offset;
} GlobalSymbol;

typedef struct
{
    unsigned char *data;
    size_t size;
    size_t capacity;
} ByteBuffer;

static int range_valid(uint64_t offset, uint64_t length, size_t total)
{
    return offset <= total && length <= (uint64_t)total - offset;
}

static int is_power_of_two(uint64_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

static uint64_t align_up_u64(uint64_t value, uint64_t alignment)
{
    return (value + alignment - 1) & ~(alignment - 1);
}

static int read_whole_file(const char *path, unsigned char **data, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL)
    {
        fprintf(stderr, "all-ld: impossibile aprire '%s': %s\n", path, strerror(errno));
        return 0;
    }

    if (fseek(file, 0, SEEK_END) != 0)
    {
        fprintf(stderr, "all-ld: impossibile dimensionare '%s'\n", path);
        fclose(file);
        return 0;
    }

    long length = ftell(file);
    if (length < 0 || (uintmax_t)length > SIZE_MAX)
    {
        fprintf(stderr, "all-ld: dimensione non valida per '%s'\n", path);
        fclose(file);
        return 0;
    }

    if (fseek(file, 0, SEEK_SET) != 0)
    {
        fclose(file);
        return 0;
    }

    unsigned char *buffer = malloc((size_t)length == 0 ? 1 : (size_t)length);
    if (buffer == NULL)
    {
        fprintf(stderr, "all-ld: memoria insufficiente\n");
        fclose(file);
        return 0;
    }

    if (fread(buffer, 1, (size_t)length, file) != (size_t)length)
    {
        fprintf(stderr, "all-ld: lettura incompleta di '%s'\n", path);
        free(buffer);
        fclose(file);
        return 0;
    }

    fclose(file);
    *data = buffer;
    *size = (size_t)length;
    return 1;
}

static const char *checked_string(const char *table, size_t table_size, uint32_t offset)
{
    if (offset >= table_size)
        return NULL;
    if (memchr(table + offset, '\0', table_size - offset) == NULL)
        return NULL;
    return table + offset;
}

static int load_object(InputObject *object, const char *path)
{
    memset(object, 0, sizeof(*object));
    object->path = path;

    if (!read_whole_file(path, &object->file_data, &object->file_size))
        return 0;

    if (object->file_size < sizeof(Elf64_Ehdr))
    {
        fprintf(stderr, "all-ld: '%s' non è un ELF64 valido\n", path);
        return 0;
    }

    memcpy(&object->header, object->file_data, sizeof(Elf64_Ehdr));
    const Elf64_Ehdr *header = &object->header;

    if (memcmp(header->e_ident, ELFMAG, SELFMAG) != 0 ||
        header->e_ident[EI_CLASS] != ELFCLASS64 ||
        header->e_ident[EI_DATA] != ELFDATA2LSB ||
        header->e_ident[EI_VERSION] != EV_CURRENT ||
        header->e_type != ET_REL ||
        header->e_machine != EM_X86_64 ||
        header->e_version != EV_CURRENT ||
        header->e_ehsize != sizeof(Elf64_Ehdr) ||
        header->e_shentsize != sizeof(Elf64_Shdr) ||
        header->e_shnum == 0 ||
        header->e_shstrndx >= header->e_shnum)
    {
        fprintf(stderr, "all-ld: formato non supportato in '%s' (atteso ELF64 ET_REL x86-64 little-endian)\n", path);
        return 0;
    }

    uint64_t section_bytes = (uint64_t)header->e_shnum * sizeof(Elf64_Shdr);
    if (!range_valid(header->e_shoff, section_bytes, object->file_size))
    {
        fprintf(stderr, "all-ld: tabella sezioni fuori dai limiti in '%s'\n", path);
        return 0;
    }

    object->section_count = header->e_shnum;
    object->sections = calloc(object->section_count, sizeof(Elf64_Shdr));
    if (object->sections == NULL)
    {
        fprintf(stderr, "all-ld: memoria insufficiente\n");
        return 0;
    }
    memcpy(object->sections, object->file_data + header->e_shoff, (size_t)section_bytes);

    const Elf64_Shdr *shstr = &object->sections[header->e_shstrndx];
    if (shstr->sh_type != SHT_STRTAB ||
        !range_valid(shstr->sh_offset, shstr->sh_size, object->file_size))
    {
        fprintf(stderr, "all-ld: string table sezioni non valida in '%s'\n", path);
        return 0;
    }
    const char *shstr_data = (const char *)(object->file_data + shstr->sh_offset);

    object->text_index = SIZE_MAX;
    object->symtab_index = SIZE_MAX;
    object->strtab_index = SIZE_MAX;
    object->rela_index = SIZE_MAX;

    for (size_t i = 0; i < object->section_count; i++)
    {
        const Elf64_Shdr *section = &object->sections[i];
        const char *name = checked_string(shstr_data, (size_t)shstr->sh_size, section->sh_name);
        if (name == NULL)
        {
            fprintf(stderr, "all-ld: nome sezione non valido in '%s'\n", path);
            return 0;
        }

        if (strcmp(name, ".text") == 0)
            object->text_index = i;
        else if (strcmp(name, ".symtab") == 0)
            object->symtab_index = i;
        else if (strcmp(name, ".strtab") == 0)
            object->strtab_index = i;
        else if (strcmp(name, ".rela.text") == 0)
            object->rela_index = i;
    }

    if (object->text_index == SIZE_MAX || object->symtab_index == SIZE_MAX ||
        object->strtab_index == SIZE_MAX)
    {
        fprintf(stderr, "all-ld: '%s' deve contenere .text, .symtab e .strtab\n", path);
        return 0;
    }

    object->text = object->sections[object->text_index];
    object->symtab = object->sections[object->symtab_index];
    object->strtab = object->sections[object->strtab_index];

    if (object->text.sh_type != SHT_PROGBITS ||
        (object->text.sh_flags & SHF_EXECINSTR) == 0 ||
        object->text.sh_size == 0 ||
        object->text.sh_size > ALL_MAX_TEXT_SIZE ||
        !range_valid(object->text.sh_offset, object->text.sh_size, object->file_size) ||
        !is_power_of_two(object->text.sh_addralign) ||
        object->text.sh_addralign > ALL_PAGE_SIZE)
    {
        fprintf(stderr, "all-ld: sezione .text non valida in '%s'\n", path);
        return 0;
    }

    if (object->symtab.sh_type != SHT_SYMTAB ||
        object->symtab.sh_entsize != sizeof(Elf64_Sym) ||
        object->symtab.sh_size % sizeof(Elf64_Sym) != 0 ||
        object->symtab.sh_link != object->strtab_index ||
        !range_valid(object->symtab.sh_offset, object->symtab.sh_size, object->file_size) ||
        object->strtab.sh_type != SHT_STRTAB ||
        !range_valid(object->strtab.sh_offset, object->strtab.sh_size, object->file_size))
    {
        fprintf(stderr, "all-ld: tabella simboli non valida in '%s'\n", path);
        return 0;
    }

    if (object->rela_index != SIZE_MAX)
    {
        object->rela = object->sections[object->rela_index];
        if (object->rela.sh_type != SHT_RELA ||
            object->rela.sh_entsize != sizeof(Elf64_Rela) ||
            object->rela.sh_size % sizeof(Elf64_Rela) != 0 ||
            object->rela.sh_link != object->symtab_index ||
            object->rela.sh_info != object->text_index ||
            !range_valid(object->rela.sh_offset, object->rela.sh_size, object->file_size))
        {
            fprintf(stderr, "all-ld: relocation .rela.text non valida in '%s'\n", path);
            return 0;
        }
    }

    return 1;
}

static void free_object(InputObject *object)
{
    free(object->file_data);
    free(object->sections);
    memset(object, 0, sizeof(*object));
}

static int buffer_reserve(ByteBuffer *buffer, size_t additional)
{
    if (additional > SIZE_MAX - buffer->size)
        return 0;
    size_t required = buffer->size + additional;
    if (required <= buffer->capacity)
        return 1;

    size_t capacity = buffer->capacity == 0 ? 256 : buffer->capacity;
    while (capacity < required)
    {
        if (capacity > SIZE_MAX / 2)
        {
            capacity = required;
            break;
        }
        capacity *= 2;
    }

    unsigned char *data = realloc(buffer->data, capacity);
    if (data == NULL)
        return 0;
    buffer->data = data;
    buffer->capacity = capacity;
    return 1;
}

static int add_global_symbol(GlobalSymbol **symbols, size_t *count, size_t *capacity,
                             const char *name, uint64_t text_offset)
{
    for (size_t i = 0; i < *count; i++)
    {
        if (strcmp((*symbols)[i].name, name) == 0)
        {
            fprintf(stderr, "all-ld: definizione multipla del simbolo '%s'\n", name);
            return 0;
        }
    }

    if (*count == *capacity)
    {
        size_t next = *capacity == 0 ? 16 : *capacity * 2;
        GlobalSymbol *grown = realloc(*symbols, next * sizeof(GlobalSymbol));
        if (grown == NULL)
            return 0;
        *symbols = grown;
        *capacity = next;
    }

    char *copy = strdup(name);
    if (copy == NULL)
        return 0;
    (*symbols)[*count].name = copy;
    (*symbols)[*count].text_offset = text_offset;
    (*count)++;
    return 1;
}

static int find_global_symbol(const GlobalSymbol *symbols, size_t count, const char *name,
                              uint64_t *text_offset)
{
    for (size_t i = 0; i < count; i++)
    {
        if (strcmp(symbols[i].name, name) == 0)
        {
            *text_offset = symbols[i].text_offset;
            return 1;
        }
    }
    return 0;
}

static int get_symbol(const InputObject *object, size_t index, Elf64_Sym *symbol,
                      const char **name)
{
    size_t count = (size_t)(object->symtab.sh_size / sizeof(Elf64_Sym));
    if (index >= count)
        return 0;

    memcpy(symbol,
           object->file_data + object->symtab.sh_offset + index * sizeof(Elf64_Sym),
           sizeof(Elf64_Sym));
    const char *strings = (const char *)(object->file_data + object->strtab.sh_offset);
    *name = checked_string(strings, (size_t)object->strtab.sh_size, symbol->st_name);
    return *name != NULL;
}

static int write_executable(const char *path, const unsigned char *text, size_t text_size,
                            const GlobalSymbol *symbols, size_t symbol_count,
                            uint64_t entry_offset)
{
    static const char section_names[] = "\0.text\0.symtab\0.strtab\0.shstrtab\0";
    enum { TEXT_NAME = 1, SYMTAB_NAME = 7, STRTAB_NAME = 15, SHSTRTAB_NAME = 23 };

    if (text_size == 0 || text_size > ALL_MAX_TEXT_SIZE ||
        entry_offset >= text_size || symbol_count > UINT32_MAX - 1)
    {
        fprintf(stderr, "all-ld: dimensione del programma o entry point non valida\n");
        return 0;
    }

    size_t output_symbol_count = symbol_count + 1;
    if (output_symbol_count > SIZE_MAX / sizeof(Elf64_Sym))
        return 0;
    size_t symtab_size = output_symbol_count * sizeof(Elf64_Sym);

    size_t strtab_size = 1;
    for (size_t i = 0; i < symbol_count; i++)
    {
        size_t length = strlen(symbols[i].name) + 1;
        if (length > SIZE_MAX - strtab_size || strtab_size > UINT32_MAX - length)
            return 0;
        strtab_size += length;
    }

    uint64_t symtab_offset64 = align_up_u64(ALL_PAGE_SIZE + text_size, 8);
    uint64_t strtab_offset64 = symtab_offset64 + symtab_size;
    uint64_t shstrtab_offset64 = strtab_offset64 + strtab_size;
    uint64_t section_table_offset64 = align_up_u64(shstrtab_offset64 + sizeof(section_names), 8);
    uint64_t file_size64 = section_table_offset64 + 5 * sizeof(Elf64_Shdr);
    if (file_size64 > SIZE_MAX || file_size64 > ALL_MAX_TEXT_SIZE + UINT64_C(16) * 1024 * 1024)
        return 0;

    size_t file_size = (size_t)file_size64;
    unsigned char *image = calloc(file_size, 1);
    if (image == NULL)
    {
        fprintf(stderr, "all-ld: memoria insufficiente per l'eseguibile\n");
        return 0;
    }

    Elf64_Ehdr header;
    memset(&header, 0, sizeof(header));
    memcpy(header.e_ident, ELFMAG, SELFMAG);
    header.e_ident[EI_CLASS] = ELFCLASS64;
    header.e_ident[EI_DATA] = ELFDATA2LSB;
    header.e_ident[EI_VERSION] = EV_CURRENT;
    header.e_ident[EI_OSABI] = ELFOSABI_NONE;
    header.e_type = ET_EXEC;
    header.e_machine = EM_X86_64;
    header.e_version = EV_CURRENT;
    header.e_entry = ALL_TEXT_ADDRESS + entry_offset;
    header.e_phoff = sizeof(Elf64_Ehdr);
    header.e_shoff = section_table_offset64;
    header.e_ehsize = sizeof(Elf64_Ehdr);
    header.e_phentsize = sizeof(Elf64_Phdr);
    header.e_phnum = 1;
    header.e_shentsize = sizeof(Elf64_Shdr);
    header.e_shnum = 5;
    header.e_shstrndx = 4;

    Elf64_Phdr program_header;
    memset(&program_header, 0, sizeof(program_header));
    program_header.p_type = PT_LOAD;
    program_header.p_flags = PF_R | PF_X;
    program_header.p_offset = ALL_PAGE_SIZE;
    program_header.p_vaddr = ALL_TEXT_ADDRESS;
    program_header.p_paddr = ALL_TEXT_ADDRESS;
    program_header.p_filesz = text_size;
    program_header.p_memsz = text_size;
    program_header.p_align = ALL_PAGE_SIZE;

    Elf64_Sym *output_symbols = (Elf64_Sym *)calloc(output_symbol_count, sizeof(Elf64_Sym));
    char *string_table = (char *)calloc(strtab_size, 1);
    if (output_symbols == NULL || string_table == NULL)
    {
        free(output_symbols);
        free(string_table);
        free(image);
        return 0;
    }

    size_t string_offset = 1;
    for (size_t i = 0; i < symbol_count; i++)
    {
        size_t length = strlen(symbols[i].name) + 1;
        output_symbols[i + 1].st_name = (Elf64_Word)string_offset;
        output_symbols[i + 1].st_info = ELF64_ST_INFO(STB_GLOBAL, STT_NOTYPE);
        output_symbols[i + 1].st_other = STV_DEFAULT;
        output_symbols[i + 1].st_shndx = 1;
        output_symbols[i + 1].st_value = ALL_TEXT_ADDRESS + symbols[i].text_offset;
        memcpy(string_table + string_offset, symbols[i].name, length);
        string_offset += length;
    }

    Elf64_Shdr sections[5];
    memset(sections, 0, sizeof(sections));
    sections[1].sh_name = TEXT_NAME;
    sections[1].sh_type = SHT_PROGBITS;
    sections[1].sh_flags = SHF_ALLOC | SHF_EXECINSTR;
    sections[1].sh_addr = ALL_TEXT_ADDRESS;
    sections[1].sh_offset = ALL_PAGE_SIZE;
    sections[1].sh_size = text_size;
    sections[1].sh_addralign = 16;

    sections[2].sh_name = SYMTAB_NAME;
    sections[2].sh_type = SHT_SYMTAB;
    sections[2].sh_offset = symtab_offset64;
    sections[2].sh_size = symtab_size;
    sections[2].sh_link = 3;
    sections[2].sh_info = 1;
    sections[2].sh_addralign = 8;
    sections[2].sh_entsize = sizeof(Elf64_Sym);

    sections[3].sh_name = STRTAB_NAME;
    sections[3].sh_type = SHT_STRTAB;
    sections[3].sh_offset = strtab_offset64;
    sections[3].sh_size = strtab_size;
    sections[3].sh_addralign = 1;

    sections[4].sh_name = SHSTRTAB_NAME;
    sections[4].sh_type = SHT_STRTAB;
    sections[4].sh_offset = shstrtab_offset64;
    sections[4].sh_size = sizeof(section_names);
    sections[4].sh_addralign = 1;

    memcpy(image, &header, sizeof(header));
    memcpy(image + header.e_phoff, &program_header, sizeof(program_header));
    memcpy(image + ALL_PAGE_SIZE, text, text_size);
    memcpy(image + symtab_offset64, output_symbols, symtab_size);
    memcpy(image + strtab_offset64, string_table, strtab_size);
    memcpy(image + shstrtab_offset64, section_names, sizeof(section_names));
    memcpy(image + section_table_offset64, sections, sizeof(sections));

    size_t path_length = strlen(path);
    char *temporary_path = malloc(path_length + sizeof(".tmp.XXXXXX"));
    if (temporary_path == NULL)
    {
        free(output_symbols);
        free(string_table);
        free(image);
        return 0;
    }
    snprintf(temporary_path, path_length + sizeof(".tmp.XXXXXX"), "%s.tmp.XXXXXX", path);
    int fd = mkstemp(temporary_path);
    if (fd < 0)
    {
        fprintf(stderr, "all-ld: impossibile creare output temporaneo: %s\n", strerror(errno));
        free(temporary_path);
        free(output_symbols);
        free(string_table);
        free(image);
        return 0;
    }

    FILE *output = fdopen(fd, "wb");
    int success = output != NULL;
    if (success && fwrite(image, 1, file_size, output) != file_size)
        success = 0;
    if (success && fflush(output) != 0)
        success = 0;
    if (success && fsync(fd) != 0)
        success = 0;
    if (output != NULL)
    {
        if (fclose(output) != 0)
            success = 0;
    }
    else
    {
        close(fd);
    }

    if (success && chmod(temporary_path, 0755) != 0)
        success = 0;
    if (success && rename(temporary_path, path) != 0)
        success = 0;
    if (!success)
    {
        fprintf(stderr, "all-ld: scrittura di '%s' non riuscita: %s\n", path, strerror(errno));
        unlink(temporary_path);
    }

    free(temporary_path);
    free(output_symbols);
    free(string_table);
    free(image);
    return success;
}

static void print_usage(FILE *stream)
{
    fprintf(stream,
            "ALL-ld %s - linker ELF64 statico x86-64\n\n"
            "Uso: all-ld [-e simbolo] [-o output] file1.o [file2.o ...]\n"
            "Opzioni:\n"
            "  -e, --entry NOME   simbolo di ingresso (predefinito: start)\n"
            "  -o FILE            percorso dell'eseguibile (predefinito: a.out)\n"
            "  -h, --help         mostra questo aiuto\n"
            "  --version          mostra la versione\n\n"
            "Il linker risolve .rela.text con R_X86_64_PC32 e R_X86_64_PLT32.\n",
            "1.0.0");
}

int main(int argc, char **argv)
{
    const char *output_path = "a.out";
    const char *entry_name = "start";
    const char **input_paths = calloc((size_t)argc, sizeof(char *));
    if (input_paths == NULL)
    {
        fprintf(stderr, "all-ld: memoria insufficiente\n");
        return 1;
    }
    size_t input_count = 0;

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0)
        {
            print_usage(stdout);
            free(input_paths);
            return 0;
        }
        if (strcmp(argv[i], "--version") == 0)
        {
            puts("ALL-ld 1.0.0");
            free(input_paths);
            return 0;
        }
        if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) && i + 1 < argc)
        {
            output_path = argv[++i];
            continue;
        }
        if ((strcmp(argv[i], "-e") == 0 || strcmp(argv[i], "--entry") == 0) && i + 1 < argc)
        {
            entry_name = argv[++i];
            continue;
        }
        if (argv[i][0] == '-')
        {
            fprintf(stderr, "all-ld: opzione sconosciuta o incompleta: %s\n", argv[i]);
            free(input_paths);
            return 2;
        }
        input_paths[input_count++] = argv[i];
    }

    if (input_count == 0)
    {
        print_usage(stderr);
        free(input_paths);
        return 2;
    }

    InputObject *objects = calloc(input_count, sizeof(InputObject));
    if (objects == NULL)
    {
        free(input_paths);
        return 1;
    }

    int success = 1;
    size_t loaded = 0;
    for (; loaded < input_count; loaded++)
    {
        if (!load_object(&objects[loaded], input_paths[loaded]))
        {
            loaded++;
            success = 0;
            break;
        }
    }

    ByteBuffer text = {0};
    GlobalSymbol *globals = NULL;
    size_t global_count = 0;
    size_t global_capacity = 0;

    if (success)
    {
        for (size_t i = 0; i < input_count; i++)
        {
            uint64_t alignment = objects[i].text.sh_addralign;
            uint64_t base = align_up_u64(text.size, alignment);
            if (base > SIZE_MAX || objects[i].text.sh_size > SIZE_MAX - (size_t)base ||
                base + objects[i].text.sh_size > ALL_MAX_TEXT_SIZE)
            {
                fprintf(stderr, "all-ld: sezione .text complessiva troppo grande\n");
                success = 0;
                break;
            }
            objects[i].text_base = (size_t)base;
            size_t padding = (size_t)base - text.size;
            if (!buffer_reserve(&text, padding + (size_t)objects[i].text.sh_size))
            {
                fprintf(stderr, "all-ld: memoria insufficiente\n");
                success = 0;
                break;
            }
            if (text.data == NULL || objects[i].file_data == NULL)
            {
                fprintf(stderr, "all-ld: buffer non valido durante il layout\n");
                success = 0;
                break;
            }
            if (padding != 0)
                memset(text.data + text.size, 0x90, padding);
            text.size += padding;
            memcpy(text.data + text.size,
                   objects[i].file_data + objects[i].text.sh_offset,
                   (size_t)objects[i].text.sh_size);
            text.size += (size_t)objects[i].text.sh_size;
        }
    }

    if (success)
    {
        for (size_t i = 0; i < input_count && success; i++)
        {
            size_t symbol_count = (size_t)(objects[i].symtab.sh_size / sizeof(Elf64_Sym));
            for (size_t j = 1; j < symbol_count; j++)
            {
                Elf64_Sym symbol;
                const char *name;
                if (!get_symbol(&objects[i], j, &symbol, &name))
                {
                    fprintf(stderr, "all-ld: voce simbolo non valida in '%s'\n", objects[i].path);
                    success = 0;
                    break;
                }
                unsigned binding = ELF64_ST_BIND(symbol.st_info);
                if (binding != STB_GLOBAL && binding != STB_WEAK)
                    continue;
                if (symbol.st_shndx == SHN_UNDEF)
                    continue;
                if (symbol.st_shndx != objects[i].text_index || symbol.st_value > objects[i].text.sh_size)
                {
                    fprintf(stderr, "all-ld: simbolo '%s' definito in una sezione non supportata\n", name);
                    success = 0;
                    break;
                }
                if (binding == STB_WEAK)
                {
                    fprintf(stderr, "all-ld: simboli weak non ancora supportati ('%s')\n", name);
                    success = 0;
                    break;
                }
                if (!add_global_symbol(&globals, &global_count, &global_capacity,
                                       name, objects[i].text_base + symbol.st_value))
                {
                    success = 0;
                    break;
                }
            }
        }
    }

    if (success)
    {
        for (size_t i = 0; i < input_count && success; i++)
        {
            if (objects[i].rela_index == SIZE_MAX)
                continue;
            size_t relocation_count = (size_t)(objects[i].rela.sh_size / sizeof(Elf64_Rela));
            for (size_t j = 0; j < relocation_count; j++)
            {
                Elf64_Rela relocation;
                memcpy(&relocation,
                       objects[i].file_data + objects[i].rela.sh_offset + j * sizeof(Elf64_Rela),
                       sizeof(relocation));
                uint32_t type = (uint32_t)ELF64_R_TYPE(relocation.r_info);
                uint32_t symbol_index = (uint32_t)ELF64_R_SYM(relocation.r_info);
                if (type != R_X86_64_PC32 && type != R_X86_64_PLT32)
                {
                    fprintf(stderr, "all-ld: relocation x86-64 non supportata: %u\n", type);
                    success = 0;
                    break;
                }
                if (relocation.r_offset > objects[i].text.sh_size ||
                    sizeof(int32_t) > objects[i].text.sh_size - relocation.r_offset)
                {
                    fprintf(stderr, "all-ld: relocation fuori da .text in '%s'\n", objects[i].path);
                    success = 0;
                    break;
                }

                Elf64_Sym symbol;
                const char *name;
                if (!get_symbol(&objects[i], symbol_index, &symbol, &name))
                {
                    fprintf(stderr, "all-ld: indice simbolo relocation non valido in '%s'\n", objects[i].path);
                    success = 0;
                    break;
                }

                uint64_t target_offset = 0;
                if (symbol.st_shndx == objects[i].text_index)
                {
                    if (symbol.st_value > objects[i].text.sh_size)
                    {
                        success = 0;
                        break;
                    }
                    target_offset = objects[i].text_base + symbol.st_value;
                }
                else if (symbol.st_shndx == SHN_UNDEF)
                {
                    if (!find_global_symbol(globals, global_count, name, &target_offset))
                    {
                        fprintf(stderr, "all-ld: simbolo esterno non risolto: '%s'\n", name);
                        success = 0;
                        break;
                    }
                }
                else
                {
                    fprintf(stderr, "all-ld: relocation verso sezione non supportata: '%s'\n", name);
                    success = 0;
                    break;
                }

                int64_t place = (int64_t)(objects[i].text_base + relocation.r_offset);
                int64_t relative = (int64_t)target_offset - place;
                if ((relocation.r_addend > 0 && relative > INT64_MAX - relocation.r_addend) ||
                    (relocation.r_addend < 0 && relative < INT64_MIN - relocation.r_addend))
                {
                    fprintf(stderr, "all-ld: overflow nella relocation per '%s'\n", name);
                    success = 0;
                    break;
                }
                int64_t value = relative + relocation.r_addend;
                if (value < INT32_MIN || value > INT32_MAX)
                {
                    fprintf(stderr, "all-ld: relocation fuori intervallo per '%s'\n", name);
                    success = 0;
                    break;
                }
                int32_t encoded = (int32_t)value;
                memcpy(text.data + (size_t)place, &encoded, sizeof(encoded));
            }
        }
    }

    uint64_t entry_offset = 0;
    if (success && !find_global_symbol(globals, global_count, entry_name, &entry_offset))
    {
        fprintf(stderr, "all-ld: entry point '%s' non definito\n", entry_name);
        success = 0;
    }
    if (success && !write_executable(output_path, text.data, text.size,
                                     globals, global_count, entry_offset))
    {
        success = 0;
    }

    if (success)
        printf("ALL-ld: collegati %zu oggetti, %zu byte .text, entry '%s' -> %s\n",
               input_count, text.size, entry_name, output_path);

    for (size_t i = 0; i < global_count; i++)
        free(globals[i].name);
    free(globals);
    free(text.data);
    for (size_t i = 0; i < loaded; i++)
        free_object(&objects[i]);
    free(objects);
    free(input_paths);
    return success ? 0 : 1;
}
