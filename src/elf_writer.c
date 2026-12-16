
#include "all/elf_writer.h"

#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static size_t align_offset(size_t offset, size_t alignment)
{
    return (offset + alignment - 1) & ~(alignment - 1);
}

static int write_padding(FILE *file, size_t target_offset)
{
    long current_offset = ftell(file);

    if (current_offset < 0)
    {
        return 0;
    }

    while ((size_t)current_offset < target_offset)
    {
        if (fputc(0, file) == EOF)
        {
            return 0;
        }

        current_offset++;
    }

    return (size_t)current_offset == target_offset;
}

int elf_write_object(
    const char *output_path,
    const CodeBuffer *buffer,
    const Program *program)
{
    if (output_path == NULL || buffer == NULL || program == NULL)
    {
        return 0;
    }

    if (program->label_count > UINT32_MAX - 1)
    {
        return 0;
    }

    size_t symbol_count = program->label_count + 1;

    Elf64_Sym *symbols = calloc(symbol_count, sizeof(Elf64_Sym));

    if (symbols == NULL)
    {
        return 0;
    }

    size_t strtab_size = 1;

    for (size_t i = 0; i < program->label_count; i++)
    {
        strtab_size += strlen(program->labels[i].name) + 1;
    }

    char *string_table = calloc(strtab_size, 1);

    if (string_table == NULL)
    {
        free(symbols);
        return 0;
    }

    size_t string_offset = 1;

    for (size_t i = 0; i < program->label_count; i++)
    {
        const Label *label = &program->labels[i];

        symbols[i + 1].st_name = (Elf64_Word)string_offset;
        symbols[i + 1].st_info = ELF64_ST_INFO(STB_GLOBAL, STT_NOTYPE);
        symbols[i + 1].st_other = STV_DEFAULT;
        symbols[i + 1].st_shndx = label->defined ? 1 : SHN_UNDEF;
        symbols[i + 1].st_value = label->defined ? label->offset : 0;
        symbols[i + 1].st_size = 0;

        size_t name_length = strlen(label->name) + 1;

        memcpy(
            string_table + string_offset,
            label->name,
            name_length);

        string_offset += name_length;
    }

    Elf64_Rela *relocations = NULL;

    if (buffer->relocation_count > 0)
    {
        relocations = calloc(
            buffer->relocation_count,
            sizeof(Elf64_Rela));

        if (relocations == NULL)
        {
            free(string_table);
            free(symbols);
            return 0;
        }

        for (size_t i = 0; i < buffer->relocation_count; i++)
        {
            const Relocation *relocation = &buffer->relocations[i];

            if (relocation->symbol_index >= symbol_count)
            {
                free(relocations);
                free(string_table);
                free(symbols);
                return 0;
            }

            relocations[i].r_offset = relocation->offset;

            relocations[i].r_info = ELF64_R_INFO(
                relocation->symbol_index,
                relocation->type);

            relocations[i].r_addend = relocation->addend;
        }
    }

    static const char section_names[] =
        "\0.text"
        "\0.rela.text"
        "\0.symtab"
        "\0.strtab"
        "\0.shstrtab"
        "\0";

    Elf64_Ehdr header;
    memset(&header, 0, sizeof(header));

    memcpy(header.e_ident, ELFMAG, SELFMAG);

    header.e_ident[EI_CLASS] = ELFCLASS64;
    header.e_ident[EI_DATA] = ELFDATA2LSB;
    header.e_ident[EI_VERSION] = EV_CURRENT;
    header.e_ident[EI_OSABI] = ELFOSABI_NONE;

    header.e_type = ET_REL;
    header.e_machine = EM_X86_64;
    header.e_version = EV_CURRENT;
    header.e_entry = 0;
    header.e_phoff = 0;
    header.e_shoff = 0;
    header.e_flags = 0;
    header.e_ehsize = sizeof(Elf64_Ehdr);
    header.e_phentsize = 0;
    header.e_phnum = 0;
    header.e_shentsize = sizeof(Elf64_Shdr);
    header.e_shnum = 6;
    header.e_shstrndx = 5;

    size_t text_offset = sizeof(Elf64_Ehdr);

    size_t rela_size =
        buffer->relocation_count * sizeof(Elf64_Rela);

    size_t rela_offset =
        align_offset(text_offset + buffer->size, 8);

    size_t symtab_offset =
        align_offset(rela_offset + rela_size, 8);

    size_t symtab_size =
        symbol_count * sizeof(Elf64_Sym);

    size_t strtab_offset =
        symtab_offset + symtab_size;

    size_t shstrtab_offset =
        strtab_offset + strtab_size;

    size_t section_table_offset =
        align_offset(shstrtab_offset + sizeof(section_names), 8);

    header.e_shoff = section_table_offset;

    Elf64_Shdr sections[6];
    memset(sections, 0, sizeof(sections));

    /* .text */
    sections[1].sh_name = 1;
    sections[1].sh_type = SHT_PROGBITS;
    sections[1].sh_flags = SHF_ALLOC | SHF_EXECINSTR;
    sections[1].sh_addr = 0;
    sections[1].sh_offset = text_offset;
    sections[1].sh_size = buffer->size;
    sections[1].sh_link = 0;
    sections[1].sh_info = 0;
    sections[1].sh_addralign = 16;
    sections[1].sh_entsize = 0;

    /* .rela.text */
    sections[2].sh_name = 7;
    sections[2].sh_type = SHT_RELA;
    sections[2].sh_flags = 0;
    sections[2].sh_addr = 0;
    sections[2].sh_offset = rela_offset;
    sections[2].sh_size = rela_size;
    sections[2].sh_link = 3;
    sections[2].sh_info = 1;
    sections[2].sh_addralign = 8;
    sections[2].sh_entsize = sizeof(Elf64_Rela);

    /* .symtab */
    sections[3].sh_name = 18;
    sections[3].sh_type = SHT_SYMTAB;
    sections[3].sh_flags = 0;
    sections[3].sh_addr = 0;
    sections[3].sh_offset = symtab_offset;
    sections[3].sh_size = symtab_size;
    sections[3].sh_link = 4;
    sections[3].sh_info = 1;
    sections[3].sh_addralign = 8;
    sections[3].sh_entsize = sizeof(Elf64_Sym);

    /* .strtab */
    sections[4].sh_name = 26;
    sections[4].sh_type = SHT_STRTAB;
    sections[4].sh_flags = 0;
    sections[4].sh_addr = 0;
    sections[4].sh_offset = strtab_offset;
    sections[4].sh_size = strtab_size;
    sections[4].sh_link = 0;
    sections[4].sh_info = 0;
    sections[4].sh_addralign = 1;
    sections[4].sh_entsize = 0;

    /* .shstrtab */
    sections[5].sh_name = 34;
    sections[5].sh_type = SHT_STRTAB;
    sections[5].sh_flags = 0;
    sections[5].sh_addr = 0;
    sections[5].sh_offset = shstrtab_offset;
    sections[5].sh_size = sizeof(section_names);
    sections[5].sh_link = 0;
    sections[5].sh_info = 0;
    sections[5].sh_addralign = 1;
    sections[5].sh_entsize = 0;

    FILE *file = fopen(output_path, "wb");

    if (file == NULL)
    {
        free(relocations);
        free(string_table);
        free(symbols);
        return 0;
    }

    int success = 1;

    if (fwrite(&header, sizeof(header), 1, file) != 1)
    {
        success = 0;
    }

    if (success && buffer->size > 0)
    {
        if (fwrite(buffer->data, 1, buffer->size, file) != buffer->size)
        {
            success = 0;
        }
    }

    if (success && !write_padding(file, rela_offset))
    {
        success = 0;
    }

    if (success && buffer->relocation_count > 0)
    {
        if (fwrite(
                relocations,
                sizeof(Elf64_Rela),
                buffer->relocation_count,
                file) != buffer->relocation_count)
        {
            success = 0;
        }
    }

    if (success && !write_padding(file, symtab_offset))
    {
        success = 0;
    }

    if (success)
    {
        if (fwrite(symbols, sizeof(Elf64_Sym), symbol_count, file) != symbol_count)
        {
            success = 0;
        }
    }

    if (success && !write_padding(file, strtab_offset))
    {
        success = 0;
    }

    if (success)
    {
        if (fwrite(string_table, 1, strtab_size, file) != strtab_size)
        {
            success = 0;
        }
    }

    if (success && !write_padding(file, shstrtab_offset))
    {
        success = 0;
    }

    if (success)
    {
        if (fwrite(section_names, 1, sizeof(section_names), file) != sizeof(section_names))
        {
            success = 0;
        }
    }

    if (success && !write_padding(file, section_table_offset))
    {
        success = 0;
    }

    if (success)
    {
        if (fwrite(sections, sizeof(Elf64_Shdr), 6, file) != 6)
        {
            success = 0;
        }
    }

    if (fclose(file) != 0)
    {
        success = 0;
    }

    free(relocations);
    free(string_table);
    free(symbols);

    return success;
}
