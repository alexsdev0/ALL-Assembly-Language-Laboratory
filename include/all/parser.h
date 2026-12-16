
#ifndef ALL_PARSER_H
#define ALL_PARSER_H

#include "all/lexer.h"

typedef struct
{
    char name[64];
    size_t offset;
    size_t line;
    int defined;
} Label;

typedef struct
{
    char mnemonic[64];
    char operands[3][64];
    int operand_count;
    size_t line;
} Instruction;

typedef struct
{
    Instruction *instructions;
    size_t count;
    size_t capacity;

    Label *labels;
    size_t label_count;
    size_t label_capacity;
} Program;

int parser_parse(Lexer *lexer, Program *program);
void parser_free(Program *program);

#endif
