
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "all/parser.h"

static int parser_is_register(const char *name)
{
    return strcmp(name, "rax") == 0 ||
           strcmp(name, "rbx") == 0 ||
           strcmp(name, "rcx") == 0 ||
           strcmp(name, "rdx") == 0 ||
           strcmp(name, "rsp") == 0 ||
           strcmp(name, "rbp") == 0 ||
           strcmp(name, "rsi") == 0 ||
           strcmp(name, "rdi") == 0;
}

static int parser_add_instruction(Program *program,
                                  const Instruction *instruction)
{
    if (program->count >= program->capacity)
    {
        if (program->capacity > SIZE_MAX / 2 / sizeof(Instruction))
        {
            fprintf(stderr, "errore: troppe istruzioni\n");
            return 0;
        }
        size_t new_capacity =
            program->capacity == 0 ? 8 : program->capacity * 2;

        Instruction *new_instructions = realloc(
            program->instructions,
            new_capacity * sizeof(Instruction));

        if (new_instructions == NULL)
        {
            fprintf(stderr, "errore: memoria insufficiente\n");
            return 0;
        }

        program->instructions = new_instructions;
        program->capacity = new_capacity;
    }

    program->instructions[program->count++] = *instruction;

    return 1;
}

static int parser_add_label(Program *program,
                            const Token *token,
                            size_t offset)
{
    for (size_t i = 0; i < program->label_count; i++)
    {
        if (strcmp(program->labels[i].name, token->text) == 0)
        {
            fprintf(stderr,
                    "errore alla linea %zu: label duplicata: %s\n",
                    token->line,
                    token->text);
            return 0;
        }
    }

    if (program->label_count >= program->label_capacity)
    {
        if (program->label_capacity > SIZE_MAX / 2 / sizeof(Label))
        {
            fprintf(stderr, "errore: troppe label\n");
            return 0;
        }
        size_t new_capacity =
            program->label_capacity == 0 ? 8 : program->label_capacity * 2;

        Label *new_labels = realloc(
            program->labels,
            new_capacity * sizeof(Label));

        if (new_labels == NULL)
        {
            fprintf(stderr, "errore: memoria insufficiente\n");
            return 0;
        }

        program->labels = new_labels;
        program->label_capacity = new_capacity;
    }

    Label label = {0};

    memcpy(label.name, token->text, sizeof(label.name));
    label.offset = offset;
    label.line = token->line;
    label.defined = 1;

    program->labels[program->label_count++] = label;

    return 1;
}

static int parser_add_external(Program *program, const Token *token)
{
    for (size_t i = 0; i < program->label_count; i++)
    {
        if (strcmp(program->labels[i].name, token->text) == 0)
        {
            fprintf(stderr,
                    "errore alla linea %zu: simbolo duplicato: %s\n",
                    token->line,
                    token->text);
            return 0;
        }
    }

    if (program->label_count >= program->label_capacity)
    {
        if (program->label_capacity > SIZE_MAX / 2 / sizeof(Label))
        {
            fprintf(stderr, "errore: troppe label esterne\n");
            return 0;
        }
        size_t new_capacity = program->label_capacity == 0
                                  ? 8
                                  : program->label_capacity * 2;
        Label *new_labels = realloc(program->labels,
                                    new_capacity * sizeof(Label));
        if (new_labels == NULL)
        {
            fprintf(stderr, "errore: memoria insufficiente\n");
            return 0;
        }
        program->labels = new_labels;
        program->label_capacity = new_capacity;
    }

    Label symbol = {0};
    memcpy(symbol.name, token->text, sizeof(symbol.name));
    symbol.line = token->line;
    symbol.defined = 0;
    program->labels[program->label_count++] = symbol;
    return 1;
}

