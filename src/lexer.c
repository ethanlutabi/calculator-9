/*
 * lexer.c  —  Lexer implementation
 *
 * Reads a raw input string character by character and produces tokens.
 * The parser calls lexer_next_token() repeatedly until TOKEN_EOF.
 *
 * Key design choices:
 *   - The lexer is LAZY: it only scans as far as it needs to for each token.
 *   - It skips whitespace automatically before every token.
 *   - It uses a one-character lookahead (peek()) for decimal points.
 */

#include "lexer.h"

/* ─────────────────────────────────────────────────────────────────────────
 * advance — move the lexer one character forward in the input
 *
 * Updates both position (the index) and current_char (the character there).
 * When we step past the end of the string, current_char becomes '\0' so
 * every other function can safely check for end-of-input.
 * ───────────────────────────────────────────────────────────────────────── */
static void advance(Lexer *lexer) {
    if (lexer->position < lexer->length) {
        lexer->position++;
        /* Set current_char to the new position's character, or '\0' if done */
        lexer->current_char = (lexer->position < lexer->length)
                              ? lexer->input[lexer->position]
                              : '\0';
    } else {
        lexer->current_char = '\0';
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * peek — look at the NEXT character without consuming the current one
 *
 * Used to decide whether a '.' after digits is a decimal point (e.g. 3.14)
 * or something else (e.g. "3.").  We need to see one character ahead
 * without moving the lexer forward.
 * ───────────────────────────────────────────────────────────────────────── */
static char peek(Lexer *lexer) {
    if (lexer->position + 1 < lexer->length) {
        return lexer->input[lexer->position + 1];
    }
    return '\0'; /* No next character */
}

/* ─────────────────────────────────────────────────────────────────────────
 * skip_whitespace — advance past spaces, tabs, newlines
 *
 * Called at the start of lexer_next_token() so the parser never sees
 * whitespace tokens.  We simply advance until current_char is not a
 * whitespace character.
 * ───────────────────────────────────────────────────────────────────────── */
static void skip_whitespace(Lexer *lexer) {
    while (lexer->current_char != '\0' && isspace(lexer->current_char)) {
        advance(lexer);
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * read_number — scan an integer or floating-point literal
 *
 * Called when current_char is a digit.  Reads all following digits,
 * then optionally a '.' followed by more digits.
 *
 * Examples:
 *   Input "42+"   → TOKEN_INT(42),  lexer stops at '+'
 *   Input "3.14"  → TOKEN_FLOAT(3.14), lexer stops at end
 *   Input "3."    → TOKEN_ERROR  (decimal point not followed by digit)
 * ───────────────────────────────────────────────────────────────────────── */
static Token read_number(Lexer *lexer) {
    Token token;
    token.position = lexer->position; /* Remember where this number started */

    char buffer[256]; /* Accumulate the digit characters here */
    int  idx = 0;
    int  has_decimal = 0; /* Did we see a '.' in this number? */

    /* Read the integer part (digits before any decimal point) */
    while (lexer->current_char != '\0' && isdigit(lexer->current_char)) {
        if (idx < 255) buffer[idx++] = lexer->current_char;
        advance(lexer);
    }

    /* Check for a decimal point — only valid if followed immediately by a digit */
    if (lexer->current_char == '.') {
        if (isdigit(peek(lexer))) {
            /* It is a valid decimal point — include it and read fractional digits */
            has_decimal = 1;
            buffer[idx++] = '.';
            advance(lexer); /* consume the '.' */

            while (lexer->current_char != '\0' && isdigit(lexer->current_char)) {
                if (idx < 255) buffer[idx++] = lexer->current_char;
                advance(lexer);
            }
        } else {
            /* "3." with nothing after — that is a lexer error */
            token.type = TOKEN_ERROR;
            snprintf(token.error_msg, sizeof(token.error_msg),
                     "Invalid number: decimal point must be followed by digits");
            return token;
        }
    }

    buffer[idx] = '\0'; /* null-terminate the accumulated characters */

    /* Convert the accumulated string to the appropriate numeric type */
    if (has_decimal) {
        token.type              = TOKEN_FLOAT;
        token.value.float_value = atof(buffer);
    } else {
        token.type            = TOKEN_INT;
        token.value.int_value = atoi(buffer);
    }

    return token;
}

/* ─────────────────────────────────────────────────────────────────────────
 * read_identifier — scan a name (variable or function)
 *
 * Called when current_char is a letter or underscore.
 * An identifier is: [a-zA-Z_][a-zA-Z0-9_]*
 *
 * Examples:
 *   "sqrt(" → TOKEN_IDENTIFIER("sqrt"),  lexer stops at '('
 *   "x"     → TOKEN_IDENTIFIER("x")
 *   "my_var"→ TOKEN_IDENTIFIER("my_var")
 *
 * Identifiers longer than 31 characters are silently truncated because
 * the buffer is 32 bytes (31 chars + null terminator).
 * ───────────────────────────────────────────────────────────────────────── */
static Token read_identifier(Lexer *lexer) {
    Token token;
    token.position = lexer->position;

    char buffer[32];
    int  idx = 0;

    /* Read alphanumeric characters and underscores */
    while (lexer->current_char != '\0' &&
           (isalnum(lexer->current_char) || lexer->current_char == '_')) {
        if (idx < 31) buffer[idx++] = lexer->current_char; /* truncate silently past 31 */
        advance(lexer);
    }

    buffer[idx] = '\0';

    /* Store the name in the token's identifier field */
    token.type = TOKEN_IDENTIFIER;
    strncpy(token.value.identifier, buffer, sizeof(token.value.identifier) - 1);
    token.value.identifier[sizeof(token.value.identifier) - 1] = '\0';

    return token;
}

/* ─────────────────────────────────────────────────────────────────────────
 * lexer_init — prepare the lexer to scan a new input string
 * ───────────────────────────────────────────────────────────────────────── */
void lexer_init(Lexer *lexer, const char *input) {
    lexer->input        = input;
    lexer->position     = 0;
    lexer->length       = strlen(input);
    /* Set current_char to the very first character of the input */
    lexer->current_char = (lexer->length > 0) ? input[0] : '\0';
}

/* ─────────────────────────────────────────────────────────────────────────
 * lexer_next_token — return the next token from the input
 *
 * This is the only function the parser calls.  It:
 *   1. Skips whitespace.
 *   2. Checks for end-of-input.
 *   3. Delegates to read_number or read_identifier for multi-char tokens.
 *   4. Handles single-character tokens with a switch statement.
 *   5. Returns TOKEN_ERROR for unrecognised characters.
 * ───────────────────────────────────────────────────────────────────────── */
Token lexer_next_token(Lexer *lexer) {
    Token token;

    skip_whitespace(lexer);

    /* Record where this token begins (for error messages) */
    token.position = lexer->position;

    /* ── End of input ──────────────────────────────────────────────────── */
    if (lexer->current_char == '\0') {
        token.type = TOKEN_EOF;
        return token;
    }

    /* ── Number literal ────────────────────────────────────────────────── */
    if (isdigit(lexer->current_char)) {
        return read_number(lexer);
    }

    /* ── Identifier (variable name or function name) ──────────────────── */
    if (isalpha(lexer->current_char) || lexer->current_char == '_') {
        return read_identifier(lexer);
    }

    /* ── Single-character tokens ───────────────────────────────────────── */
    /*
     * For each operator/punctuation, set the token type and advance past
     * the character.  Then return the token immediately.
     */
    switch (lexer->current_char) {
        case '+': token.type = TOKEN_PLUS;     advance(lexer); return token;
        case '-': token.type = TOKEN_MINUS;    advance(lexer); return token;
        case '*': token.type = TOKEN_MULTIPLY; advance(lexer); return token;
        case '/': token.type = TOKEN_DIVIDE;   advance(lexer); return token;
        case '%': token.type = TOKEN_MODULO;   advance(lexer); return token;
        case '^': token.type = TOKEN_POWER;    advance(lexer); return token;
        case '(': token.type = TOKEN_LPAREN;   advance(lexer); return token;
        case ')': token.type = TOKEN_RPAREN;   advance(lexer); return token;
        case ',': token.type = TOKEN_COMMA;    advance(lexer); return token;
        case '=': token.type = TOKEN_ASSIGN;   advance(lexer); return token;

        default:
            /* Unrecognised character — produce an error token */
            token.type = TOKEN_ERROR;
            snprintf(token.error_msg, sizeof(token.error_msg),
                     "Unexpected character '%c' at position %zu",
                     lexer->current_char, lexer->position);
            advance(lexer); /* Skip it so we can continue scanning */
            return token;
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * token_type_to_string — map a TokenType to a short printable name
 * ───────────────────────────────────────────────────────────────────────── */
const char* token_type_to_string(TokenType type) {
    switch (type) {
        case TOKEN_INT:        return "INT";
        case TOKEN_FLOAT:      return "FLOAT";
        case TOKEN_PLUS:       return "PLUS";
        case TOKEN_MINUS:      return "MINUS";
        case TOKEN_MULTIPLY:   return "MULTIPLY";
        case TOKEN_DIVIDE:     return "DIVIDE";
        case TOKEN_MODULO:     return "MODULO";
        case TOKEN_POWER:      return "POWER";
        case TOKEN_LPAREN:     return "LPAREN";
        case TOKEN_RPAREN:     return "RPAREN";
        case TOKEN_COMMA:      return "COMMA";
        case TOKEN_ASSIGN:     return "ASSIGN";
        case TOKEN_IDENTIFIER: return "IDENTIFIER";
        case TOKEN_EOF:        return "EOF";
        case TOKEN_ERROR:      return "ERROR";
        default:               return "UNKNOWN";
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * print_token — print a token in human-readable form (for debugging)
 * ───────────────────────────────────────────────────────────────────────── */
void print_token(const Token *token) {
    printf("Token(%-12s", token_type_to_string(token->type));

    /* Print the value only for tokens that carry one */
    switch (token->type) {
        case TOKEN_INT:
            printf(", value=%d", token->value.int_value);
            break;
        case TOKEN_FLOAT:
            printf(", value=%.6f", token->value.float_value);
            break;
        case TOKEN_IDENTIFIER:
            printf(", name=\"%s\"", token->value.identifier);
            break;
        case TOKEN_ERROR:
            printf(", error=\"%s\"", token->error_msg);
            break;
        default:
            break; /* No value field for operators, punctuation, EOF */
    }

    printf(", pos=%zu)\n", token->position);
}
