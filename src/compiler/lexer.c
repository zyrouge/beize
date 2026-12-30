#include "compiler/lexer.h"

#include <stdlib.h>

void beize_token_init(beize_token* token) {
    if (token == NULL) {
        return;
    }
    token->type = BEIZE_TOKEN_EOF;
    token->span.start.offset = 0;
    token->span.start.line = 1;
    token->span.start.column = 1;
    token->span.end.offset = 0;
    token->span.end.line = 1;
    token->span.end.column = 1;
    token->number = 0.0;
    beize_string_init(&token->string);
    token->error = NULL;
}

void beize_token_free(beize_token* token) {
    if (token == NULL) {
        return;
    }
    if (token->type == BEIZE_TOKEN_STRING) {
        beize_string_free(&token->string);
    }
    beize_token_init(token);
}

void beize_lexer_init(beize_lexer* lexer, const uint8_t* source, size_t length) {
    lexer->source = source;
    lexer->length = length;
    lexer->offset = 0;
    lexer->line = 1;
    lexer->column = 1;
}

static beize_cursor lexer_cursor(const beize_lexer* lexer) {
    beize_cursor cursor;
    cursor.offset = lexer->offset;
    cursor.line = lexer->line;
    cursor.column = lexer->column;
    return cursor;
}

static int lexer_peek(const beize_lexer* lexer, size_t ahead) {
    if (lexer == NULL || lexer->source == NULL) {
        return -1;
    }
    if (lexer->offset >= lexer->length) {
        return -1;
    }
    if (ahead >= lexer->length - lexer->offset) {
        return -1;
    }
    return (int)lexer->source[lexer->offset + ahead];
}

static uint8_t lexer_advance(beize_lexer* lexer) {
    if (lexer->offset >= lexer->length) {
        return 0;
    }
    uint8_t byte = lexer->source[lexer->offset];
    lexer->offset++;
    if (byte == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    return byte;
}

static bool is_digit(int c) {
    return c >= '0' && c <= '9';
}

static bool is_alpha(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool is_ident_start(int c) {
    return is_alpha(c) || c == '_';
}

static bool is_ident_continue(int c) {
    return is_alpha(c) || is_digit(c) || c == '_';
}

static bool is_hex_digit(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int hex_value(int c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return c - 'A' + 10;
}

static beize_token lexer_make_token(beize_lexer* lexer, beize_token_type type, beize_cursor start) {
    beize_token token;
    beize_token_init(&token);
    token.type = type;
    token.span.start = start;
    token.span.end = lexer_cursor(lexer);
    return token;
}

static beize_token lexer_make_illegal(beize_lexer* lexer, beize_cursor start, const char* message) {
    beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_ILLEGAL, start);
    token.error = message;
    return token;
}

static void lexer_skip_whitespace_and_comments(beize_lexer* lexer) {
    for (;;) {
        int c = lexer_peek(lexer, 0);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
            lexer_advance(lexer);
            continue;
        }
        if (c == '#') {
            for (;;) {
                int comment_byte = lexer_peek(lexer, 0);
                if (comment_byte == -1 || comment_byte == '\n') {
                    break;
                }
                lexer_advance(lexer);
            }
            continue;
        }
        break;
    }
}

static bool lexer_slice_equals(const beize_lexer* lexer, size_t start, size_t end, const char* text, size_t text_length) {
    if (end - start != text_length) {
        return false;
    }
    for (size_t i = 0; i < text_length; i++) {
        if (lexer->source[start + i] != (uint8_t)text[i]) {
            return false;
        }
    }
    return true;
}

static beize_token lexer_scan_identifier(beize_lexer* lexer, beize_cursor start) {
    while (is_ident_continue(lexer_peek(lexer, 0))) {
        lexer_advance(lexer);
    }
    size_t start_offset = start.offset;
    size_t end_offset = lexer->offset;
    if (lexer_slice_equals(lexer, start_offset, end_offset, "true", 4)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_TRUE, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "false", 5)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_FALSE, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "null", 4)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_NULL, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "print", 5)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_PRINT, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "if", 2)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_IF, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "else", 4)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_ELSE, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "while", 5)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_WHILE, start);
    }
    const char* reserved[] = {
        "return", "break", "continue", "try", "catch", "throw",
        "import", "as", "when", "match", "for", "async", "await",
        "only", "is", "static",
    };
    for (size_t i = 0; i < sizeof(reserved) / sizeof(reserved[0]); i++) {
        const char* word = reserved[i];
        size_t word_length = 0;
        while (word[word_length] != '\0') {
            word_length++;
        }
        if (lexer_slice_equals(lexer, start_offset, end_offset, word, word_length)) {
            return lexer_make_illegal(lexer, start, "reserved keyword is not supported");
        }
    }
    return lexer_make_token(lexer, BEIZE_TOKEN_IDENTIFIER, start);
}

