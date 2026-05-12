/*
 * semantic.c  —  Semantic Analyser
 *
 * Walks the validated AST and checks rules that go beyond syntax:
 *   - Are function names real?
 *   - Do calls pass the right number of arguments?
 *   - Is there a constant division by zero?
 *   - Is % used with float literals (which is invalid)?
 *
 * Design principle: each helper only inspects the CURRENT node.
 * semantic_analyze() is the single recursive driver that visits every node.
 * This avoids double-visiting nodes (a previous bug that has been fixed).
 */

#include "semantic.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

/* ─────────────────────────────────────────────────────────────────────────
 * valid_functions — table of all recognised built-in functions
 *
 * The semantic analyser uses this table to validate function calls.
 * The sentinel {NULL, 0, 0} marks the end of the table.
 * ───────────────────────────────────────────────────────────────────────── */
static const FunctionDef valid_functions[] = {
    {"sqrt",  1, 0}, /* sqrt(x)        — square root            */
    {"cbrt",  1, 0}, /* cbrt(x)        — cube root              */
    {"abs",   1, 0}, /* abs(x)         — absolute value         */
    {"pow",   2, 0}, /* pow(base, exp) — exponentiation         */
    {"sin",   1, 0}, /* sin(x)         — sine (radians)         */
    {"cos",   1, 0}, /* cos(x)         — cosine (radians)       */
    {"tan",   1, 0}, /* tan(x)         — tangent (radians)      */
    {"log",   1, 0}, /* log(x)         — natural logarithm      */
    {"log10", 1, 0}, /* log10(x)       — base-10 logarithm      */
    {"exp",   1, 0}, /* exp(x)         — e raised to x          */
    {"ceil",  1, 0}, /* ceil(x)        — ceiling (round up)     */
    {"floor", 1, 0}, /* floor(x)       — floor (round down)     */
    {"min",   2, 0}, /* min(a, b)      — smaller of two values  */
    {"max",   2, 0}, /* max(a, b)      — larger of two values   */
    {NULL,    0, 0}  /* sentinel — marks end of table           */
};

/* ─────────────────────────────────────────────────────────────────────────
 * semantic_init — reset the analyser state before a new analysis run
 * ───────────────────────────────────────────────────────────────────────── */
void semantic_init(SemanticAnalyzer *analyzer) {
    analyzer->error_count    = 0;
    analyzer->last_error     = SEM_ERROR_NONE;
    analyzer->error_message[0] = '\0';
}

/* ─────────────────────────────────────────────────────────────────────────
 * record_error — store a semantic error in the analyser's state
 *
 * Called by the check helpers when they detect a problem.
 * We keep ALL errors (error_count accumulates) but only the LAST message
 * is stored (could be improved to store all messages).
 * ───────────────────────────────────────────────────────────────────────── */
static void record_error(SemanticAnalyzer *analyzer,
                         SemanticErrorType type, const char *message) {
    analyzer->error_count++;
    analyzer->last_error = type;
    strncpy(analyzer->error_message, message,
            sizeof(analyzer->error_message) - 1);
    analyzer->error_message[sizeof(analyzer->error_message) - 1] = '\0';
}

/* ─────────────────────────────────────────────────────────────────────────
 * lookup_function — search the valid_functions table for a name
 *
 * Returns a pointer to the FunctionDef, or NULL if not found.
 * ───────────────────────────────────────────────────────────────────────── */
static const FunctionDef* lookup_function(const char *name) {
    for (int i = 0; valid_functions[i].name != NULL; i++) {
        if (strcmp(valid_functions[i].name, name) == 0)
            return &valid_functions[i];
    }
    return NULL;
}

/* ─────────────────────────────────────────────────────────────────────────
 * semantic_check_function — validate one function-call node
 *
 * Checks:
 *   1. Is the function name in our valid_functions table?
 *   2. Does the call pass exactly the expected number of arguments?
 *
 * Does NOT recurse — semantic_analyze() recurses into the arguments.
 * ───────────────────────────────────────────────────────────────────────── */
int semantic_check_function(SemanticAnalyzer *analyzer, ASTNode *node) {
    if (node->type != AST_FUNCTION_CALL) return 1; /* Not a function node */

    const char *func_name = node->data.function_call.name;
    int         arg_count = node->data.function_call.arg_count;

    /* Look up the function in our table */
    const FunctionDef *def = lookup_function(func_name);

    if (def == NULL) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Unknown function '%s'", func_name);
        record_error(analyzer, SEM_ERROR_UNKNOWN_FUNCTION, msg);
        return 0;
    }

    /* Check argument count (unless the function accepts variable args) */
    if (!def->variable_args && arg_count != def->arg_count) {
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "Function '%s' expects %d argument(s) but got %d",
                 func_name, def->arg_count, arg_count);
        record_error(analyzer, SEM_ERROR_WRONG_ARG_COUNT, msg);
        return 0;
    }

    return 1;
}

/* ─────────────────────────────────────────────────────────────────────────
 * is_constant_zero — return 1 if a node is the literal number 0
 *
 * Used to detect  x / 0  when 0 is a compile-time constant.
 * ───────────────────────────────────────────────────────────────────────── */
static int is_constant_zero(ASTNode *node) {
    if (node->type != AST_NUMBER) return 0;
    if (node->data.number.is_float)
        return node->data.number.num.float_value == 0.0;
    else
        return node->data.number.num.int_value == 0;
}

