#ifndef BEIZE_TOKEN
#define BEIZE_TOKEN

#include "common/beize_string.h"
#include "common/types.h"

typedef enum {
    BEIZE_TOKEN_EOF,
    BEIZE_TOKEN_ILLEGAL,
    BEIZE_TOKEN_NUMBER,
    BEIZE_TOKEN_STRING,
    BEIZE_TOKEN_TRUE,
    BEIZE_TOKEN_FALSE,
    BEIZE_TOKEN_NULL,
    BEIZE_TOKEN_PRINT,
    BEIZE_TOKEN_LEFT_PAREN,
    BEIZE_TOKEN_RIGHT_PAREN,
    BEIZE_TOKEN_SEMICOLON,
    BEIZE_TOKEN_PLUS,
    BEIZE_TOKEN_MINUS,
    BEIZE_TOKEN_STAR,
    BEIZE_TOKEN_SLASH,
    BEIZE_TOKEN_BANG,
    BEIZE_TOKEN_EQUAL_EQUAL,
    BEIZE_TOKEN_BANG_EQUAL,
    BEIZE_TOKEN_LESS,
    BEIZE_TOKEN_LESS_EQUAL,
    BEIZE_TOKEN_GREATER,
    BEIZE_TOKEN_GREATER_EQUAL,
    BEIZE_TOKEN_IDENTIFIER,
    BEIZE_TOKEN_IF,
    BEIZE_TOKEN_ELSE,
    BEIZE_TOKEN_WHILE,
    BEIZE_TOKEN_LEFT_BRACE,
    BEIZE_TOKEN_RIGHT_BRACE,
    BEIZE_TOKEN_EQUAL,
    BEIZE_TOKEN_COLON_EQUAL,
} beize_token_type;

typedef struct {
    size_t offset;
    size_t line;
    size_t column;
} beize_cursor;

typedef struct {
    beize_cursor start;
    beize_cursor end;
} beize_span;

typedef struct {
    beize_token_type type;
    beize_span span;
    double number;
    /* string owns its bytes only when type is BEIZE_TOKEN_STRING. */
    beize_string string;
    const char* error;
} beize_token;

void beize_token_init(beize_token* token);

void beize_token_free(beize_token* token);

#endif