static void lexer_consume_number_tail(beize_lexer* lexer) {
    for (;;) {
        int c = lexer_peek(lexer, 0);
        if (c == -1) {
            break;
        }
        if (!is_ident_continue(c) && c != '.') {
            break;
        }
        lexer_advance(lexer);
    }
}

#define BEIZE_BIGINT_LIMBS 160

typedef struct {
    uint32_t limbs[BEIZE_BIGINT_LIMBS];
    size_t length;
} beize_bigint;

typedef struct {
    beize_bigint scratch[3];
} beize_bigint_workspace;

static void beize_bigint_zero(beize_bigint* value) {
    value->length = 0;
}

static void beize_bigint_set_u32(beize_bigint* value, uint32_t number) {
    if (number == 0) {
        value->length = 0;
        return;
    }
    value->limbs[0] = number;
    value->length = 1;
}

static void beize_bigint_copy(beize_bigint* destination, const beize_bigint* source) {
    if (destination == source) {
        return;
    }
    destination->length = source->length;
    for (size_t i = 0; i < source->length; i++) {
        destination->limbs[i] = source->limbs[i];
    }
}

static void beize_bigint_normalize(beize_bigint* value) {
    while (value->length > 0 && value->limbs[value->length - 1] == 0) {
        value->length--;
    }
}

static int beize_bigint_compare(const beize_bigint* left, const beize_bigint* right) {
    if (left->length != right->length) {
        return left->length < right->length ? -1 : 1;
    }
    for (size_t i = left->length; i > 0; i--) {
        uint32_t left_limb = left->limbs[i - 1];
        uint32_t right_limb = right->limbs[i - 1];
        if (left_limb != right_limb) {
            return left_limb < right_limb ? -1 : 1;
        }
    }
    return 0;
}

static bool beize_bigint_mul_small(beize_bigint* value, uint32_t multiplier) {
    if (multiplier == 0) {
        value->length = 0;
        return true;
    }
    if (value->length == 0) {
        return true;
    }
    uint64_t carry = 0;
    for (size_t i = 0; i < value->length; i++) {
        uint64_t product = (uint64_t)value->limbs[i] * (uint64_t)multiplier + carry;
        value->limbs[i] = (uint32_t)product;
        carry = product >> 32;
    }
    if (carry != 0) {
        if (value->length >= BEIZE_BIGINT_LIMBS) {
            return false;
        }
        value->limbs[value->length] = (uint32_t)carry;
        value->length++;
    }
    return true;
}

static bool beize_bigint_add_small(beize_bigint* value, uint32_t addend) {
    uint64_t carry = addend;
    size_t i = 0;
    while (carry != 0 && i < value->length) {
        uint64_t sum = (uint64_t)value->limbs[i] + carry;
        value->limbs[i] = (uint32_t)sum;
        carry = sum >> 32;
        i++;
    }
    if (carry != 0) {
        if (value->length >= BEIZE_BIGINT_LIMBS) {
            return false;
        }
        value->limbs[value->length] = (uint32_t)carry;
        value->length++;
    }
    return true;
}

