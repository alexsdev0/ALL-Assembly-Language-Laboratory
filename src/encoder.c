
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>

#include "all/encoder.h"

#define R_X86_64_PC32 2
#define R_X86_64_PLT32 4

static int buffer_reserve(CodeBuffer *buffer, size_t extra)
{
    if (extra > SIZE_MAX - buffer->size)
    {
        fprintf(stderr, "errore: dimensione buffer non valida\n");
        return 0;
    }

    if (buffer->size + extra <= buffer->capacity)
    {
        return 1;
    }

    size_t new_capacity = buffer->capacity == 0 ? 32 : buffer->capacity;

    while (new_capacity < buffer->size + extra)
    {
        if (new_capacity > SIZE_MAX / 2)
        {
            new_capacity = buffer->size + extra;
            break;
        }

        new_capacity *= 2;
    }

    uint8_t *new_data = realloc(buffer->data, new_capacity);

    if (new_data == NULL)
    {
        fprintf(stderr, "errore: memoria insufficiente\n");
        return 0;
    }

    buffer->data = new_data;
    buffer->capacity = new_capacity;

    return 1;
}

static int buffer_write_byte(CodeBuffer *buffer, uint8_t byte)
{
    if (!buffer_reserve(buffer, 1))
    {
        return 0;
    }

    buffer->data[buffer->size++] = byte;

    return 1;
}

static int buffer_write_u32(CodeBuffer *buffer, uint32_t value)
{
    for (int i = 0; i < 4; i++)
    {
        if (!buffer_write_byte(buffer, (uint8_t)(value >> (i * 8))))
        {
            return 0;
        }
    }

    return 1;
}

static int relocation_add(
    CodeBuffer *buffer,
    uint64_t offset,
    uint32_t symbol_index,
    uint32_t type,
    int64_t addend)
{
    if (buffer->relocation_count >= buffer->relocation_capacity)
    {
        if (buffer->relocation_capacity > SIZE_MAX / 2 / sizeof(Relocation))
        {
            fprintf(stderr, "errore: troppe relocation\n");
            return 0;
        }
        size_t new_capacity =
            buffer->relocation_capacity == 0
                ? 8
                : buffer->relocation_capacity * 2;

        Relocation *new_relocations = realloc(
            buffer->relocations,
            new_capacity * sizeof(Relocation));

        if (new_relocations == NULL)
        {
            fprintf(stderr, "errore: memoria insufficiente\n");
            return 0;
        }

        buffer->relocations = new_relocations;
        buffer->relocation_capacity = new_capacity;
    }

    Relocation relocation = {0};

    relocation.offset = offset;
    relocation.symbol_index = symbol_index;
    relocation.type = type;
    relocation.addend = addend;

    buffer->relocations[buffer->relocation_count++] = relocation;

    return 1;
}

void encoder_init(CodeBuffer *buffer)
{
    buffer->data = NULL;
    buffer->size = 0;
    buffer->capacity = 0;

    buffer->relocations = NULL;
    buffer->relocation_count = 0;
    buffer->relocation_capacity = 0;
}

void encoder_free(CodeBuffer *buffer)
{
    free(buffer->data);
    free(buffer->relocations);

    buffer->data = NULL;
    buffer->size = 0;
    buffer->capacity = 0;

    buffer->relocations = NULL;
    buffer->relocation_count = 0;
    buffer->relocation_capacity = 0;
}

static int get_register_code(const char *reg)
{
    if (strcmp(reg, "rax") == 0) return 0;
    if (strcmp(reg, "rcx") == 0) return 1;
    if (strcmp(reg, "rdx") == 0) return 2;
    if (strcmp(reg, "rbx") == 0) return 3;
    if (strcmp(reg, "rsp") == 0) return 4;
    if (strcmp(reg, "rbp") == 0) return 5;
    if (strcmp(reg, "rsi") == 0) return 6;
    if (strcmp(reg, "rdi") == 0) return 7;
    return -1;
}

