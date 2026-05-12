/*
 * ir.h  —  Intermediate Representation (IR) for the calculator compiler
 *
 * =========================================================================
 * WHAT IS AN INTERMEDIATE REPRESENTATION?
 * =========================================================================
 *
 * After the parser builds an Abstract Syntax Tree (AST), we have a nice
 * tree structure that represents the program.  Trees are great for humans
 * and for semantic analysis, but they are awkward to execute directly —
 * you have to recurse up and down constantly.
 *
 * The Intermediate Representation (IR) is the next step: we "flatten" the
 * tree into a simple, ordered LIST of instructions.  Each instruction does
 * exactly ONE tiny operation.  This flat list is much closer to what real
 * CPUs and virtual machines understand.
 *
 * =========================================================================
 * WHY "INTERMEDIATE"?
 * =========================================================================
 *
 * It sits in the MIDDLE of the compiler pipeline:
 *
 *   Source code
 *     └─► Lexer          →  tokens
 *           └─► Parser   →  AST
 *                 └─► Semantic Analyser  →  validated AST
 *                           └─► IR Compiler  →  IRProgram   ← THIS FILE
 *                                     └─► Virtual Machine   →  result
 *
 * "Intermediate" means it is not source code and not final machine code —
 * it is a clean, language-neutral instruction set that is easy to either:
 *   (a) execute directly in a VM (what we do here), or
 *   (b) translate further into real CPU assembly or LLVM IR.
 *
 * =========================================================================
 * OUR IR IS STACK-BASED
 * =========================================================================
 *
 * We chose a STACK-BASED instruction set.  Imagine a pile of plates:
 *
 *   - PUSH puts a new plate on top of the pile.
 *   - Most operations (IR_ADD, IR_MUL, …) take plates off the top,
 *     combine them, and push the result back.
 *
 * Example:  compile the expression   3 + 4 * 2
 *
 *   Instruction       Stack after
 *   ──────────────────────────────────
 *   IR_PUSH_INT  3    [3]
 *   IR_PUSH_INT  4    [3, 4]
 *   IR_PUSH_INT  2    [3, 4, 2]
 *   IR_MUL             [3, 8]    ← popped 4 and 2, pushed 4*2=8
 *   IR_ADD             [11]      ← popped 3 and 8, pushed 3+8=11
 *   IR_HALT            result = 11
 *
 * Notice: the operator precedence that the parser encoded into the tree
 * is now baked into the ORDER of instructions.  The VM does not need to
 * understand precedence at all — it just executes in order.
 *
 * =========================================================================
 * BINARY OPERATION CONVENTION
 * =========================================================================
 *
 * For any binary op (IR_ADD, IR_SUB, IR_MUL, IR_DIV, IR_MOD, IR_POW):
 *   - The LEFT operand is pushed FIRST (deeper in the stack).
 *   - The RIGHT operand is pushed SECOND (on top).
 *   - The VM pops RIGHT first, then LEFT, and computes  left OP right.
 *
 * This matters for subtraction and division:
 *   5 - 3:   PUSH 5, PUSH 3, IR_SUB  →  VM pops 3(right) then 5(left) → 5-3=2 ✓
 *
 * =========================================================================
 * FUNCTION CALL CONVENTION
 * =========================================================================
 *
 * For IR_CALL name argc:
 *   - Arguments are pushed LEFT TO RIGHT (arg[0] first, arg[argc-1] last).
 *   - The VM pops them right-to-left into a temp array so arg[0] is first.
 *   - The result is pushed onto the stack.
 *
 * Example:  pow(2, 10)
 *   IR_PUSH_INT  2      [2]
 *   IR_PUSH_INT  10     [2, 10]
 *   IR_CALL pow 2       pops 10→arg[1], 2→arg[0] → pushes pow(2,10)=1024
 *                       [1024]
 *
 * =========================================================================
 * NAMING NOTE
 * =========================================================================
 *
 * All IR opcodes use the prefix "IR_" (e.g. IR_ADD, IR_PUSH_INT).
 * This avoids name collisions with the BinaryOperator enum in ast.h,
 * which also uses the OP_ prefix (OP_ADD, OP_SUBTRACT, …).
 */

#ifndef IR_H
#define IR_H

#include "ast.h"          /* We compile from an AST to IR   */
#include "symbol_table.h" /* SymbolValue type for operands  */
#include <stddef.h>       /* size_t                         */

