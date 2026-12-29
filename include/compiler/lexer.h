#ifndef BEIZE_LEXER
#define BEIZE_LEXER

#include "common/types.h"
#include "compiler/token.h"

typedef struct {
    const uint8_t* source;
    size_t length;
    size_t offset;
    size_t line;
    size_t column;
} beize_lexer;

void beize_lexer_init(beize_lexer* lexer, const uint8_t* source, size_t length);

beize_token beize_lexer_next_token(beize_lexer* lexer);

#endif