static int encode_mov(
    const Instruction *instruction,
    CodeBuffer *buffer)
{
    if (instruction->operand_count != 2)
    {
        fprintf(stderr,
                "errore alla linea %zu: mov richiede due operandi\n",
                instruction->line);
        return 0;
    }

    const char *reg = instruction->operands[0];
    const char *value_text = instruction->operands[1];

    int register_code = get_register_code(reg);

    if (register_code < 0)
    {
        fprintf(stderr,
                "errore alla linea %zu: registro non supportato: %s\n",
                instruction->line,
                reg);
        return 0;
    }

    char *end = NULL;
    long long value = strtoll(value_text, &end, 0);

    if (end == value_text || *end != '\0')
    {
        fprintf(stderr,
                "errore alla linea %zu: valore numerico non valido\n",
                instruction->line);
        return 0;
    }

    if (value < INT32_MIN || value > INT32_MAX)
    {
        fprintf(stderr,
                "errore alla linea %zu: valore fuori intervallo int32\n",
                instruction->line);
        return 0;
    }

    if (!buffer_write_byte(buffer, 0x48))
    {
        return 0;
    }

    if (!buffer_write_byte(buffer, 0xC7))
    {
        return 0;
    }

    if (!buffer_write_byte(buffer, (uint8_t)(0xC0 + register_code)))
    {
        return 0;
    }

    if (!buffer_write_u32(buffer, (uint32_t)(int32_t)value))
    {
        return 0;
    }

    return 1;
}

static int encode_cmp(
    const Instruction *instruction,
    CodeBuffer *buffer)
{
    if (instruction->operand_count != 2)
    {
        fprintf(stderr,
                "errore alla linea %zu: cmp richiede due operandi\n",
                instruction->line);
        return 0;
    }

    int destination = get_register_code(instruction->operands[0]);
    int source = get_register_code(instruction->operands[1]);

    if (destination < 0 || source < 0)
    {
        fprintf(stderr,
                "errore alla linea %zu: registro non supportato in cmp\n",
                instruction->line);
        return 0;
    }

    uint8_t rex = 0x48;
    uint8_t opcode = 0x39;
    uint8_t modrm = (uint8_t)(0xC0 | (source << 3) | destination);

    return buffer_write_byte(buffer, rex) &&
           buffer_write_byte(buffer, opcode) &&
           buffer_write_byte(buffer, modrm);
}

static int find_label_index(
    const Program *program,
    const char *name)
{
    for (size_t i = 0; i < program->label_count; i++)
    {
        if (strcmp(program->labels[i].name, name) == 0)
        {
            return (int)i;
        }
    }

    return -1;
}

static int encode_relative_branch(
    const Instruction *instruction,
    const Program *program,
    CodeBuffer *buffer,
    uint8_t opcode,
    uint8_t opcode2,
    uint32_t relocation_type)
{
    if (instruction->operand_count != 1)
    {
        fprintf(stderr,
                "errore alla linea %zu: %s richiede una label\n",
                instruction->line,
                instruction->mnemonic);
        return 0;
    }

    const char *label_name = instruction->operands[0];

    int label_index = find_label_index(program, label_name);

    if (label_index < 0)
    {
        fprintf(stderr,
                "errore alla linea %zu: label non definita: %s\n",
                instruction->line,
                label_name);
        return 0;
    }

    if (!buffer_write_byte(buffer, opcode))
    {
        return 0;
    }

    if (opcode2 != 0)
    {
        if (!buffer_write_byte(buffer, opcode2))
        {
            return 0;
        }
    }

    uint64_t relocation_offset = buffer->size;

    if (!buffer_write_u32(buffer, 0))
    {
        return 0;
    }

    if (!relocation_add(
            buffer,
            relocation_offset,
            (uint32_t)(label_index + 1),
            relocation_type,
            -4))
    {
        return 0;
    }

    return 1;
}