static bool beize_bigint_mul_small_add(beize_bigint* value, uint32_t multiplier, uint32_t addend) {
    if (!beize_bigint_mul_small(value, multiplier)) {
        return false;
    }
    return beize_bigint_add_small(value, addend);
}

static void beize_bigint_sub_inplace(beize_bigint* left, const beize_bigint* right) {
    uint64_t borrow = 0;
    for (size_t i = 0; i < left->length; i++) {
        uint64_t left_limb = (uint64_t)left->limbs[i];
        uint64_t right_limb = i < right->length ? (uint64_t)right->limbs[i] : 0;
        uint64_t subtrahend = right_limb + borrow;
        if (left_limb < subtrahend) {
            left->limbs[i] = (uint32_t)(left_limb + ((uint64_t)1 << 32) - subtrahend);
            borrow = 1;
        } else {
            left->limbs[i] = (uint32_t)(left_limb - subtrahend);
            borrow = 0;
        }
    }
    beize_bigint_normalize(left);
}

static bool beize_bigint_shift_left(beize_bigint* value, size_t bits) {
    if (value->length == 0 || bits == 0) {
        return true;
    }
    if (bits > (size_t)BEIZE_BIGINT_LIMBS * 32) {
        return false;
    }
    size_t limb_shift = bits / 32;
    size_t bit_shift = bits % 32;
    size_t extra = bit_shift != 0 ? 1 : 0;
    if (limb_shift > BEIZE_BIGINT_LIMBS - extra) {
        return false;
    }
    if (value->length > BEIZE_BIGINT_LIMBS - limb_shift - extra) {
        return false;
    }
    size_t old_length = value->length;
    size_t new_length = old_length + limb_shift + extra;
    if (bit_shift == 0) {
        for (size_t i = old_length; i > 0; i--) {
            value->limbs[i - 1 + limb_shift] = value->limbs[i - 1];
        }
        for (size_t i = 0; i < limb_shift; i++) {
            value->limbs[i] = 0;
        }
    } else {
        for (size_t i = new_length; i > 0; i--) {
            size_t index = i - 1;
            uint32_t result = 0;
            if (index >= limb_shift) {
                size_t source_index = index - limb_shift;
                if (source_index < old_length) {
                    result |= (uint32_t)(((uint64_t)value->limbs[source_index]) << bit_shift);
                }
                if (source_index > 0 && source_index - 1 < old_length) {
                    result |= (uint32_t)(((uint64_t)value->limbs[source_index - 1]) >> (32 - bit_shift));
                }
            }
            value->limbs[index] = result;
        }
    }
    value->length = new_length;
    beize_bigint_normalize(value);
    return true;
}

static size_t beize_bigint_bit_length(const beize_bigint* value) {
    if (value->length == 0) {
        return 0;
    }
    size_t bits = (value->length - 1) * 32;
    uint32_t top = value->limbs[value->length - 1];
    while (top != 0) {
        bits++;
        top >>= 1;
    }
    return bits;
}

static int beize_bigint_compare_scaled(const beize_bigint* left, const beize_bigint* right, int64_t shift, beize_bigint* scratch) {
    if (shift >= 0) {
        beize_bigint_copy(scratch, right);
        if (!beize_bigint_shift_left(scratch, (size_t)shift)) {
            return -1;
        }
        return beize_bigint_compare(left, scratch);
    }
    beize_bigint_copy(scratch, left);
    if (!beize_bigint_shift_left(scratch, (size_t)(-shift))) {
        return 1;
    }
    return beize_bigint_compare(scratch, right);
}

static void beize_bigint_divide_bits(beize_bigint* remainder, const beize_bigint* divisor, int highest_bit, uint64_t* quotient, beize_bigint* scratch) {
    *quotient = 0;
    for (int bit = highest_bit; bit >= 0; bit--) {
        beize_bigint_copy(scratch, divisor);
        if (!beize_bigint_shift_left(scratch, (size_t)bit)) {
            continue;
        }
        if (beize_bigint_compare(remainder, scratch) >= 0) {
            beize_bigint_sub_inplace(remainder, scratch);
            *quotient |= ((uint64_t)1 << bit);
        }
    }
}