/* ─────────────────────────────────────────────────────────────────────────
 * semantic_check_division — catch  x / 0  and  x % 0  at compile time
 *
 * Only checks the CURRENT node.  Does NOT recurse.
 * ───────────────────────────────────────────────────────────────────────── */
int semantic_check_division(SemanticAnalyzer *analyzer, ASTNode *node) {
    if (node->type != AST_BINARY_OP) return 1;

    BinaryOperator op = node->data.binary_op.op;
    if (op == OP_DIVIDE || op == OP_MODULO) {
        if (is_constant_zero(node->data.binary_op.right)) {
            const char *op_name = (op == OP_DIVIDE) ? "division" : "modulo";
            char msg[256];
            snprintf(msg, sizeof(msg), "Constant %s by zero", op_name);
            record_error(analyzer, SEM_ERROR_DIVISION_BY_ZERO, msg);
            return 0;
        }
    }
    return 1;
}

/* ─────────────────────────────────────────────────────────────────────────
 * semantic_infer_types — check type rules for the CURRENT node only
 *
 * Currently enforces: % (modulo) requires integer literal operands.
 * Does NOT recurse.
 * ───────────────────────────────────────────────────────────────────────── */
int semantic_infer_types(SemanticAnalyzer *analyzer, ASTNode *node) {
    if (node == NULL)                        return 1;
    if (node->type != AST_BINARY_OP)         return 1;
    if (node->data.binary_op.op != OP_MODULO) return 1;

    ASTNode *left  = node->data.binary_op.left;
    ASTNode *right = node->data.binary_op.right;

    /* If either literal operand is a float, modulo is invalid */
    if ((left->type  == AST_NUMBER && left->data.number.is_float) ||
        (right->type == AST_NUMBER && right->data.number.is_float)) {
        record_error(analyzer, SEM_ERROR_INVALID_OPERATION,
                     "Modulo operator '%' requires integer operands");
        return 0;
    }
    return 1;
}

/* ─────────────────────────────────────────────────────────────────────────
 * semantic_analyze — the main recursive driver
 *
 * Visits every node in the AST exactly once.
 * For each node:
 *   1. Apply the relevant check helper(s) to the current node.
 *   2. Recurse into children.
 * ───────────────────────────────────────────────────────────────────────── */
int semantic_analyze(SemanticAnalyzer *analyzer, ASTNode *root) {
    if (root == NULL) return 1;

    int ok = 1; /* Accumulates success/failure — we report ALL errors */

    switch (root->type) {

        case AST_NUMBER:
            /* A literal number is always valid — nothing to check */
            break;

        case AST_BINARY_OP:
            /* Check the current node for division-by-zero and type rules */
            if (!semantic_check_division(analyzer, root)) ok = 0;
            if (!semantic_infer_types(analyzer, root))    ok = 0;
            /* Recurse into both operands */
            if (!semantic_analyze(analyzer, root->data.binary_op.left))  ok = 0;
            if (!semantic_analyze(analyzer, root->data.binary_op.right)) ok = 0;
            break;

        case AST_UNARY_OP:
            /* Recurse into the single operand */
            if (!semantic_analyze(analyzer, root->data.unary_op.operand)) ok = 0;
            break;

        case AST_FUNCTION_CALL:
            /* Check name and argument count at this node */
            if (!semantic_check_function(analyzer, root)) ok = 0;
            /* Recurse into each argument */
            for (int i = 0; i < root->data.function_call.arg_count; i++) {
                if (!semantic_analyze(analyzer, root->data.function_call.args[i]))
                    ok = 0;
            }
            break;

        case AST_VARIABLE:
            /* Variable existence is checked at runtime (VM OP_LOAD) */
            break;

        case AST_ASSIGN:
            /* Recurse into the right-hand-side expression */
            if (!semantic_analyze(analyzer, root->data.assign.expr)) ok = 0;
            break;
    }

    return ok;
}

/* ─────────────────────────────────────────────────────────────────────────
 * semantic_get_error — return the last recorded error message
 * ───────────────────────────────────────────────────────────────────────── */
const char* semantic_get_error(SemanticAnalyzer *analyzer) {
    return analyzer->error_message;
}

/* ─────────────────────────────────────────────────────────────────────────
 * semantic_print_report — print a detailed analysis report to stdout
 * ───────────────────────────────────────────────────────────────────────── */
void semantic_print_report(SemanticAnalyzer *analyzer, ASTNode *root) {
    (void)root; /* root is unused here; kept in signature for future use */
    printf("\n");
    printf("╔════════════════════════════════════════╗\n");
    printf("║     SEMANTIC ANALYSIS REPORT           ║\n");
    printf("╚════════════════════════════════════════╝\n");
    printf("\n");

    if (analyzer->error_count == 0) {
        printf("✓ No semantic errors found\n");
        printf("\nChecks performed:\n");
        printf("  • Function name validation\n");
        printf("  • Argument count checking\n");
        printf("  • Constant division by zero detection\n");
        printf("  • Type rule checking (no float modulo)\n");
    } else {
        printf("❌ Found %d semantic error(s)\n", analyzer->error_count);
        printf("Last error: %s\n", analyzer->error_message);
    }

    printf("\nSupported functions:\n");
    for (int i = 0; valid_functions[i].name != NULL; i++) {
        printf("  • %s(%d arg%s)\n",
               valid_functions[i].name,
               valid_functions[i].arg_count,
               valid_functions[i].arg_count == 1 ? "" : "s");
    }
    printf("\n");
    printf("╚════════════════════════════════════════╝\n");
}