static int encode_binary_operation(
    const Instruction *instruction,
    CodeBuffer *buffer,
    uint8_t opcode)
{
    if (instruction->operand_count != 2)
    {
        fprintf(stderr,
                "errore alla linea %zu: %s richiede due operandi\n",
                instruction->line,
                instruction->mnemonic);
        return 0;
    }

    int destination = get_register_code(instruction->operands[0]);

    if (destination < 0)
    {
        fprintf(stderr,
                "errore alla linea %zu: registro non supportato\n",
                instruction->line);
        return 0;
    }

    int source = get_register_code(instruction->operands[1]);

    if (source >= 0)
    {
        uint8_t modrm = (uint8_t)(0xC0 | (source << 3) | destination);

        return buffer_write_byte(buffer, 0x48) &&
               buffer_write_byte(buffer, opcode) &&
               buffer_write_byte(buffer, modrm);
    }

    char *endptr;
    long long immediate = strtoll(instruction->operands[1], &endptr, 0);

    if (*endptr != '\0' || immediate < INT32_MIN || immediate > INT32_MAX)
    {
        fprintf(stderr,
                "errore alla linea %zu: valore immediato non valido\n",
                instruction->line);
        return 0;
    }

    uint8_t extension = (opcode == 0x01) ? 0 : 5;
    uint8_t modrm = (uint8_t)(0xC0 | (extension << 3) | destination);

    return buffer_write_byte(buffer, 0x48) &&
           buffer_write_byte(buffer, 0x81) &&
           buffer_write_byte(buffer, modrm) &&
           buffer_write_u32(buffer, (uint32_t)immediate);
}

static int encode_inc_dec(
    const Instruction *instruction,
    CodeBuffer *buffer,
    uint8_t extension)
{
    if (instruction->operand_count != 1)
    {
        fprintf(stderr,
                "errore alla linea %zu: %s richiede un operando\n",
                instruction->line,
                instruction->mnemonic);
        return 0;
    }

    int reg = get_register_code(instruction->operands[0]);

    if (reg < 0)
    {
        fprintf(stderr,
                "errore alla linea %zu: registro non supportato\n",
                instruction->line);
        return 0;
    }

    uint8_t modrm = (uint8_t)(0xC0 | (extension << 3) | reg);

    return buffer_write_byte(buffer, 0x48) &&
           buffer_write_byte(buffer, 0xFF) &&
           buffer_write_byte(buffer, modrm);
}

static int encode_bitwise_operation(
    const Instruction *instruction,
    CodeBuffer *buffer,
    uint8_t opcode)
{
    if (instruction->operand_count != 2)
    {
        fprintf(stderr,
                "errore alla linea %zu: %s richiede due operandi\n",
                instruction->line,
                instruction->mnemonic);
        return 0;
    }

    int destination = get_register_code(instruction->operands[0]);
    int source = get_register_code(instruction->operands[1]);

    if (destination < 0 || source < 0)
    {
        fprintf(stderr,
                "errore alla linea %zu: registro non supportato\n",
                instruction->line);
        return 0;
    }

    uint8_t modrm = (uint8_t)(0xC0 | (source << 3) | destination);

    return buffer_write_byte(buffer, 0x48) &&
           buffer_write_byte(buffer, opcode) &&
           buffer_write_byte(buffer, modrm);
}

static int encode_not(
    const Instruction *instruction,
    CodeBuffer *buffer)
{
    if (instruction->operand_count != 1)
    {
        fprintf(stderr,
                "errore alla linea %zu: not richiede un operando\n",
                instruction->line);
        return 0;
    }

    int reg = get_register_code(instruction->operands[0]);

    if (reg < 0)
    {
        fprintf(stderr,
                "errore alla linea %zu: registro non supportato\n",
                instruction->line);
        return 0;
    }

    uint8_t modrm = (uint8_t)(0xC0 | (2 << 3) | reg);

    return buffer_write_byte(buffer, 0x48) &&
           buffer_write_byte(buffer, 0xF7) &&
           buffer_write_byte(buffer, modrm);
}

