/*
 * main.c  —  Calculator 9: full pipeline with visible phase output
 *
 * Every stage now shows its actual output, not just "finished":
 *
 *   [1] LEXER          — prints every token produced
 *   [2] PARSER         — draws the AST with branch connectors
 *   [3] SEMANTIC       — lists every check and its result
 *   [4] IR             — prints the flat instruction list
 *   [5a] VM            — prints the computed result
 *   [5b] CODE GEN      — prints and saves the generated C file
 */

#include <stdio.h>
#include <string.h>
#include "lexer.h"
#include "ast.h"
#include "parser.h"
#include "semantic.h"
#include "ir.h"
#include "vm.h"
#include "codegen.h"
#include "symbol_table.h"

/* ─────────────────────────────────────────────────────────────────────────
 * print_result — print a SymbolValue in a human-friendly format
 * ───────────────────────────────────────────────────────────────────────── */
static void print_result(SymbolValue val) {
    if (val.is_float)
        printf("%.6f\n", val.data.float_value);
    else
        printf("%d\n", val.data.int_value);
}

/* ─────────────────────────────────────────────────────────────────────────
 * token_value_string — format a token's value into a fixed-width buffer
 *
 * Used when printing the token listing so values line up in a column.
 * ───────────────────────────────────────────────────────────────────────── */
static void print_token_line(int idx, Token *tok) {
    /* Type name, left-aligned in 14 chars */
    printf("  %02d  %-14s", idx, token_type_to_string(tok->type));

    /* Value column — only meaningful for INT, FLOAT, IDENTIFIER, ERROR */
    switch (tok->type) {
        case TOKEN_INT:
            printf("  %-10d", tok->value.int_value);
            break;
        case TOKEN_FLOAT:
            printf("  %-10g", tok->value.float_value);
            break;
        case TOKEN_IDENTIFIER:
            printf("  %-10s", tok->value.identifier);
            break;
        case TOKEN_ERROR:
            printf("  %-10s", tok->error_msg);
            break;
        default:
            printf("  %-10s", "");   /* operators and punctuation have no value */
            break;
    }

    printf("  (pos %zu)\n", tok->position);
}

/* ─────────────────────────────────────────────────────────────────────────
 * process_statement — run one input line through all six stages,
 *                     showing the actual output of each one.
 * ───────────────────────────────────────────────────────────────────────── */