static double beize_double_from_bits(uint64_t bits) {
    union {
        uint64_t bits;
        double value;
    } converter;
    converter.bits = bits;
    return converter.value;
}

static bool beize_bigint_to_double(beize_bigint_workspace* workspace, double* result) {
    beize_bigint* numerator = &workspace->scratch[0];
    beize_bigint* denominator = &workspace->scratch[1];
    beize_bigint* scratch = &workspace->scratch[2];
    if (numerator->length == 0) {
        *result = 0.0;
        return true;
    }
    size_t numerator_bits = beize_bigint_bit_length(numerator);
    size_t denominator_bits = beize_bigint_bit_length(denominator);
    int64_t exponent = (int64_t)numerator_bits - (int64_t)denominator_bits;
    if (beize_bigint_compare_scaled(numerator, denominator, exponent, scratch) < 0) {
        exponent--;
    }
    if (exponent > 1023) {
        *result = beize_double_from_bits(0x7FF0000000000000ULL);
        return true;
    }
    if (exponent < -1022) {
        if (!beize_bigint_shift_left(numerator, 1074)) {
            return false;
        }
        uint64_t quotient = 0;
        beize_bigint_divide_bits(numerator, denominator, 51, &quotient, scratch);
        if (!beize_bigint_shift_left(numerator, 1)) {
            return false;
        }
        int comparison = beize_bigint_compare(numerator, denominator);
        if (comparison > 0 || (comparison == 0 && (quotient & 1u) != 0)) {
            quotient++;
        }
        if (quotient > ((uint64_t)1 << 52)) {
            return false;
        }
        *result = beize_double_from_bits(quotient);
        return true;
    }
    int64_t shift = 52 - exponent;
    if (shift >= 0) {
        if (!beize_bigint_shift_left(numerator, (size_t)shift)) {
            return false;
        }
    } else {
        if (!beize_bigint_shift_left(denominator, (size_t)(-shift))) {
            return false;
        }
    }
    uint64_t quotient = 0;
    beize_bigint_divide_bits(numerator, denominator, 52, &quotient, scratch);
    if (!beize_bigint_shift_left(numerator, 1)) {
        return false;
    }
    int comparison = beize_bigint_compare(numerator, denominator);
    if (comparison > 0 || (comparison == 0 && (quotient & 1u) != 0)) {
        quotient++;
    }
    if (quotient == ((uint64_t)1 << 53)) {
        quotient >>= 1;
        exponent++;
    }
    if (exponent > 1023) {
        *result = beize_double_from_bits(0x7FF0000000000000ULL);
        return true;
    }
    uint64_t exponent_bits = (uint64_t)(exponent + 1023);
    uint64_t fraction_bits = quotient & (((uint64_t)1 << 52) - 1);
    *result = beize_double_from_bits((exponent_bits << 52) | fraction_bits);
    return true;
}

static beize_token lexer_number_error(beize_lexer* lexer, beize_cursor start, beize_bigint_workspace* workspace, const char* message) {
    free(workspace);
    return lexer_make_illegal(lexer, start, message);
}

static beize_token lexer_scan_hex_number(beize_lexer* lexer, beize_cursor start, size_t digits_start, size_t digits_end) {
    beize_bigint_workspace* workspace = (beize_bigint_workspace*)malloc(sizeof(beize_bigint_workspace));
    if (workspace == NULL) {
        return lexer_make_illegal(lexer, start, "out of memory");
    }
    beize_bigint* value = &workspace->scratch[0];
    beize_bigint_zero(value);
    for (size_t i = digits_start; i < digits_end; i++) {
        if (!beize_bigint_mul_small_add(value, 16, (uint32_t)hex_value(lexer->source[i]))) {
            return lexer_number_error(lexer, start, workspace, "number literal too long");
        }
    }
    beize_bigint_set_u32(&workspace->scratch[1], 1);
    double number = 0.0;
    if (!beize_bigint_to_double(workspace, &number)) {
        return lexer_number_error(lexer, start, workspace, "number literal too long");
    }
    free(workspace);
    beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_NUMBER, start);
    token.number = number;
    return token;
}