static int encode_instruction(
    const Instruction *instruction,
    const Program *program,
    CodeBuffer *buffer)
{
    if (strcmp(instruction->mnemonic, "mov") == 0)
    {
        return encode_mov(instruction, buffer);
    }

    if (strcmp(instruction->mnemonic, "cmp") == 0)
    {
        return encode_cmp(instruction, buffer);
    }
    if (strcmp(instruction->mnemonic, "add") == 0)
    {
        return encode_binary_operation(instruction, buffer, 0x01);
    }

    if (strcmp(instruction->mnemonic, "sub") == 0)
    {
        return encode_binary_operation(instruction, buffer, 0x29);
    }

    if (strcmp(instruction->mnemonic, "inc") == 0)
    {
        return encode_inc_dec(instruction, buffer, 0);
    }

    if (strcmp(instruction->mnemonic, "dec") == 0)
    {
        return encode_inc_dec(instruction, buffer, 1);
    }

    if (strcmp(instruction->mnemonic, "call") == 0)
    {
        return encode_relative_branch(
            instruction,
            program,
            buffer,
            0xE8,
            0x00,
            R_X86_64_PLT32);
    }

    if (strcmp(instruction->mnemonic, "jmp") == 0)
    {
        return encode_relative_branch(
            instruction,
            program,
            buffer,
            0xE9,
            0x00,
            R_X86_64_PC32);
    }
    if (strcmp(instruction->mnemonic, "je") == 0)
    {
        return encode_relative_branch(
            instruction,
            program,
            buffer,
            0x0F,
            0x84,
            R_X86_64_PC32);
    }

    if (strcmp(instruction->mnemonic, "jne") == 0)
    {
        return encode_relative_branch(
            instruction,
            program,
            buffer,
            0x0F,
            0x85,
            R_X86_64_PC32);
    }

    if (strcmp(instruction->mnemonic, "syscall") == 0)
    {
        if (instruction->operand_count != 0)
        {
            fprintf(stderr,
                    "errore alla linea %zu: syscall non accetta operandi\n",
                    instruction->line);
            return 0;
        }

        return buffer_write_byte(buffer, 0x0F) &&
               buffer_write_byte(buffer, 0x05);
    }

    if (strcmp(instruction->mnemonic, "ret") == 0)
    {
        if (instruction->operand_count != 0)
        {
            fprintf(stderr,
                    "errore alla linea %zu: ret non accetta operandi\n",
                    instruction->line);
            return 0;
        }

        return buffer_write_byte(buffer, 0xC3);
    }

    if (strcmp(instruction->mnemonic, "nop") == 0)
    {
        if (instruction->operand_count != 0)
        {
            fprintf(stderr,
                    "errore alla linea %zu: nop non accetta operandi\n",
                    instruction->line);
            return 0;
        }

        return buffer_write_byte(buffer, 0x90);
    }

    if (strcmp(instruction->mnemonic, "and") == 0)
    {
        return encode_bitwise_operation(instruction, buffer, 0x21);
    }

    if (strcmp(instruction->mnemonic, "or") == 0)
    {
        return encode_bitwise_operation(instruction, buffer, 0x09);
    }

    if (strcmp(instruction->mnemonic, "xor") == 0)
    {
        return encode_bitwise_operation(instruction, buffer, 0x31);
    }

    if (strcmp(instruction->mnemonic, "not") == 0)
    {
        return encode_not(instruction, buffer);
    }

    fprintf(stderr,
            "errore alla linea %zu: istruzione non supportata: %s\n",
            instruction->line,
            instruction->mnemonic);

    return 0;
}

int encoder_encode_program(
    const Program *program,
    CodeBuffer *buffer)
{
    for (size_t i = 0; i < program->count; i++)
    {
        if (!encode_instruction(
                &program->instructions[i],
                program,
                buffer))
        {
            return 0;
        }
    }

    return 1;
}
