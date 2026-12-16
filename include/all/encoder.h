
#ifndef ALL_ENCODER_H
#define ALL_ENCODER_H

#include <stddef.h>
#include <stdint.h>

#include "all/parser.h"

typedef struct
{
    uint64_t offset;
    uint32_t symbol_index;
    uint32_t type;
    int64_t addend;
} Relocation;

typedef struct
{
    uint8_t *data;
    size_t size;
    size_t capacity;

    Relocation *relocations;
    size_t relocation_count;
    size_t relocation_capacity;
} CodeBuffer;

void encoder_init(CodeBuffer *buffer);
void encoder_free(CodeBuffer *buffer);

int encoder_encode_program(const Program *program, CodeBuffer *buffer);

#endif