int parser_parse(Lexer *lexer, Program *program)
{
    program->instructions = NULL;
    program->count = 0;
    program->capacity = 0;

    program->labels = NULL;
    program->label_count = 0;
    program->label_capacity = 0;

    size_t current_offset = 0;

    while (1)
    {
        Token token = lexer_next_token(lexer);

        if (token.type == TOKEN_EOF)
        {
            break;
        }

        if (token.type == TOKEN_NEWLINE)
        {
            continue;
        }

        if (token.type != TOKEN_IDENTIFIER)
        {
            fprintf(stderr,
                    "errore alla linea %zu: token inatteso\n",
                    token.line);
            parser_free(program);
            return 0;
        }

        // controllo se il token è una label
        size_t saved_position = lexer->position;
        size_t saved_line = lexer->line;

        Token next_token = lexer_next_token(lexer);

        if (next_token.type == TOKEN_COLON)
        {
            if (!parser_add_label(program, &token, current_offset))
            {
                parser_free(program);
                return 0;
            }

            continue;
        }

        // se non è una label torno alla posizione precedente
        lexer->position = saved_position;
        lexer->line = saved_line;

        if (strcmp(token.text, ".extern") == 0)
        {
            Token symbol = lexer_next_token(lexer);
            if (symbol.type != TOKEN_IDENTIFIER)
            {
                fprintf(stderr,
                        "errore alla linea %zu: .extern richiede un nome simbolo\n",
                        token.line);
                parser_free(program);
                return 0;
            }

            Token end = lexer_next_token(lexer);
            if (end.type != TOKEN_NEWLINE && end.type != TOKEN_EOF)
            {
                fprintf(stderr,
                        "errore alla linea %zu: .extern accetta un solo simbolo\n",
                        end.line);
                parser_free(program);
                return 0;
            }

            if (!parser_add_external(program, &symbol))
            {
                parser_free(program);
                return 0;
            }

            if (end.type == TOKEN_EOF)
            {
                break;
            }
            continue;
        }

        Instruction instruction = {0};

        memcpy(instruction.mnemonic, token.text, sizeof(instruction.mnemonic));

        instruction.line = token.line;

        int expecting_operand = 1;

        while (1)
        {
            token = lexer_next_token(lexer);

            if (token.type == TOKEN_NEWLINE ||
                token.type == TOKEN_EOF)
            {
                break;
            }

            if (token.type == TOKEN_COMMA)
            {
                if (expecting_operand)
                {
                    fprintf(stderr,
                            "errore alla linea %zu: virgola inattesa\n",
                            token.line);
                    parser_free(program);
                    return 0;
                }

                expecting_operand = 1;
                continue;
            }

            if (token.type == TOKEN_IDENTIFIER ||
                token.type == TOKEN_REGISTER ||
                token.type == TOKEN_NUMBER)
            {

                if (!expecting_operand)
                {
                    fprintf(stderr,
                            "errore alla linea %zu: manca una virgola\n",
                            token.line);
                    parser_free(program);
                    return 0;
                }

                if (instruction.operand_count >= 3)
                {
                    fprintf(stderr,
                            "errore alla linea %zu: troppi operandi\n",
                            token.line);
                    parser_free(program);
                    return 0;
                }

                memcpy(instruction.operands[instruction.operand_count],
                       token.text,
                       sizeof(instruction.operands[0]));

                instruction.operand_count++;
                expecting_operand = 0;
                continue;
            }

            fprintf(stderr,
                    "errore alla linea %zu: token non valido\n",
                    token.line);
            parser_free(program);
            return 0;
        }

        if (expecting_operand && instruction.operand_count > 0)
        {
            fprintf(stderr,
                    "errore alla linea %zu: operando mancante\n",
                    instruction.line);
            parser_free(program);
            return 0;
        }

        if (!parser_add_instruction(program, &instruction))
        {
            parser_free(program);
            return 0;
        }

        // aggiorno l'offset usando le dimensioni previste delle istruzioni
        if (strcmp(instruction.mnemonic, "syscall") == 0)
        {
            current_offset += 2;
        }
        else if (strcmp(instruction.mnemonic, "ret") == 0 ||
                 strcmp(instruction.mnemonic, "nop") == 0)
        {
            current_offset += 1;
        }
        else if (strcmp(instruction.mnemonic, "mov") == 0)
        {
            current_offset += 7;
        }
        else if (strcmp(instruction.mnemonic, "cmp") == 0)
        {
            current_offset += 3;
        }
        else if (strcmp(instruction.mnemonic, "je") == 0 ||
                 strcmp(instruction.mnemonic, "jne") == 0)
        {
            current_offset += 6;
        }
        else if (strcmp(instruction.mnemonic, "call") == 0 ||
                 strcmp(instruction.mnemonic, "jmp") == 0)
        {
            current_offset += 5;
        }

        else if (strcmp(instruction.mnemonic, "add") == 0 ||
                 strcmp(instruction.mnemonic, "sub") == 0)
        {
            int source_is_register =
                instruction.operand_count == 2 &&
                parser_is_register(instruction.operands[1]);

            current_offset += source_is_register ? 3 : 7;
        }
        else if (strcmp(instruction.mnemonic, "inc") == 0 ||
                 strcmp(instruction.mnemonic, "dec") == 0)
        {
            current_offset += 3;
        }

        else if (strcmp(instruction.mnemonic, "and") == 0 ||
                 strcmp(instruction.mnemonic, "or") == 0 ||
                 strcmp(instruction.mnemonic, "xor") == 0 ||
                 strcmp(instruction.mnemonic, "not") == 0)
        {
            current_offset += 3;
        }

        if (token.type == TOKEN_EOF)
        {
            break;
        }
    }

    if (program->count == 0)
    {
        fprintf(stderr, "errore: il programma non contiene istruzioni\n");
        parser_free(program);
        return 0;
    }

    return 1;
}

void parser_free(Program *program)
{
    free(program->instructions);
    free(program->labels);

    program->instructions = NULL;
    program->count = 0;
    program->capacity = 0;

    program->labels = NULL;
    program->label_count = 0;
    program->label_capacity = 0;
}
