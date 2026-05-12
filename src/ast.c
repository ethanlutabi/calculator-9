/*
 * ast.c  —  AST node creation, printing, and memory management
 *
 * Every node is heap-allocated with malloc().  The tree is built bottom-up
 * by the parser: leaf nodes first, then internal nodes that reference them.
 *
 * Memory management rule:
 *   - The PARSER allocates nodes.
 *   - The CALLER (main.c) is responsible for calling ast_free() when done.
 *   - ast_free() is recursive: it frees an entire subtree in one call.
 */

#include "ast.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ─────────────────────────────────────────────────────────────────────────
 * ast_create_number_int — allocate a leaf node holding an integer literal
 *
 * Example:  "42"  →  ast_create_number_int(42)
 *   type           = AST_NUMBER
 *   data.number.is_float   = 0
 *   data.number.num.int_value = 42
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* ast_create_number_int(int value) {
    ASTNode *node = (ASTNode*)malloc(sizeof(ASTNode));
    if (!node) return NULL; /* Allocation failure — caller checks for NULL */

    node->type                       = AST_NUMBER;
    node->data.number.is_float       = 0;
    node->data.number.num.int_value  = value;
    return node;
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_create_number_float — allocate a leaf node for a float literal
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* ast_create_number_float(double value) {
    ASTNode *node = (ASTNode*)malloc(sizeof(ASTNode));
    if (!node) return NULL;

    node->type                         = AST_NUMBER;
    node->data.number.is_float         = 1;
    node->data.number.num.float_value  = value;
    return node;
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_create_binary_op — allocate a node for a two-operand operation
 *
 * The left and right children are already-allocated nodes passed in.
 * This node TAKES OWNERSHIP of left and right — ast_free() on this node
 * will recursively free them.
 *
 * Example:  3 + 4
 *   left  = ast_create_number_int(3)
 *   right = ast_create_number_int(4)
 *   node  = ast_create_binary_op(OP_ADD, left, right)
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* ast_create_binary_op(BinaryOperator op, ASTNode *left, ASTNode *right) {
    ASTNode *node = (ASTNode*)malloc(sizeof(ASTNode));
    if (!node) return NULL;

    node->type                  = AST_BINARY_OP;
    node->data.binary_op.op    = op;
    node->data.binary_op.left  = left;
    node->data.binary_op.right = right;
    return node;
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_create_unary_op — allocate a negation node
 *
 * Currently the only unary operator is negation (-x).
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* ast_create_unary_op(ASTNode *operand) {
    ASTNode *node = (ASTNode*)malloc(sizeof(ASTNode));
    if (!node) return NULL;

    node->type                    = AST_UNARY_OP;
    node->data.unary_op.operand   = operand;
    return node;
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_create_function_call — allocate a function-call node
 *
 * Parameters:
 *   name      — function name string (copied into the node)
 *   args      — heap-allocated array of ASTNode* pointers
 *               (this node takes ownership — freed by ast_free)
 *   arg_count — number of elements in args
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* ast_create_function_call(const char *name, ASTNode **args, int arg_count) {
    ASTNode *node = (ASTNode*)malloc(sizeof(ASTNode));
    if (!node) return NULL;

    node->type = AST_FUNCTION_CALL;
    /* Copy the function name safely — truncate to 31 chars if too long */
    strncpy(node->data.function_call.name, name,
            sizeof(node->data.function_call.name) - 1);
    node->data.function_call.name[sizeof(node->data.function_call.name) - 1] = '\0';
    node->data.function_call.args      = args;
    node->data.function_call.arg_count = arg_count;
    return node;
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_create_variable — allocate a variable-reference leaf node
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* ast_create_variable(const char *name) {
    ASTNode *node = (ASTNode*)malloc(sizeof(ASTNode));
    if (!node) return NULL;

    node->type = AST_VARIABLE;
    strncpy(node->data.variable.name, name,
            sizeof(node->data.variable.name) - 1);
    node->data.variable.name[sizeof(node->data.variable.name) - 1] = '\0';
    return node;
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_create_assignment — allocate an assignment node (name = expr)
 * ───────────────────────────────────────────────────────────────────────── */
ASTNode* ast_create_assignment(const char *name, ASTNode *expr) {
    ASTNode *node = (ASTNode*)malloc(sizeof(ASTNode));
    if (!node) return NULL;

    node->type = AST_ASSIGN;
    strncpy(node->data.assign.name, name,
            sizeof(node->data.assign.name) - 1);
    node->data.assign.name[sizeof(node->data.assign.name) - 1] = '\0';
    node->data.assign.expr = expr;
    return node;
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_free — recursively free a node and all its descendants
 *
 * Visits children before freeing the node itself (post-order), which is
 * the only safe order since a parent holds pointers to its children.
 *
 * Passing NULL is safe — the function returns immediately.
 * ───────────────────────────────────────────────────────────────────────── */
void ast_free(ASTNode *node) {
    if (!node) return;

    switch (node->type) {
        case AST_BINARY_OP:
            /* Free both subtrees before the node that references them */
            ast_free(node->data.binary_op.left);
            ast_free(node->data.binary_op.right);
            break;

        case AST_UNARY_OP:
            ast_free(node->data.unary_op.operand);
            break;

        case AST_FUNCTION_CALL:
            /* Free each argument subtree, then the args pointer array itself */
            for (int i = 0; i < node->data.function_call.arg_count; i++) {
                ast_free(node->data.function_call.args[i]);
            }
            free(node->data.function_call.args); /* free the array of pointers */
            break;

        case AST_ASSIGN:
            ast_free(node->data.assign.expr);
            break;

        case AST_NUMBER:
        case AST_VARIABLE:
            break; /* Leaf nodes — nothing to recurse into */
    }

    free(node); /* Free the node struct itself */
}

/* ─────────────────────────────────────────────────────────────────────────
 * binary_op_to_string — return the symbol for a BinaryOperator enum value
 * ───────────────────────────────────────────────────────────────────────── */
const char* binary_op_to_string(BinaryOperator op) {
    switch (op) {
        case OP_ADD:      return "+";
        case OP_SUBTRACT: return "-";
        case OP_MULTIPLY: return "*";
        case OP_DIVIDE:   return "/";
        case OP_MODULO:   return "%";
        case OP_POWER:    return "^";
        default:          return "?";
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_print — print the AST as an indented tree (for debugging)
 *
 * Call with indent=0 on the root.  Each level of nesting adds one
 * extra indentation level (2 spaces each).
 * ───────────────────────────────────────────────────────────────────────── */
void ast_print(ASTNode *node, int indent) {
    if (!node) return;

    /* Print leading spaces to show nesting depth */
    for (int i = 0; i < indent; i++) printf("  ");

    switch (node->type) {
        case AST_NUMBER:
            if (node->data.number.is_float)
                printf("NUMBER(%.6f)\n", node->data.number.num.float_value);
            else
                printf("NUMBER(%d)\n", node->data.number.num.int_value);
            break;

        case AST_BINARY_OP:
            printf("BINARY_OP(%s)\n", binary_op_to_string(node->data.binary_op.op));
            ast_print(node->data.binary_op.left,  indent + 1);
            ast_print(node->data.binary_op.right, indent + 1);
            break;

        case AST_UNARY_OP:
            printf("UNARY_OP(negate)\n");
            ast_print(node->data.unary_op.operand, indent + 1);
            break;

        case AST_FUNCTION_CALL:
            printf("FUNCTION_CALL(%s, %d arg%s)\n",
                   node->data.function_call.name,
                   node->data.function_call.arg_count,
                   node->data.function_call.arg_count == 1 ? "" : "s");
            for (int i = 0; i < node->data.function_call.arg_count; i++)
                ast_print(node->data.function_call.args[i], indent + 1);
            break;

        case AST_VARIABLE:
            printf("VARIABLE(%s)\n", node->data.variable.name);
            break;

        case AST_ASSIGN:
            printf("ASSIGN(%s)\n", node->data.assign.name);
            ast_print(node->data.assign.expr, indent + 1);
            break;
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * ast_draw — draw the AST as a visual tree with branch connectors
 *
 * Produces output like the Unix `tree` command:
 *
 *   BINARY_OP(+)
 *   ├── NUMBER(3)
 *   └── BINARY_OP(*)
 *       ├── NUMBER(4)
 *       └── NUMBER(2)
 *
 * How it works:
 *   Each recursive call receives a `prefix` string that describes the
 *   vertical lines to draw for the ancestor levels, and an `is_last`
 *   flag that selects ├── (not last) or └── (last child).
 *
 *   When a child is NOT the last sibling, its descendants need a │
 *   continuing down.  When it IS the last, descendants get spaces instead.
 *   This is accumulated in the prefix string passed to children.
 * ───────────────────────────────────────────────────────────────────────── */

/* Print just the label of one node (no newline prefix, no children) */
static void draw_label(ASTNode *node) {
    switch (node->type) {
        case AST_NUMBER:
            if (node->data.number.is_float)
                printf("NUMBER(%g)", node->data.number.num.float_value);
            else
                printf("NUMBER(%d)", node->data.number.num.int_value);
            break;
        case AST_BINARY_OP:
            printf("BINARY_OP(%s)", binary_op_to_string(node->data.binary_op.op));
            break;
        case AST_UNARY_OP:
            printf("UNARY_OP(-)");
            break;
        case AST_FUNCTION_CALL:
            printf("CALL(%s, %d arg%s)",
                   node->data.function_call.name,
                   node->data.function_call.arg_count,
                   node->data.function_call.arg_count == 1 ? "" : "s");
            break;
        case AST_VARIABLE:
            printf("VAR(%s)", node->data.variable.name);
            break;
        case AST_ASSIGN:
            printf("ASSIGN(%s)", node->data.assign.name);
            break;
    }
    printf("\n");
}

/* Forward declaration so ast_draw_child and ast_draw_children can call each other */
static void ast_draw_children(ASTNode *node, const char *prefix);

/* Draw one child node with the correct connector, then recurse into its children */
static void ast_draw_child(ASTNode *node, const char *prefix, int is_last) {
    if (!node) return;

    /* ├── for a non-last child, └── for the last child */
    printf("%s%s", prefix, is_last ? "\xe2\x94\x94\xe2\x94\x80\xe2\x94\x80 "   /* └── */
                                   : "\xe2\x94\x9c\xe2\x94\x80\xe2\x94\x80 "); /* ├── */
    draw_label(node);

    /*
     * Build the prefix string for THIS node's children:
     *   - If this node was NOT the last sibling, add "│   " so a vertical
     *     line continues downward through the remaining siblings.
     *   - If this node WAS the last sibling, add "    " (spaces) because
     *     there is nothing below to connect to.
     */
    char child_prefix[512];
    snprintf(child_prefix, sizeof(child_prefix), "%s%s",
             prefix,
             is_last ? "    "                                    /* spaces  */
                     : "\xe2\x94\x82   ");                       /* │       */

    ast_draw_children(node, child_prefix);
}

/* Recurse into all children of a node */
static void ast_draw_children(ASTNode *node, const char *prefix) {
    switch (node->type) {
        case AST_BINARY_OP:
            ast_draw_child(node->data.binary_op.left,  prefix, 0); /* not last */
            ast_draw_child(node->data.binary_op.right, prefix, 1); /* last     */
            break;
        case AST_UNARY_OP:
            ast_draw_child(node->data.unary_op.operand, prefix, 1);
            break;
        case AST_FUNCTION_CALL:
            for (int i = 0; i < node->data.function_call.arg_count; i++) {
                int last = (i == node->data.function_call.arg_count - 1);
                ast_draw_child(node->data.function_call.args[i], prefix, last);
            }
            break;
        case AST_ASSIGN:
            ast_draw_child(node->data.assign.expr, prefix, 1);
            break;
        default:
            break; /* Leaf nodes (NUMBER, VARIABLE) have no children */
    }
}

/* Public entry point — print the root label then draw all children */
void ast_draw(ASTNode *node) {
    if (!node) { printf("  (empty)\n"); return; }
    printf("  "); /* indent to align with pipeline output */
    draw_label(node);
    ast_draw_children(node, "  ");
}