void process_statement(const char *input, SymbolTable *symtable) {
    printf("\n════════════════════════════════════════\n");
    printf("Input: %s\n", input);
    printf("════════════════════════════════════════\n");

    /* ══════════════════════════════════════════════════
     * STAGE 1 — LEXER
     *
     * Run a fresh lexer over the input just to show the tokens.
     * (The parser will run its own lexer internally.)
     *
     * We stop at TOKEN_EOF or TOKEN_ERROR.
     * ══════════════════════════════════════════════════ */
    printf("\n[1] LEXER — tokens produced:\n");
    printf("  %-2s  %-14s  %-10s  %s\n", "##", "TYPE", "VALUE", "POSITION");
    printf("  %-2s  %-14s  %-10s  %s\n", "--", "----", "-----", "--------");

    Lexer scan_lexer;
    lexer_init(&scan_lexer, input);

    int   token_idx    = 0;
    int   had_lex_error = 0;
    Token tok;

    do {
        tok = lexer_next_token(&scan_lexer);
        print_token_line(token_idx++, &tok);

        if (tok.type == TOKEN_ERROR) {
            had_lex_error = 1;
            printf("❌ Lex Error: %s\n", tok.error_msg);
            break;
        }
    } while (tok.type != TOKEN_EOF);

    if (had_lex_error) {
        printf("════════════════════════════════════════\n");
        return;
    }

    /* ══════════════════════════════════════════════════
     * STAGE 2 — PARSER
     *
     * Build the AST from the token stream, then draw it.
     * ══════════════════════════════════════════════════ */
    printf("\n[2] PARSER — syntax tree:\n");

    Lexer  lexer;
    lexer_init(&lexer, input);

    Parser parser;
    parser_init(&parser, &lexer);

    ASTNode *ast = parser_parse(&parser);

    if (parser_had_error(&parser)) {
        printf("  ❌ Parse Error: %s\n", parser_get_error(&parser));
        printf("════════════════════════════════════════\n");
        return;
    }

    /* Draw the AST with branch connectors */
    ast_draw(ast);
    printf("  ✓ Parse successful\n");

    /* ══════════════════════════════════════════════════
     * STAGE 3 — SEMANTIC ANALYSIS
     *
     * Run all checks and show each one with a pass/fail mark.
     * ══════════════════════════════════════════════════ */
    printf("\n[3] SEMANTIC ANALYSIS — rule checks:\n");

    SemanticAnalyzer semantic;
    semantic_init(&semantic);

    int sem_ok = semantic_analyze(&semantic, ast);

    /*
     * Show a checklist of every rule the semantic analyser enforces.
     * If the overall analysis failed, identify which rule triggered the error.
     */
    const char *err = semantic.error_message;
    SemanticErrorType etype = semantic.last_error;

    printf("  %s Function names valid\n",
           (etype == SEM_ERROR_UNKNOWN_FUNCTION) ? "❌" : "✓");
    printf("  %s Argument counts correct\n",
           (etype == SEM_ERROR_WRONG_ARG_COUNT)  ? "❌" : "✓");
    printf("  %s No constant division by zero\n",
           (etype == SEM_ERROR_DIVISION_BY_ZERO) ? "❌" : "✓");
    printf("  %s No invalid type usage (float modulo)\n",
           (etype == SEM_ERROR_INVALID_OPERATION)? "❌" : "✓");

    if (!sem_ok) {
        printf("  ❌ Error: %s\n", err);
        ast_free(ast);
        printf("════════════════════════════════════════\n");
        return;
    }
    printf("  ✓ All checks passed\n");

    /* ══════════════════════════════════════════════════
     * STAGE 4 — IR COMPILATION
     * ══════════════════════════════════════════════════ */
    printf("\n[4] IR — flat instruction list:\n");

    IRProgram program;
    ir_init(&program);

    char ir_error[256];
    if (!ir_compile(&program, ast, ir_error, sizeof(ir_error))) {
        printf("  ❌ IR Error: %s\n", ir_error);
        ast_free(ast);
        printf("════════════════════════════════════════\n");
        return;
    }

    ir_print(&program);
    printf("  ✓ %d instruction%s compiled\n",
           program.count, program.count == 1 ? "" : "s");

    /* ══════════════════════════════════════════════════
     * STAGE 5a — VM EXECUTION
     * ══════════════════════════════════════════════════ */
    printf("\n[5a] VM EXECUTION:\n");

    VM vm;
    vm_init(&vm, symtable);

    VMResult result = vm_execute(&vm, &program);

    if (!result.success) {
        printf("  ❌ Runtime Error: %s\n", result.error_msg);
    } else if (ast->type == AST_ASSIGN) {
        Symbol *sym = symtable_lookup(symtable, ast->data.assign.name);
        if (sym) {
            printf("  ✓ %s = ", ast->data.assign.name);
            print_result(sym->value);
        }
    } else {
        printf("  ✓ Result = ");
        print_result(result.value);
    }

    /* ══════════════════════════════════════════════════
     * STAGE 5b — CODE GENERATION
     * ══════════════════════════════════════════════════ */
    printf("\n[5b] CODE GENERATION:\n");

    CodeGen cg;
    codegen_init(&cg);

    if (!codegen_generate(&cg, &program, input)) {
        printf("  ❌ Code Gen Error: %s\n", cg.error);
    } else {
        if (codegen_write_file(&cg, "generated.c")) {
            printf("  ✓ Written to generated.c\n");
            printf("    Compile:  gcc -o result generated.c -lm\n");
            printf("    Run:      ./result\n");
        } else {
            printf("  ❌ Could not write file: %s\n", cg.error);
        }
        printf("\n--- generated.c ---\n");
        codegen_print(&cg);
        printf("-------------------\n");
    }

    ast_free(ast);
    printf("════════════════════════════════════════\n");
}

