/*
 * parser.c  —  Recursive-Descent Parser
 *
 * Converts a stream of tokens (from the lexer) into an AST.
 *
 * =========================================================================
 * THE GRAMMAR (operator precedence, lowest to highest)
 * =========================================================================
 *
 *   statement  →  IDENTIFIER '=' expression      (assignment)
 *              |  expression
 *
 *   expression →  term  ( ('+' | '-')  term )*
 *
 *   term       →  factor  ( ('*' | '/' | '%')  factor )*
 *
 *   factor     →  unary  ( '^'  factor )*         ← right-associative
 *
 *   unary      →  '-' unary
 *              |  primary
 *
 *   primary    →  INTEGER | FLOAT
 *              |  IDENTIFIER '(' args ')'         (function call)
 *              |  IDENTIFIER                      (variable reference)
 *              |  '(' expression ')'
 *
 * The call hierarchy enforces precedence:
 *   statement → expression → term → factor → unary → primary
 *
 * Higher in the call stack = lower precedence (evaluated last).
 * Lower in the call stack  = higher precedence (evaluated first).
 * So * and / (in term) bind tighter than + and - (in expression). ✓
 *
 * =========================================================================
 * HOW RECURSION ENCODES PRECEDENCE — EXAMPLE
 * =========================================================================
 *
 * Input: 3 + 4 * 2
 *
 *   parse_expression() calls parse_term() → gets 3
 *   Sees '+', calls parse_term() again
 *     parse_term() calls parse_factor() → gets 4
 *     Sees '*', calls parse_factor() again → gets 2
 *     Returns AST_BINARY_OP(*, 4, 2)
 *   parse_expression() builds AST_BINARY_OP(+, 3, BINARY_OP(*, 4, 2))
 *
 * The * node is DEEPER in the tree, so it is evaluated FIRST. ✓
 *
 * =========================================================================
 * RIGHT-ASSOCIATIVITY FOR POWER
 * =========================================================================
 *
 * 2^3^4 should mean 2^(3^4) = 2^81, not (2^3)^4 = 8^4.
 * We implement this by having parse_factor() call itself recursively for
 * the right operand instead of looping.
 */

#include "parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Forward declarations — each grammar rule is one function */
static ASTNode* parse_statement(Parser *parser);
static ASTNode* parse_expression(Parser *parser);
static ASTNode* parse_term(Parser *parser);
static ASTNode* parse_factor(Parser *parser);
static ASTNode* parse_unary(Parser *parser);
static ASTNode* parse_primary(Parser *parser);

/* ─────────────────────────────────────────────────────────────────────────
 * advance — move to the next token
 *
 * Shifts next_token into current_token and fetches a fresh next_token
 * from the lexer.  This gives one token of look-ahead at all times.
 * ───────────────────────────────────────────────────────────────────────── */
static void advance(Parser *parser) {
    parser->current_token = parser->next_token;
    parser->next_token    = lexer_next_token(parser->lexer);
}

/* ─────────────────────────────────────────────────────────────────────────
 * match — return 1 if the current token is of the given type
 * ───────────────────────────────────────────────────────────────────────── */
static int match(Parser *parser, TokenType type) {
    return parser->current_token.type == type;
}

/* ─────────────────────────────────────────────────────────────────────────
 * expect — consume the current token if it matches, otherwise set an error
 *
 * Used when we KNOW the next token must be a specific type.
 * Returns 1 on success, 0 if the token was wrong.
 * ───────────────────────────────────────────────────────────────────────── */
static int expect(Parser *parser, TokenType type, const char *message) {
    if (match(parser, type)) {
        advance(parser);
        return 1;
    }
    /* Wrong token — record the error and report what we actually got */
    parser->had_error = 1;
    snprintf(parser->error_msg, sizeof(parser->error_msg),
             "%s (got %s at position %zu)",
             message,
             token_type_to_string(parser->current_token.type),
             parser->current_token.position);
    return 0;
}

/* ─────────────────────────────────────────────────────────────────────────
 * parser_init — initialise the parser and pre-fetch the first two tokens
 * ───────────────────────────────────────────────────────────────────────── */
void parser_init(Parser *parser, Lexer *lexer) {
    parser->lexer     = lexer;
    parser->had_error = 0;
    parser->error_msg[0] = '\0';
    /* Fetch the first two tokens so both current_token and next_token are valid */
    parser->current_token = lexer_next_token(parser->lexer);
    parser->next_token    = lexer_next_token(parser->lexer);
}

int parser_had_error(Parser *parser) { return parser->had_error; }
const char* parser_get_error(Parser *parser) { return parser->error_msg; }

/* ─────────────────────────────────────────────────────────────────────────
 * parse_primary — lowest-level grammar rule (leaves and grouped expressions)
 *
 *   primary → INTEGER | FLOAT
 *           | IDENTIFIER '(' args ')'     (function call)
 *           | IDENTIFIER                  (variable reference)
 *           | '(' expression ')'
 * ───────────────────────────────────────────────────────────────────────── */
