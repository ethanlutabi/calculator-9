/*
 * parser.h  —  Recursive-Descent Parser
 *
 * =========================================================================
 * WHAT IS A PARSER?
 * =========================================================================
 *
 * The PARSER is the second stage of the compiler.  It takes the flat
 * stream of tokens from the lexer and builds an Abstract Syntax Tree (AST)
 * that represents the structure and meaning of the expression.
 *
 * The parser is responsible for enforcing the GRAMMAR of the language —
 * the rules about what sequences of tokens are valid.  If the user types
 * "3 + * 4" the parser catches this as a syntax error.
 *
 * =========================================================================
 * OUR PARSING TECHNIQUE: RECURSIVE DESCENT
 * =========================================================================
 *
 * We use a technique called RECURSIVE DESCENT parsing.  Each grammar rule
 * is implemented as one C function that calls other functions for sub-rules.
 *
 * The grammar (from lowest to highest precedence):
 *
 *   statement  →  IDENTIFIER '=' expression        (assignment)
 *              |  expression                        (plain expression)
 *
 *   expression →  term  (('+' | '-')  term)*        (additive)
 *
 *   term       →  factor  (('*' | '/' | '%')  factor)*  (multiplicative)
 *
 *   factor     →  unary  ('^'  factor)*             (power, right-associative)
 *
 *   unary      →  '-' unary                         (negation)
 *              |  primary
 *
 *   primary    →  INTEGER
 *              |  FLOAT
 *              |  IDENTIFIER '(' args ')'           (function call)
 *              |  IDENTIFIER                        (variable reference)
 *              |  '(' expression ')'                (grouped expression)
 *
 * The precedence is encoded in the call hierarchy:
 * statement → expression → term → factor → unary → primary
 * Lower-precedence rules call higher-precedence rules, so higher-precedence
 * operations end up deeper in the tree (evaluated first).
 *
 * =========================================================================
 * ONE TOKEN OF LOOKAHEAD
 * =========================================================================
 *
 * Our parser is LL(1) — it uses ONE token of lookahead beyond the
 * "current" token to make decisions without consuming input.
 *
 * The `next_token` field is used in exactly one place:
 *   In parse_statement(), to distinguish
 *     "x = 5"   (assignment:  IDENTIFIER then ASSIGN)
 *   from
 *     "x + 5"   (expression:  IDENTIFIER then PLUS)
 *   without consuming the IDENTIFIER token yet.
 */

#ifndef PARSER_H
#define PARSER_H

#include "lexer.h"
#include "ast.h"

/* =========================================================================
 * Parser  —  the parser's internal state
 * =========================================================================
 */
typedef struct {
    Lexer *lexer;          /* Lexer we pull tokens from                   */
    Token  current_token;  /* The token we are currently looking at       */
    Token  next_token;     /* One token of lookahead (for assignment detection) */
    int    had_error;      /* Set to 1 if a syntax error was encountered   */
    char   error_msg[256]; /* Human-readable description of the error      */
} Parser;

/* =========================================================================
 * PUBLIC FUNCTIONS
 * =========================================================================
 */

/*
 * parser_init — Set up the parser with a lexer.
 *
 * Pre-fetches the first TWO tokens from the lexer so that both
 * current_token and next_token are populated before parsing starts.
 *
 * Parameters:
 *   parser — Pointer to the Parser struct to initialise.
 *   lexer  — An already-initialised Lexer pointing at the input.
 */
void parser_init(Parser *parser, Lexer *lexer);

/*
 * parser_parse — Parse the entire input and return the root AST node.
 *
 * Calls parse_statement() internally, then verifies that the entire
 * input was consumed (no trailing garbage after the expression).
 *
 * Returns:
 *   Pointer to the root ASTNode on success.
 *   NULL if a syntax error occurred (check parser_had_error / parser_get_error).
 *
 * The caller is responsible for freeing the returned AST with ast_free().
 */
ASTNode* parser_parse(Parser *parser);

/* Returns 1 if the parser encountered a syntax error, 0 otherwise. */
int parser_had_error(Parser *parser);

/* Returns the error message string (only meaningful if parser_had_error). */
const char* parser_get_error(Parser *parser);

#endif /* PARSER_H */
