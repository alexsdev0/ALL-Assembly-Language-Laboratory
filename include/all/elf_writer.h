#ifndef ALL_ELF_WRITER_H
#define ALL_ELF_WRITER_H

#include "all/encoder.h"
#include "all/parser.h"

int elf_write_object(
    const char *output_path,
    const CodeBuffer *buffer,
    const Program *program);

#endif