static ASTNode* parse_primary(Parser *parser) {

    /* ── Integer literal ───────────────────────────────────────────────── */
    if (match(parser, TOKEN_INT)) {
        int value = parser->current_token.value.int_value;
        advance(parser); /* consume the integer token */
        return ast_create_number_int(value);
    }

    /* ── Float literal ─────────────────────────────────────────────────── */
    if (match(parser, TOKEN_FLOAT)) {
        double value = parser->current_token.value.float_value;
        advance(parser);
        return ast_create_number_float(value);
    }

    /* ── Identifier: could be a function call or a variable reference ──── */
    if (match(parser, TOKEN_IDENTIFIER)) {
        /* Save the name before advancing */
        char name[32];
        strncpy(name, parser->current_token.value.identifier, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
        advance(parser); /* consume the identifier */

        /* If followed by '(' → function call */
        if (match(parser, TOKEN_LPAREN)) {
            advance(parser); /* consume '(' */

            /* Parse the argument list */
            ASTNode **args   = NULL;
            int       count  = 0;
            int       cap    = 0;

            if (!match(parser, TOKEN_RPAREN)) {
                /* Allocate initial argument array */
                cap  = 4;
                args = (ASTNode**)malloc(sizeof(ASTNode*) * cap);
                if (!args) {
                    parser->had_error = 1;
                    snprintf(parser->error_msg, sizeof(parser->error_msg),
                             "Out of memory allocating argument list");
                    return NULL;
                }

                /* Parse the first argument */
                ASTNode *arg = parse_expression(parser);
                if (!arg) { free(args); return NULL; }
                args[count++] = arg;

                /* Parse additional comma-separated arguments */
                while (match(parser, TOKEN_COMMA)) {
                    advance(parser); /* consume ',' */

                    arg = parse_expression(parser);
                    if (!arg) {
                        for (int i = 0; i < count; i++) ast_free(args[i]);
                        free(args);
                        return NULL;
                    }

                    /* Grow the array if needed (double its capacity) */
                    if (count >= cap) {
                        cap *= 2;
                        ASTNode **grown = (ASTNode**)realloc(
                                            args, sizeof(ASTNode*) * cap);
                        if (!grown) {
                            /* realloc failed — clean up everything */
                            for (int i = 0; i < count; i++) ast_free(args[i]);
                            free(args);
                            ast_free(arg);
                            parser->had_error = 1;
                            snprintf(parser->error_msg, sizeof(parser->error_msg),
                                     "Out of memory growing argument list");
                            return NULL;
                        }
                        args = grown;
                    }

                    args[count++] = arg;
                }
            }

            /* Expect the closing ')' */
            if (!expect(parser, TOKEN_RPAREN, "Expected ')' after arguments")) {
                for (int i = 0; i < count; i++) ast_free(args[i]);
                free(args);
                return NULL;
            }

            return ast_create_function_call(name, args, count);
        }

        /* No '(' → it is a variable reference */
        return ast_create_variable(name);
    }

    /* ── Grouped expression: '(' expression ')' ────────────────────────── */
    if (match(parser, TOKEN_LPAREN)) {
        advance(parser); /* consume '(' */
        ASTNode *expr = parse_expression(parser);
        if (!expr) return NULL;
        if (!expect(parser, TOKEN_RPAREN, "Expected ')' after expression")) {
            ast_free(expr);
            return NULL;
        }
        return expr;
    }

    /* ── Unexpected token ───────────────────────────────────────────────── */
    parser->had_error = 1;
    snprintf(parser->error_msg, sizeof(parser->error_msg),
             "Unexpected token %s at position %zu",
             token_type_to_string(parser->current_token.type),
             parser->current_token.position);
    return NULL;
}

/* ─────────────────────────────────────────────────────────────────────────
 * parse_unary — handles unary negation
 *
 *   unary → '-' unary | primary
 *
 * Recursive: "-(-x)" is two nested unary nodes.
 * ───────────────────────────────────────────────────────────────────────── */
static ASTNode* parse_unary(Parser *parser) {
    if (match(parser, TOKEN_MINUS)) {
        advance(parser); /* consume '-' */
        ASTNode *operand = parse_unary(parser); /* recurse for "--x" etc. */
        if (!operand) return NULL;
        return ast_create_unary_op(operand);
    }
    return parse_primary(parser);
}

/* ─────────────────────────────────────────────────────────────────────────
 * parse_factor — handles exponentiation (right-associative)
 *
 *   factor → unary ( '^' factor )*
 *
 * Right-associativity is achieved by calling parse_factor() RECURSIVELY
 * for the right operand instead of using a left-to-right loop.
 *   2^3^4  →  BINARY_OP(^, 2, BINARY_OP(^, 3, 4))  =  2^(3^4) ✓
 * ───────────────────────────────────────────────────────────────────────── */
static ASTNode* parse_factor(Parser *parser) {
    ASTNode *left = parse_unary(parser);
    if (!left) return NULL;

    while (match(parser, TOKEN_POWER)) {
        advance(parser); /* consume '^' */
        /* RECURSIVE call — makes it right-associative */
        ASTNode *right = parse_factor(parser);
        if (!right) { ast_free(left); return NULL; }
        left = ast_create_binary_op(OP_POWER, left, right);
    }

    return left;
}

/* ─────────────────────────────────────────────────────────────────────────
 * parse_term — handles *, /, % (left-associative, same precedence)
 *
 *   term → factor ( ('*' | '/' | '%') factor )*
 *
 * The while loop builds a left-leaning tree:
 *   6 / 2 * 3  →  BINARY_OP(*, BINARY_OP(/, 6, 2), 3)
 *   = (6/2)*3 = 9  ✓  (left-to-right evaluation)
 * ───────────────────────────────────────────────────────────────────────── */
static ASTNode* parse_term(Parser *parser) {
    ASTNode *left = parse_factor(parser);
    if (!left) return NULL;

    while (match(parser, TOKEN_MULTIPLY) ||
           match(parser, TOKEN_DIVIDE)   ||
           match(parser, TOKEN_MODULO)) {

        /* Determine which operator this is */
        BinaryOperator op;
        if      (match(parser, TOKEN_MULTIPLY)) op = OP_MULTIPLY;
        else if (match(parser, TOKEN_DIVIDE))   op = OP_DIVIDE;
        else                                    op = OP_MODULO;

        advance(parser); /* consume the operator token */

        ASTNode *right = parse_factor(parser);
        if (!right) { ast_free(left); return NULL; }

        /* Build a new node with the current left as its left child */
        left = ast_create_binary_op(op, left, right);
    }

    return left;
}

/* ─────────────────────────────────────────────────────────────────────────
 * parse_expression — handles + and - (left-associative, lowest arithmetic)
 *
 *   expression → term ( ('+' | '-') term )*
 * ───────────────────────────────────────────────────────────────────────── */
static ASTNode* parse_expression(Parser *parser) {
    ASTNode *left = parse_term(parser);
    if (!left) return NULL;

    while (match(parser, TOKEN_PLUS) || match(parser, TOKEN_MINUS)) {
        BinaryOperator op = match(parser, TOKEN_PLUS) ? OP_ADD : OP_SUBTRACT;
        advance(parser);

        ASTNode *right = parse_term(parser);
        if (!right) { ast_free(left); return NULL; }

        left = ast_create_binary_op(op, left, right);
    }

    return left;
}

/* ─────────────────────────────────────────────────────────────────────────
 * parse_statement — the top-level rule, distinguishes assignments from
 *                   plain expressions
 *
 *   statement → IDENTIFIER '=' expression     (assignment)
 *             | expression
 *
 * We use the one-token lookahead (next_token) to peek ahead:
 *   If current is IDENTIFIER and NEXT is '='  → assignment
 *   Otherwise                                 → expression
 *
 * Without next_token we would have to consume the IDENTIFIER first
 * and then not know how to proceed — lookahead avoids backtracking.
 * ───────────────────────────────────────────────────────────────────────── */
static ASTNode* parse_statement(Parser *parser) {
    /* Check for assignment pattern: IDENTIFIER immediately followed by '=' */
    if (match(parser, TOKEN_IDENTIFIER) &&
        parser->next_token.type == TOKEN_ASSIGN) {

        /* Save the variable name from the current token */
        char name[32];
        strncpy(name, parser->current_token.value.identifier, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';

        advance(parser); /* consume the IDENTIFIER */
        advance(parser); /* consume the '='        */

        /* Parse the right-hand-side expression */
        ASTNode *expr = parse_expression(parser);
        if (!expr) return NULL;

        return ast_create_assignment(name, expr);
    }

    /* Not an assignment — parse as a plain expression */
    return parse_expression(parser);
}

/* ─────────────────────────────────────────────────────────────────────────
 * parser_parse — public entry point: parse the complete input
 *
 * After parse_statement() returns the root node, we verify that the
 * ENTIRE input was consumed.  If any tokens remain, the input had
 * trailing garbage (e.g. "3 + 4 5" is invalid).
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* parser_parse(Parser *parser) {
    ASTNode *root = parse_statement(parser);
    if (!root) return NULL;

    /* Ensure nothing was left unconsumed */
    if (!match(parser, TOKEN_EOF)) {
        parser->had_error = 1;
        snprintf(parser->error_msg, sizeof(parser->error_msg),
                 "Unexpected token after expression: %s at position %zu",
                 token_type_to_string(parser->current_token.type),
                 parser->current_token.position);
        ast_free(root);
        return NULL;
    }

    return root;
}