/* ─────────────────────────────────────────────────────────────────────────
 * interactive_mode — REPL
 * ───────────────────────────────────────────────────────────────────────── */
void interactive_mode(void) {
    char        input[1024];
    SymbolTable symtable;
    symtable_init(&symtable);

    printf("\n");
    printf("╔════════════════════════════════════════╗\n");
    printf("║  CALCULATOR 9 — FULL PIPELINE          ║\n");
    printf("╚════════════════════════════════════════╝\n");
    printf("\n");
    printf("Stages: Lexer → Parser → Semantic → IR → VM + CodeGen\n");
    printf("Each stage shows its actual output.\n");
    printf("\n");
    printf("Commands:  quit   exit\n");
    printf("           vars   show all variables\n");
    printf("\n");

    while (1) {
        printf("calc> ");
        fflush(stdout);

        if (fgets(input, sizeof(input), stdin) == NULL) break;

        size_t len = strlen(input);
        if (len > 0 && input[len - 1] == '\n') input[len - 1] = '\0';

        if (strcmp(input, "quit") == 0 || strcmp(input, "q") == 0) {
            printf("\nGoodbye!\n");
            break;
        }
        if (strcmp(input, "vars") == 0) {
            symtable_print(&symtable);
            continue;
        }
        if (strlen(input) == 0) continue;

        process_statement(input, &symtable);
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * run_tests — automated test suite
 * ───────────────────────────────────────────────────────────────────────── */
void run_tests(void) {
    printf("\n");
    printf("╔════════════════════════════════════════╗\n");
    printf("║   CALCULATOR 9 — TEST SUITE            ║\n");
    printf("╚════════════════════════════════════════╝\n");

    SymbolTable symtable;
    symtable_init(&symtable);

    printf("\n═══ SIMPLE ARITHMETIC ═══\n");
    const char *arith[] = { "2 + 3", "10 - 4", "3 * 4", "15 / 4", "10 % 3", "2 ^ 8" };
    for (int i = 0; i < 6; i++) process_statement(arith[i], &symtable);

    printf("\n═══ FUNCTIONS ═══\n");
    const char *funcs[] = { "sqrt(16)", "pow(2, 10)", "abs(-7) + sqrt(25)", "min(3, 7)" };
    for (int i = 0; i < 4; i++) process_statement(funcs[i], &symtable);

    printf("\n═══ VARIABLES ═══\n");
    const char *vars[] = { "x = 5", "y = 10", "z = x + y", "result = sqrt(z) * 2" };
    for (int i = 0; i < 4; i++) process_statement(vars[i], &symtable);

    printf("\n═══ ERROR CASES ═══\n");
    const char *errs[] = { "1 / 0", "sqrt(4, 5)", "unknownFn(1)", "sqrt(-4)" };
    for (int i = 0; i < 4; i++) process_statement(errs[i], &symtable);

    symtable_print(&symtable);
}

/* ─────────────────────────────────────────────────────────────────────────
 * main
 * ───────────────────────────────────────────────────────────────────────── */
int main(int argc, char *argv[]) {
    if (argc > 1) {
        if (strcmp(argv[1], "-t") == 0 || strcmp(argv[1], "--test") == 0) {
            run_tests();
            return 0;
        }
        if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
            printf("Calculator 9 — Full compiler pipeline\n\n");
            printf("Usage: %s [option]\n", argv[0]);
            printf("  (no option)  Interactive mode\n");
            printf("  -t, --test   Run test suite\n");
            printf("  -h, --help   Show this help\n\n");
            printf("Pipeline stages:\n");
            printf("  1. Lexer    — tokenises input, shows token list\n");
            printf("  2. Parser   — builds AST, draws syntax tree\n");
            printf("  3. Semantic — validates AST, shows check results\n");
            printf("  4. IR       — compiles to flat instructions\n");
            printf("  5a. VM      — executes instructions\n");
            printf("  5b. CodeGen — generates standalone C file\n");
            return 0;
        }
    }
    interactive_mode();
    return 0;
}
