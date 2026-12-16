
#ifndef ALL_LEXER_H
#define ALL_LEXER_H

#include <stddef.h>

typedef enum
{
    TOKEN_IDENTIFIER,
    TOKEN_REGISTER,
    TOKEN_NUMBER,
    TOKEN_COMMA,
    TOKEN_COLON,
    TOKEN_NEWLINE,
    TOKEN_EOF,
    TOKEN_INVALID
} TokenType;

typedef struct
{
    TokenType type;
    char text[64];
    size_t line;
} Token;

typedef struct
{
    const char *source;
    size_t position;
    size_t line;
} Lexer;

void lexer_init(Lexer *lexer, const char *source);
Token lexer_next_token(Lexer *lexer);

#endif