static beize_token lexer_scan_decimal_number(beize_lexer* lexer, beize_cursor start, size_t mantissa_end, size_t fraction_digits, int64_t exponent_value) {
    beize_bigint_workspace* workspace = (beize_bigint_workspace*)malloc(sizeof(beize_bigint_workspace));
    if (workspace == NULL) {
        return lexer_make_illegal(lexer, start, "out of memory");
    }
    beize_bigint* significand = &workspace->scratch[0];
    beize_bigint* denominator = &workspace->scratch[1];
    beize_bigint_zero(significand);
    bool started = false;
    size_t significant_digits = 0;
    for (size_t i = start.offset; i < mantissa_end; i++) {
        uint8_t byte = lexer->source[i];
        if (byte == '.') {
            continue;
        }
        uint32_t digit = (uint32_t)(byte - '0');
        if (!started) {
            if (digit == 0) {
                continue;
            }
            started = true;
        }
        significant_digits++;
        if (!beize_bigint_mul_small_add(significand, 10, digit)) {
            return lexer_number_error(lexer, start, workspace, "number literal too long");
        }
    }
    if (!started) {
        free(workspace);
        beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_NUMBER, start);
        token.number = 0.0;
        return token;
    }

    int64_t adjusted_exponent = exponent_value - (int64_t)fraction_digits;
    int64_t magnitude = adjusted_exponent + (int64_t)significant_digits;
    if (magnitude > 309) {
        free(workspace);
        beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_NUMBER, start);
        token.number = beize_double_from_bits(0x7FF0000000000000ULL);
        return token;
    }
    if (magnitude <= -324) {
        free(workspace);
        beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_NUMBER, start);
        token.number = 0.0;
        return token;
    }
    beize_bigint_set_u32(denominator, 1);
    if (adjusted_exponent >= 0) {
        for (int64_t i = 0; i < adjusted_exponent; i++) {
            if (!beize_bigint_mul_small(significand, 10)) {
                return lexer_number_error(lexer, start, workspace, "number literal too long");
            }
        }
    } else {
        for (int64_t i = 0; i < -adjusted_exponent; i++) {
            if (!beize_bigint_mul_small(denominator, 10)) {
                return lexer_number_error(lexer, start, workspace, "number literal too long");
            }
        }
    }
    double number = 0.0;
    if (!beize_bigint_to_double(workspace, &number)) {
        return lexer_number_error(lexer, start, workspace, "number literal too long");
    }
    free(workspace);
    beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_NUMBER, start);
    token.number = number;
    return token;
}

