
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <sys/types.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "all/lexer.h"
#include "all/parser.h"
#include "all/encoder.h"
#include "all/elf_writer.h"

int main(int argc, char *argv[])
{
    if (argc == 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0))
    {
        printf("ALL assembler %s - Linux ELF64 x86-64\n\nuso: all-tool <file.asm> [output.o]\n",
#ifdef ALL_VERSION
               ALL_VERSION
#else
               "1.0.0"
#endif
        );
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--version") == 0)
    {
#ifdef ALL_VERSION
        printf("ALL assembler %s\n", ALL_VERSION);
#else
        puts("ALL assembler 1.0.0");
#endif
        return 0;
    }
    if (argc < 2 || argc > 3)
    {
        fprintf(stderr, "uso: all-tool <file.asm> [output.o]\n");
        return 2;
    }

    const char *input_path = argv[1];
    const char *output_path = argc >= 3 ? argv[2] : "output.o";

    // apertura del file assembly
    FILE *input = fopen(input_path, "rb");
    if (input == NULL)
    {
        perror("errore apertura file assembly");
        return 1;
    }

    // leggo il sorgente riga per riga senza richiedere un file seekable
    char *source = NULL;
    size_t source_size = 0;
    size_t source_capacity = 0;
    char *line = NULL;
    size_t line_capacity = 0;
    ssize_t line_length;
    int read_success = 1;

    while ((line_length = getline(&line, &line_capacity, input)) >= 0)
    {
        size_t amount = (size_t)line_length;
        if (amount > SIZE_MAX - source_size - 1)
        {
            fprintf(stderr, "errore: sorgente troppo grande\n");
            read_success = 0;
            break;
        }

        size_t required = source_size + amount + 1;
        if (required > source_capacity)
        {
            size_t new_capacity = source_capacity == 0 ? 4096 : source_capacity;
            while (new_capacity < required)
            {
                if (new_capacity > SIZE_MAX / 2)
                {
                    new_capacity = required;
                    break;
                }
                new_capacity *= 2;
            }
            char *grown = realloc(source, new_capacity);
            if (grown == NULL)
            {
                fprintf(stderr, "errore: memoria insufficiente\n");
                read_success = 0;
                break;
            }
            source = grown;
            source_capacity = new_capacity;
        }

        memcpy(source + source_size, line, amount);
        source_size += amount;
    }

    if (ferror(input))
    {
        fprintf(stderr, "errore: lettura del sorgente non riuscita\n");
        read_success = 0;
    }
    free(line);

    if (!read_success)
    {
        free(source);
        fclose(input);
        return 1;
    }

    if (source == NULL)
    {
        source = malloc(1);
        if (source == NULL)
        {
            fprintf(stderr, "errore: memoria insufficiente\n");
            fclose(input);
            return 1;
        }
    }

    if (memchr(source, '\0', source_size) != NULL)
    {
        fprintf(stderr, "errore: il sorgente contiene un byte NUL\n");
        free(source);
        fclose(input);
        return 1;
    }
    source[source_size] = '\0';

    if (fclose(input) != 0)
    {
        fprintf(stderr, "errore: chiusura del sorgente non riuscita\n");
        free(source);
        return 1;
    }

    // inizializzo il lexer
    Lexer lexer;
    lexer_init(&lexer, source);

    // parsing del programma assembly
    Program program;

    if (!parser_parse(&lexer, &program))
    {
        free(source);
        return 1;
    }

    printf("istruzioni analizzate: %zu\n", program.count);

    printf("label trovate: %zu\n", program.label_count);

    for (size_t i = 0; i < program.label_count; i++)
    {
        printf("label: %s, offset: %zu\n",
               program.labels[i].name,
               program.labels[i].offset);
    }

    // codifico le istruzioni in byte macchina
    CodeBuffer buffer;
    encoder_init(&buffer);

    if (!encoder_encode_program(&program, &buffer))
    {
        parser_free(&program);
        encoder_free(&buffer);
        free(source);
        return 1;
    }

    printf("byte macchina generati: %zu\n", buffer.size);

    // scrivo il file elf relocatable
    if (!elf_write_object(output_path, &buffer, &program))
    {
        parser_free(&program);
        encoder_free(&buffer);
        free(source);
        return 1;
    }

    parser_free(&program);
    encoder_free(&buffer);
    free(source);

    printf("assemblaggio completato\n");

    return 0;
}
