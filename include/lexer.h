/*
 * lexer.h  —  Lexer (tokeniser) for the calculator
 *
 * =========================================================================
 * WHAT IS A LEXER?
 * =========================================================================
 *
 * The LEXER (also called a "tokeniser" or "scanner") is the very first
 * stage of the compiler pipeline.  Its job is to read raw characters from
 * the input string and group them into meaningful units called TOKENS.
 *
 * Think of it like reading a sentence:
 *   "The cat sat."
 * A human naturally breaks this into words: ["The", "cat", "sat", "."]
 * The lexer does the same thing for mathematical expressions:
 *   "3.14 + sqrt(x)"
 *   → [FLOAT(3.14), PLUS, IDENTIFIER("sqrt"), LPAREN, IDENTIFIER("x"), RPAREN]
 *
 * =========================================================================
 * WHY DO WE NEED A LEXER?
 * =========================================================================
 *
 * The parser (next stage) works much better when it deals with tokens
 * rather than individual characters.  It is much easier to write rules
 * like "an expression is a number followed by an operator followed by
 * a number" when you are working with tokens, not "123" as individual
 * digits '1', '2', '3'.
 *
 * =========================================================================
 * WHERE IT FITS IN THE PIPELINE
 * =========================================================================
 *
 *   Input string
 *     └─► LEXER  →  stream of Token values   ← THIS FILE
 *           └─► Parser  →  AST
 *                 └─► Semantic Analyser  →  validated AST
 *                           └─► IR Compiler  →  IR instructions
 *                                     └─► VM  →  result
 *
 * =========================================================================
 * HOW THE LEXER WORKS
 * =========================================================================
 *
 * The lexer keeps track of:
 *   - Its current position in the input string
 *   - The character at that position (current_char)
 *
 * Each call to lexer_next_token() reads characters until it can return
 * one complete token, then stops.  The parser calls this repeatedly
 * until it gets TOKEN_EOF.
 *
 * Example — scanning "12 + 3.5":
 *   Call 1: reads '1','2'              → TOKEN_INT(12)
 *   Call 2: skips ' ', reads '+'       → TOKEN_PLUS
 *   Call 3: skips ' ', reads '3','.','5' → TOKEN_FLOAT(3.5)
 *   Call 4: reads '\0' (end)            → TOKEN_EOF
 */

#ifndef LEXER_H
#define LEXER_H

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>

/* =========================================================================
 * TokenType  —  every kind of token our lexer can produce
 * =========================================================================
 *
 * Each constant represents one "category" of input.
 * The parser uses these to decide what rule applies.
 */
typedef enum {
    /* ── Literal values ───────────────────────────────────────────────── */
    TOKEN_INT,        /* An integer literal:       42, 100, 0             */
    TOKEN_FLOAT,      /* A floating-point literal: 3.14, 0.5, 1.0        */

    /* ── Arithmetic operators ─────────────────────────────────────────── */
    TOKEN_PLUS,       /* +                                                 */
    TOKEN_MINUS,      /* -                                                 */
    TOKEN_MULTIPLY,   /* *                                                 */
    TOKEN_DIVIDE,     /* /                                                 */
    TOKEN_MODULO,     /* %                                                 */
    TOKEN_POWER,      /* ^                                                 */

    /* ── Grouping and separators ──────────────────────────────────────── */
    TOKEN_LPAREN,     /* (                                                 */
    TOKEN_RPAREN,     /* )                                                 */
    TOKEN_COMMA,      /* ,   (separates function arguments)                */

    /* ── Assignment ───────────────────────────────────────────────────── */
    TOKEN_ASSIGN,     /* =   (variable assignment: x = 5)                 */

    /* ── Names ─────────────────────────────────────────────────────────── */
    TOKEN_IDENTIFIER, /* A name: variable (x, my_var) or function (sqrt)  */

    /* ── Control tokens ───────────────────────────────────────────────── */
    TOKEN_EOF,        /* End of input — the lexer has nothing more to give */
    TOKEN_ERROR       /* Invalid character — the lexer could not match it  */
} TokenType;

/* =========================================================================
 * Token  —  one single unit produced by the lexer
 * =========================================================================
 *
 * Every token carries:
 *   1. Its TYPE  (which category it is)
 *   2. Its VALUE (the actual data, if applicable)
 *   3. Its POSITION (where in the input it started, for error messages)
 *
 * The `value` union holds different data depending on the token type:
 *   TOKEN_INT        → value.int_value
 *   TOKEN_FLOAT      → value.float_value
 *   TOKEN_IDENTIFIER → value.identifier  (the name as a string)
 *   TOKEN_ERROR      → error_msg         (description of the problem)
 *   All others       → no value needed
 */
typedef struct {
    TokenType type;

    union {
        int    int_value;       /* For TOKEN_INT        */
        double float_value;     /* For TOKEN_FLOAT      */
        char   identifier[32];  /* For TOKEN_IDENTIFIER */
    } value;

    size_t position;    /* Byte offset in the input string where this
                         * token begins.  Used in error messages:
                         * "unexpected token at position 4"             */

    char error_msg[100]; /* Filled only for TOKEN_ERROR                 */
} Token;

/* =========================================================================
 * Lexer  —  the lexer's internal state
 * =========================================================================
 *
 * The Lexer struct holds everything the lexer needs to remember between
 * calls to lexer_next_token().
 *
 * Think of it as a cursor moving through the input string.
 */
typedef struct {
    const char *input;      /* The full input string (we don't own this)  */
    size_t      position;   /* Current read position (index into input)   */
    size_t      length;     /* Total length of the input string           */
    char        current_char; /* The character at input[position]         */
} Lexer;

/* =========================================================================
 * PUBLIC FUNCTIONS
 * =========================================================================
 */

/*
 * lexer_init — Set up a Lexer to scan the given input string.
 *
 * Must be called before any call to lexer_next_token().
 * The lexer does NOT copy the string — input must stay valid for
 * the lifetime of the lexer.
 *
 * Parameters:
 *   lexer — Pointer to the Lexer struct to initialise.
 *   input — The null-terminated string to tokenise.
 */
void lexer_init(Lexer *lexer, const char *input);

/*
 * lexer_next_token — Read and return the next token from the input.
 *
 * Each call advances the lexer's position past the token it returns.
 * Whitespace is skipped automatically.
 * When the input is exhausted, every call returns TOKEN_EOF.
 *
 * The caller does NOT free the returned Token — it is a value type
 * (returned by copy on the stack).
 */
Token lexer_next_token(Lexer *lexer);

/*
 * token_type_to_string — Return a short string name for a TokenType.
 * Used in error messages and for printing tokens.
 * Example: TOKEN_PLUS → "PLUS"
 */
const char* token_type_to_string(TokenType type);

/*
 * print_token — Print a Token to stdout in human-readable form.
 * Used for debugging the lexer stage.
 * Example output:  Token(INT        , value=42, pos=0)
 */
void print_token(const Token *token);

#endif /* LEXER_H */