static beize_token lexer_scan_number(beize_lexer* lexer, beize_cursor start) {
    if (lexer_peek(lexer, 0) == '0' && (lexer_peek(lexer, 1) == 'x' || lexer_peek(lexer, 1) == 'X')) {
        lexer_advance(lexer);
        lexer_advance(lexer);
        size_t digits_start = lexer->offset;
        while (is_hex_digit(lexer_peek(lexer, 0))) {
            lexer_advance(lexer);
        }
        size_t digits_end = lexer->offset;
        if (digits_end == digits_start) {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid hexadecimal literal");
        }
        int next = lexer_peek(lexer, 0);
        if (is_ident_continue(next) || next == '.') {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid hexadecimal literal");
        }
        if (lexer->offset - start.offset > BEIZE_MAX_NUMBER_LITERAL_LENGTH) {
            return lexer_make_illegal(lexer, start, "number literal too long");
        }
        return lexer_scan_hex_number(lexer, start, digits_start, digits_end);
    }

    while (is_digit(lexer_peek(lexer, 0))) {
        lexer_advance(lexer);
    }
    size_t fraction_digits = 0;
    if (lexer_peek(lexer, 0) == '.') {
        lexer_advance(lexer);
        if (!is_digit(lexer_peek(lexer, 0))) {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid number literal");
        }
        while (is_digit(lexer_peek(lexer, 0))) {
            fraction_digits++;
            lexer_advance(lexer);
        }
    }
    size_t mantissa_end = lexer->offset;
    int64_t exponent_value = 0;
    int exponent_sign = 1;
    if (lexer_peek(lexer, 0) == 'e' || lexer_peek(lexer, 0) == 'E') {
        lexer_advance(lexer);
        if (lexer_peek(lexer, 0) == '+') {
            lexer_advance(lexer);
        } else if (lexer_peek(lexer, 0) == '-') {
            exponent_sign = -1;
            lexer_advance(lexer);
        }
        if (!is_digit(lexer_peek(lexer, 0))) {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid exponent in number");
        }
        int64_t exponent_abs = 0;
        while (is_digit(lexer_peek(lexer, 0))) {
            int digit = lexer_peek(lexer, 0) - '0';
            if (exponent_abs < 1000000) {
                exponent_abs = exponent_abs * 10 + digit;
                if (exponent_abs > 1000000) {
                    exponent_abs = 1000000;
                }
            }
            lexer_advance(lexer);
        }
        exponent_value = exponent_sign < 0 ? -exponent_abs : exponent_abs;
    }
    int next = lexer_peek(lexer, 0);
    if (is_ident_continue(next) || next == '.') {
        lexer_consume_number_tail(lexer);
        return lexer_make_illegal(lexer, start, "invalid number literal");
    }
    if (lexer->offset - start.offset > BEIZE_MAX_NUMBER_LITERAL_LENGTH) {
        return lexer_make_illegal(lexer, start, "number literal too long");
    }
    return lexer_scan_decimal_number(lexer, start, mantissa_end, fraction_digits, exponent_value);
}

static beize_token lexer_string_error(beize_lexer* lexer, beize_cursor start, beize_string_builder* builder, const char* message) {
    beize_string_builder_free(builder);
    return lexer_make_illegal(lexer, start, message);
}

static beize_token lexer_scan_string(beize_lexer* lexer, beize_cursor start, uint8_t quote, bool raw) {
    beize_string_builder builder;
    beize_string_builder_init(&builder);

    for (;;) {
        int c = lexer_peek(lexer, 0);
        if (c == -1) {
            return lexer_string_error(lexer, start, &builder, raw ? "unterminated raw string literal" : "unterminated string literal");
        }
        if (c == (int)quote) {
            lexer_advance(lexer);
            beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_STRING, start);
            if (beize_string_builder_finish(&builder, &token.string) != 0) {
                beize_string_builder_free(&builder);
                token.type = BEIZE_TOKEN_ILLEGAL;
                token.error = "out of memory";
                return token;
            }
            return token;
        }
        if (raw) {
            lexer_advance(lexer);
            if (beize_string_builder_append_byte(&builder, (uint8_t)c) != 0) {
                return lexer_string_error(lexer, start, &builder, "out of memory");
            }
            continue;
        }
        if (c != '\\') {
            lexer_advance(lexer);
            if (beize_string_builder_append_byte(&builder, (uint8_t)c) != 0) {
                return lexer_string_error(lexer, start, &builder, "out of memory");
            }
            continue;
        }

        lexer_advance(lexer);
        int escape = lexer_peek(lexer, 0);
        if (escape == -1) {
            return lexer_string_error(lexer, start, &builder, "unterminated string literal");
        }
        switch (escape) {
            case '\\':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\\') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '\'':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\'') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '"':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '"') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '`':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '`') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 't':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\t') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'r':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\r') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'n':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\n') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'f':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\f') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'b':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\b') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'v':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\v') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '0':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, 0x00) != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'x': {
                lexer_advance(lexer);
                int high = lexer_peek(lexer, 0);
                int low = lexer_peek(lexer, 1);
                if (!is_hex_digit(high) || !is_hex_digit(low)) {
                    return lexer_string_error(lexer, start, &builder, "invalid \\x escape sequence");
                }
                lexer_advance(lexer);
                lexer_advance(lexer);
                uint8_t byte = (uint8_t)((hex_value(high) << 4) | hex_value(low));
                if (beize_string_builder_append_byte(&builder, byte) != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            }
            case 'u': {
                lexer_advance(lexer);
                int h0 = lexer_peek(lexer, 0);
                int h1 = lexer_peek(lexer, 1);
                int h2 = lexer_peek(lexer, 2);
                int h3 = lexer_peek(lexer, 3);
                if (!is_hex_digit(h0) || !is_hex_digit(h1) || !is_hex_digit(h2) || !is_hex_digit(h3)) {
                    return lexer_string_error(lexer, start, &builder, "invalid \\u escape sequence");
                }
                uint32_t code_point = ((uint32_t)hex_value(h0) << 12) | ((uint32_t)hex_value(h1) << 8) | ((uint32_t)hex_value(h2) << 4) | (uint32_t)hex_value(h3);
                lexer_advance(lexer);
                lexer_advance(lexer);
                lexer_advance(lexer);
                lexer_advance(lexer);
                if (code_point >= 0xD800 && code_point <= 0xDFFF) {
                    return lexer_string_error(lexer, start, &builder, "invalid unicode escape sequence");
                }
                if (code_point <= 0x7F) {
                    if (beize_string_builder_append_byte(&builder, (uint8_t)code_point) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                } else if (code_point <= 0x7FF) {
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0xC0 | (code_point >> 6))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0x80 | (code_point & 0x3F))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                } else {
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0xE0 | (code_point >> 12))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0x80 | ((code_point >> 6) & 0x3F))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0x80 | (code_point & 0x3F))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                }
                break;
            }
            default:
                return lexer_string_error(lexer, start, &builder, "unknown escape sequence");
        }
    }
}

