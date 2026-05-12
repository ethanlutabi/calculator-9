/*
 * ast.h  —  Abstract Syntax Tree (AST) definitions
 *
 * =========================================================================
 * WHAT IS AN ABSTRACT SYNTAX TREE?
 * =========================================================================
 *
 * After the lexer produces a flat stream of tokens, the PARSER groups
 * them into a TREE structure that reflects the mathematical meaning.
 *
 * "Abstract" means we have thrown away surface details like parentheses
 * and whitespace — only the STRUCTURE of the computation is kept.
 *
 * Example:  3 + 4 * 2
 *
 * Tokens:  INT(3)  PLUS  INT(4)  MULTIPLY  INT(2)
 *
 * AST (respecting operator precedence — * binds tighter than +):
 *
 *         BINARY_OP(+)
 *        /            \
 *   NUMBER(3)     BINARY_OP(*)
 *                /            \
 *           NUMBER(4)      NUMBER(2)
 *
 * To EVALUATE this tree you visit it bottom-up:
 *   1. Evaluate left child of *:  4
 *   2. Evaluate right child of *: 2
 *   3. Multiply: 4 * 2 = 8
 *   4. Evaluate left child of +:  3
 *   5. Add: 3 + 8 = 11  ✓
 *
 * =========================================================================
 * WHY A TREE AND NOT A FLAT LIST?
 * =========================================================================
 *
 * Trees naturally express NESTING and PRECEDENCE.
 * A flat list like [3, +, 4, *, 2] is ambiguous — does it mean
 * (3+4)*2 = 14  or  3+(4*2) = 11?  The tree is unambiguous.
 *
 * The IR Compiler's job is to turn this tree BACK into a flat list
 * (IR instructions) in the correct order, with precedence already
 * baked in via the tree shape.
 *
 * =========================================================================
 * NODE TYPES
 * =========================================================================
 *
 * Every node in the tree is one of these types:
 *
 *   AST_NUMBER       — a numeric literal (3, 3.14)
 *   AST_BINARY_OP    — an operation with two children (left OP right)
 *   AST_UNARY_OP     — an operation with one child (-x)
 *   AST_FUNCTION_CALL— a built-in function with N argument children
 *   AST_VARIABLE     — a reference to a named variable
 *   AST_ASSIGN       — an assignment:  name = expression
 */

#ifndef AST_H
#define AST_H

#include "lexer.h"

/* =========================================================================
 * ASTNodeType  —  which kind of node this is
 * =========================================================================
 */
typedef enum {
    AST_NUMBER,         /* Literal number: 42 or 3.14                    */
    AST_BINARY_OP,      /* Two-operand operation: left OP right           */
    AST_UNARY_OP,       /* One-operand operation: currently only negation */
    AST_FUNCTION_CALL,  /* Built-in function: sqrt(x), pow(a, b)         */
    AST_VARIABLE,       /* Variable reference: x, my_var                 */
    AST_ASSIGN          /* Assignment statement: name = expression        */
} ASTNodeType;

/* =========================================================================
 * BinaryOperator  —  which arithmetic operation a BINARY_OP node performs
 * =========================================================================
 */
typedef enum {
    OP_ADD,      /* +   addition                    */
    OP_SUBTRACT, /* -   subtraction                 */
    OP_MULTIPLY, /* *   multiplication               */
    OP_DIVIDE,   /* /   division                    */
    OP_MODULO,   /* %   remainder (modulo)          */
    OP_POWER     /* ^   exponentiation              */
} BinaryOperator;

/* Forward declaration — ASTNode refers to itself (for child pointers). */
typedef struct ASTNode ASTNode;

/* =========================================================================
 * ASTNode  —  one node in the abstract syntax tree
 * =========================================================================
 *
 * Every node has a TYPE and DATA specific to that type.
 * Child nodes are stored as pointers (heap-allocated via malloc).
 *
 * The `data` union means that only ONE of its members is valid at a time,
 * chosen by the node's `type` field.
 */
struct ASTNode {
    ASTNodeType type;   /* Which kind of node this is */

    union {

        /* ── AST_NUMBER ─────────────────────────────────────────────── */
        struct {
            int is_float;   /* 0 = integer, 1 = floating-point  */
            union {
                int    int_value;    /* Used when is_float == 0  */
                double float_value;  /* Used when is_float == 1  */
            } num;
        } number;

        /* ── AST_BINARY_OP ──────────────────────────────────────────── */
        /* Represents:  left  OP  right                                  */
        struct {
            BinaryOperator op;    /* Which operator           */
            ASTNode *left;        /* Left operand subtree     */
            ASTNode *right;       /* Right operand subtree    */
        } binary_op;

        /* ── AST_UNARY_OP ───────────────────────────────────────────── */
        /* Currently only negation:  - operand                           */
        struct {
            ASTNode *operand;     /* The operand subtree      */
        } unary_op;

        /* ── AST_FUNCTION_CALL ──────────────────────────────────────── */
        /* Represents:  name(arg[0], arg[1], …, arg[arg_count-1])        */
        struct {
            char     name[32];    /* Function name, e.g. "sqrt"  */
            ASTNode **args;       /* Heap-allocated array of arg subtrees */
            int      arg_count;   /* Number of arguments                  */
        } function_call;

        /* ── AST_VARIABLE ───────────────────────────────────────────── */
        /* A reference to a variable by name.                            */
        struct {
            char name[32];        /* Variable name, e.g. "x"    */
        } variable;

        /* ── AST_ASSIGN ─────────────────────────────────────────────── */
        /* Represents:  name = expr                                      */
        struct {
            char     name[32];    /* Variable being assigned      */
            ASTNode *expr;        /* Expression whose value to store */
        } assign;

    } data;
};

/* =========================================================================
 * PUBLIC FUNCTIONS
 * =========================================================================
 */

/* Allocate and initialise leaf nodes (no children) */
ASTNode* ast_create_number_int(int value);
ASTNode* ast_create_number_float(double value);
ASTNode* ast_create_variable(const char *name);

/* Allocate and initialise branch nodes (with children) */
ASTNode* ast_create_binary_op(BinaryOperator op, ASTNode *left, ASTNode *right);
ASTNode* ast_create_unary_op(ASTNode *operand);
ASTNode* ast_create_function_call(const char *name, ASTNode **args, int arg_count);
ASTNode* ast_create_assignment(const char *name, ASTNode *expr);

/*
 * ast_free — Recursively free an AST node and all its children.
 *
 * Always call this when you are done with an AST to avoid memory leaks.
 * It is safe to pass NULL (does nothing).
 */
void ast_free(ASTNode *node);

/*
 * ast_print — Print the AST as an indented tree (for debugging).
 *
 * Call with indent=0 to start at the root.
 * Each level of nesting adds two spaces of indentation.
 */
void ast_print(ASTNode *node, int indent);

/*
 * ast_draw — Draw the AST as a visual tree with branch connectors.
 *
 * Uses ├── and └── connectors (like the Unix `tree` command) to show
 * the parent-child relationships clearly.
 *
 * Example output for  3 + 4 * 2:
 *   BINARY_OP(+)
 *   ├── NUMBER(3)
 *   └── BINARY_OP(*)
 *       ├── NUMBER(4)
 *       └── NUMBER(2)
 */
void ast_draw(ASTNode *node);

/* Utility: convert a BinaryOperator enum to its symbol string ("+", "-" …) */
const char* binary_op_to_string(BinaryOperator op);

#endif /* AST_H */
