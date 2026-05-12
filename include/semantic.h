/*
 * semantic.h  —  Semantic Analyser
 *
 * =========================================================================
 * WHAT IS SEMANTIC ANALYSIS?
 * =========================================================================
 *
 * The parser checks SYNTAX — whether the tokens form a grammatically valid
 * expression.  But syntax is not everything.  Consider:
 *
 *   "sqrt(2, 3)"   — syntactically valid (function call with 2 args)
 *   "1 / 0"        — syntactically valid (division expression)
 *   "unknownFn(5)" — syntactically valid (function call)
 *
 * All three are syntactically fine, but all three are SEMANTICALLY wrong:
 *   - sqrt takes exactly 1 argument, not 2.
 *   - Dividing by the constant 0 is always an error.
 *   - unknownFn is not a recognised built-in function.
 *
 * The SEMANTIC ANALYSER catches these errors BEFORE the IR compiler or VM
 * ever runs.  This gives the user better error messages and prevents the
 * VM from crashing on bad input.
 *
 * =========================================================================
 * WHAT DOES OUR SEMANTIC ANALYSER CHECK?
 * =========================================================================
 *
 * 1. UNKNOWN FUNCTION NAMES
 *    Is the called function in our list of supported built-ins?
 *
 * 2. WRONG ARGUMENT COUNT
 *    Does the call pass exactly as many arguments as the function expects?
 *    e.g.  pow needs 2,  sqrt needs 1.
 *
 * 3. CONSTANT DIVISION BY ZERO
 *    If the right-hand side of / or % is the literal 0, that is always
 *    wrong and we catch it early.  (Division by a variable expression
 *    like x can only be checked at runtime.)
 *
 * 4. TYPE RULES
 *    The modulo operator % requires integer operands when both operands
 *    are literal numbers.
 *
 * =========================================================================
 * WHAT DOES IT NOT CHECK?
 * =========================================================================
 *
 * - Undefined variables.  We check these at runtime (VM stage) because
 *   in a REPL a variable may be defined in a later expression.
 * - Dynamic division by zero  (e.g. x / y where y happens to be 0).
 *   The VM handles this at runtime.
 *
 * =========================================================================
 * HOW IT WORKS
 * =========================================================================
 *
 * semantic_analyze() walks the AST recursively.  For each node type it
 * applies the relevant checks, then recurses into the node's children.
 * Each node is visited exactly ONCE (no double-traversal).
 */

#ifndef SEMANTIC_H
#define SEMANTIC_H

#include "ast.h"

/* =========================================================================
 * SemanticErrorType  —  categories of semantic error
 * =========================================================================
 */
typedef enum {
    SEM_ERROR_NONE,             /* No error                               */
    SEM_ERROR_UNKNOWN_FUNCTION, /* Function name not recognised           */
    SEM_ERROR_WRONG_ARG_COUNT,  /* Wrong number of arguments to function  */
    SEM_ERROR_DIVISION_BY_ZERO, /* Constant division/modulo by zero       */
    SEM_ERROR_INVALID_OPERATION /* e.g. float modulo                      */
} SemanticErrorType;

/* =========================================================================
 * SemanticAnalyzer  —  the analyser's state
 * =========================================================================
 */
typedef struct {
    int               error_count;    /* How many errors were found         */
    SemanticErrorType last_error;     /* The type of the most recent error  */
    char              error_message[256]; /* Human-readable error description */
} SemanticAnalyzer;

/* =========================================================================
 * FunctionDef  —  a known built-in function and its expected argument count
 * =========================================================================
 * The semantic analyser uses a table of FunctionDef values to validate calls.
 */
typedef struct {
    const char *name;        /* Function name, e.g. "sqrt"                */
    int         arg_count;   /* Expected number of arguments              */
    int         variable_args; /* 1 if arg count is flexible (not used yet)*/
} FunctionDef;

/* =========================================================================
 * PUBLIC FUNCTIONS
 * =========================================================================
 */

/*
 * semantic_init — Reset the analyser to a clean state before use.
 */
void semantic_init(SemanticAnalyzer *analyzer);

/*
 * semantic_analyze — Walk the AST and check for semantic errors.
 *
 * This is the main entry point.  Call it on the root AST node after parsing.
 * It visits every node exactly once, applying checks appropriate to each type.
 *
 * Returns 1 if the program is semantically valid, 0 if errors were found.
 * On failure, semantic_get_error() returns a description.
 */
int semantic_analyze(SemanticAnalyzer *analyzer, ASTNode *root);

/*
 * semantic_check_function — Validate one function-call node.
 *
 * Checks that the function name is known and that the argument count matches.
 * Does NOT recurse — semantic_analyze() drives recursion.
 *
 * Returns 1 if valid, 0 if an error was recorded.
 */
int semantic_check_function(SemanticAnalyzer *analyzer, ASTNode *node);

/*
 * semantic_check_division — Check one binary-op node for constant div-by-zero.
 *
 * Only acts on OP_DIVIDE and OP_MODULO nodes.  Only catches the case where
 * the right-hand operand is the literal 0.
 * Does NOT recurse.
 *
 * Returns 1 if no problem, 0 if a division-by-zero was detected.
 */
int semantic_check_division(SemanticAnalyzer *analyzer, ASTNode *node);

/*
 * semantic_infer_types — Check type rules for one node.
 *
 * Currently only enforces that % (modulo) is not used with literal floats.
 * Does NOT recurse.
 *
 * Returns 1 if no problem, 0 if a type error was detected.
 */
int semantic_infer_types(SemanticAnalyzer *analyzer, ASTNode *node);

/* Returns the most recent error message string. */
const char* semantic_get_error(SemanticAnalyzer *analyzer);

/* Print a detailed semantic analysis report to stdout. */
void semantic_print_report(SemanticAnalyzer *analyzer, ASTNode *root);

#endif /* SEMANTIC_H */