beize_token beize_lexer_next_token(beize_lexer* lexer) {
    lexer_skip_whitespace_and_comments(lexer);
    beize_cursor start = lexer_cursor(lexer);
    int c = lexer_peek(lexer, 0);
    if (c == -1) {
        return lexer_make_token(lexer, BEIZE_TOKEN_EOF, start);
    }
    if (is_digit(c)) {
        return lexer_scan_number(lexer, start);
    }
    if (is_ident_start(c)) {
        if (c == 'r') {
            int next = lexer_peek(lexer, 1);
            if (next == '\'' || next == '"' || next == '`') {
                lexer_advance(lexer);
                uint8_t quote = lexer_advance(lexer);
                return lexer_scan_string(lexer, start, quote, true);
            }
        }
        return lexer_scan_identifier(lexer, start);
    }
    switch (c) {
        case '\'':
        case '"':
        case '`': {
            uint8_t quote = lexer_advance(lexer);
            return lexer_scan_string(lexer, start, quote, false);
        }
        case '(':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_LEFT_PAREN, start);
        case ')':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_RIGHT_PAREN, start);
        case '{':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_LEFT_BRACE, start);
        case '}':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_RIGHT_BRACE, start);
        case ';':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_SEMICOLON, start);
        case '+':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_PLUS, start);
        case '-':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_MINUS, start);
        case '*':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_STAR, start);
        case '/':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_SLASH, start);
        case '!':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_BANG_EQUAL, start);
            }
            return lexer_make_token(lexer, BEIZE_TOKEN_BANG, start);
        case '=':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_EQUAL_EQUAL, start);
            }
            return lexer_make_token(lexer, BEIZE_TOKEN_EQUAL, start);
        case ':':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_COLON_EQUAL, start);
            }
            return lexer_make_illegal(lexer, start, "unexpected character");
        case '<':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_LESS_EQUAL, start);
            }
            return lexer_make_token(lexer, BEIZE_TOKEN_LESS, start);
        case '>':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_GREATER_EQUAL, start);
            }
            return lexer_make_token(lexer, BEIZE_TOKEN_GREATER, start);
        default:
            lexer_advance(lexer);
            return lexer_make_illegal(lexer, start, "unexpected character");
    }
}
