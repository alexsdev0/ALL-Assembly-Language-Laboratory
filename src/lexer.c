#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "all/lexer.h"

static char lexer_current_char(const Lexer *lexer)
{
    return lexer->source[lexer->position];
}

static void lexer_advance(Lexer *lexer)
{
    if (lexer_current_char(lexer) != '\0')
    {
        lexer->position++;
    }
}

static Token lexer_make_token(TokenType type, const char *text, size_t line)
{
    Token token;

    token.type = type;
    token.line = line;

    strncpy(token.text, text, sizeof(token.text) - 1);
    token.text[sizeof(token.text) - 1] = '\0';

    return token;
}

void lexer_init(Lexer *lexer, const char *source)
{
    lexer->source = source;
    lexer->position = 0;
    lexer->line = 1;
}

Token lexer_next_token(Lexer *lexer)
{
    char current;
    char buffer[64];
    size_t length = 0;
    int too_long = 0;

    while ((current = lexer_current_char(lexer)) != '\0')
    {
        if (current == ' ' || current == '\t' || current == '\r')
        {
            lexer_advance(lexer);
            continue;
        }

        if (current == ';')
        {
            while (lexer_current_char(lexer) != '\0' &&
                   lexer_current_char(lexer) != '\n')
            {
                lexer_advance(lexer);
            }

            continue;
        }

        break;
    }

    current = lexer_current_char(lexer);

    if (current == '\0')
    {
        return lexer_make_token(TOKEN_EOF, "", lexer->line);
    }

    if (current == '\n')
    {
        lexer_advance(lexer);
        lexer->line++;

        return lexer_make_token(TOKEN_NEWLINE, "\\n", lexer->line - 1);
    }

    if (current == ',')
    {
        lexer_advance(lexer);
        return lexer_make_token(TOKEN_COMMA, ",", lexer->line);
    }

    if (current == ':')
    {
        lexer_advance(lexer);
        return lexer_make_token(TOKEN_COLON, ":", lexer->line);
    }

    if (current == '.')
    {
        buffer[length++] = current;
        lexer_advance(lexer);

        while (isalnum((unsigned char)lexer_current_char(lexer)) ||
               lexer_current_char(lexer) == '_')
        {
            if (length < sizeof(buffer) - 1)
                buffer[length++] = lexer_current_char(lexer);
            else
                too_long = 1;
            lexer_advance(lexer);
        }

        buffer[length] = '\0';
        if (too_long || length == 1)
            return lexer_make_token(TOKEN_INVALID, buffer, lexer->line);
        return lexer_make_token(TOKEN_IDENTIFIER, buffer, lexer->line);
    }

    if (isalpha((unsigned char)current) || current == '_')
    {
        while (isalnum((unsigned char)lexer_current_char(lexer)) ||
               lexer_current_char(lexer) == '_')
        {
            if (length < sizeof(buffer) - 1)
                buffer[length++] = lexer_current_char(lexer);
            else
                too_long = 1;

            lexer_advance(lexer);
        }

        buffer[length] = '\0';
        if (too_long)
            return lexer_make_token(TOKEN_INVALID, buffer, lexer->line);

        if (strcmp(buffer, "rax") == 0 ||
            strcmp(buffer, "rbx") == 0 ||
            strcmp(buffer, "rcx") == 0 ||
            strcmp(buffer, "rdx") == 0 ||
            strcmp(buffer, "rsp") == 0 ||
            strcmp(buffer, "rbp") == 0 ||
            strcmp(buffer, "rsi") == 0 ||
            strcmp(buffer, "rdi") == 0)
        {
            return lexer_make_token(TOKEN_REGISTER, buffer, lexer->line);
        }

        return lexer_make_token(TOKEN_IDENTIFIER, buffer, lexer->line);
    }

    if (isdigit((unsigned char)current) ||
        ((current == '-' || current == '+') &&
         isdigit((unsigned char)lexer->source[lexer->position + 1])))
    {
        if (current == '-' || current == '+')
        {
            buffer[length++] = current;
            lexer_advance(lexer);
        }

        while (isalnum((unsigned char)lexer_current_char(lexer)))
        {
            if (length < sizeof(buffer) - 1)
                buffer[length++] = lexer_current_char(lexer);
            else
                too_long = 1;

            lexer_advance(lexer);
        }

        buffer[length] = '\0';
        if (too_long)
            return lexer_make_token(TOKEN_INVALID, buffer, lexer->line);

        return lexer_make_token(TOKEN_NUMBER, buffer, lexer->line);
    }

    lexer_advance(lexer);

    buffer[0] = current;
    buffer[1] = '\0';

    return lexer_make_token(TOKEN_INVALID, buffer, lexer->line);
}