/* =========================================================================
 * OpCode  —  every possible IR instruction type
 * =========================================================================
 *
 * Each OpCode is a "command" telling the VM what to do for one step.
 * We prefix all values with IR_ to avoid clashing with the BinaryOperator
 * enum in ast.h (which also defines OP_ADD, OP_MULTIPLY, etc.).
 */
typedef enum {

    /* ── Literal push instructions ────────────────────────────────────── */

    IR_PUSH_INT,    /*  Push an integer constant.
                     *  Operand: int_val  (the value to push)
                     *  Stack: [] → [value]                               */

    IR_PUSH_FLOAT,  /*  Push a floating-point constant.
                     *  Operand: float_val  (the value to push)
                     *  Stack: [] → [value]                               */

    /* ── Binary arithmetic instructions ───────────────────────────────── */
    /*  All pop right first, then left:  push(left OP right)              */

    IR_ADD,         /*  left + right    */
    IR_SUB,         /*  left - right    */
    IR_MUL,         /*  left * right    */
    IR_DIV,         /*  left / right    (runtime error if right == 0)     */
    IR_MOD,         /*  left % right    (fmod; runtime error if == 0)     */
    IR_POW,         /*  left ^ right    (via pow())                       */

    /* ── Unary instruction ─────────────────────────────────────────────── */

    IR_NEG,         /*  Negate top of stack.
                     *  Stack: [x] → [-x]                                 */

    /* ── Function call instruction ─────────────────────────────────────── */

    IR_CALL,        /*  Call a named built-in function.
                     *  Operands: name (function name), int_val (arg count)
                     *  Pops int_val args, pushes one result.             */

    /* ── Variable instructions ─────────────────────────────────────────── */

    IR_LOAD,        /*  Load a variable's value onto the stack.
                     *  Operand: name (variable name)
                     *  Stack: [] → [value]
                     *  Runtime error if variable is not defined.          */

    IR_STORE,       /*  Store top-of-stack into a variable.
                     *  Operand: name (variable name)
                     *  Pops value, stores it, then pushes it back.
                     *  Stack: [value] → [value]                          */

    /* ── Control flow ──────────────────────────────────────────────────── */

    IR_HALT         /*  End of program.  The VM stops here.               */

} OpCode;

/* =========================================================================
 * IRInstruction  —  one single instruction in our IR
 * =========================================================================
 *
 * Which fields are valid depends on the opcode:
 *
 *   IR_PUSH_INT    →  int_val   holds the integer to push
 *   IR_PUSH_FLOAT  →  float_val holds the float to push
 *   IR_CALL        →  name      holds the function name
 *                     int_val   holds the argument count
 *   IR_LOAD        →  name      holds the variable name
 *   IR_STORE       →  name      holds the variable name
 *   All others     →  no operands needed
 */
typedef struct {
    OpCode op;          /* Which instruction this is                      */
    int    int_val;     /* Integer operand  (IR_PUSH_INT value, IR_CALL argc) */
    double float_val;   /* Float operand    (IR_PUSH_FLOAT value)          */
    char   name[32];    /* Name operand     (LOAD/STORE variable, CALL fn) */
} IRInstruction;

/* =========================================================================
 * IRProgram  —  the complete compiled program
 * =========================================================================
 *
 * A flat array of IRInstruction values plus a count.
 * The VM reads them from index 0 to count-1.
 */
#define IR_MAX_INSTRUCTIONS 1024

typedef struct {
    IRInstruction instructions[IR_MAX_INSTRUCTIONS];
    int           count;
} IRProgram;

/* =========================================================================
 * PUBLIC FUNCTIONS
 * =========================================================================
 */

/*
 * ir_init — Initialise an IRProgram before use.
 * Sets count to 0 so the program starts empty.
 */
void ir_init(IRProgram *program);

/*
 * ir_compile — Walk an AST and emit IR instructions into program.
 *
 * Parameters:
 *   program    — The IRProgram to write into.
 *   ast        — Root AST node to compile.
 *   error_out  — Buffer for error messages on failure.
 *   error_size — Size of error_out.
 *
 * Returns 1 on success, 0 on failure.
 */
int ir_compile(IRProgram *program, ASTNode *ast,
               char *error_out, size_t error_size);

/*
 * ir_print — Print all IR instructions in a numbered listing.
 *
 * Example:
 *   00: IR_PUSH_INT    3
 *   01: IR_PUSH_INT    4
 *   02: IR_MUL
 *   03: IR_HALT
 */
void ir_print(IRProgram *program);

/* opcode_to_string — return the printable name of an OpCode. */
const char* opcode_to_string(OpCode op);

#endif /* IR_H */
