/*
 * ir.c  —  IR Compiler: converts an AST into a flat IR instruction list
 *
 * =========================================================================
 * THE IR COMPILER'S JOB
 * =========================================================================
 *
 * The IR compiler is the bridge between the tree-shaped AST and the flat
 * list of instructions the VM will execute.
 *
 * It does a POST-ORDER TREE TRAVERSAL (also called "depth-first, children
 * before parent").  This is the natural order for a stack machine:
 *
 *   To compute  left OP right:
 *     1. Emit instructions to compute left   → result lands on stack
 *     2. Emit instructions to compute right  → result lands on stack
 *     3. Emit the operator instruction       → pops both, pushes result
 *
 * That way, when the operator instruction runs, both operands are already
 * on the stack waiting for it.
 *
 * =========================================================================
 * WORKED EXAMPLE:  x = sqrt(2 + 3)
 * =========================================================================
 *
 * AST structure:
 *
 *   AST_ASSIGN  "x"
 *   └── AST_FUNCTION_CALL  "sqrt"
 *       └── AST_BINARY_OP  "+"
 *           ├── AST_NUMBER  2
 *           └── AST_NUMBER  3
 *
 * IR Compiler visits nodes in post-order:
 *   1. Visit NUMBER(2)       → emit  IR_PUSH_INT 2
 *   2. Visit NUMBER(3)       → emit  IR_PUSH_INT 3
 *   3. Visit BINARY_OP(+)    → emit  IR_ADD
 *   4. Visit FUNCTION_CALL(sqrt, 1 arg) → emit  IR_CALL sqrt 1
 *   5. Visit ASSIGN("x")     → emit  IR_STORE x
 *   6. Top-level call        → emit  IR_HALT
 *
 * Final IR listing:
 *   00: PUSH_INT    2
 *   01: PUSH_INT    3
 *   02: ADD
 *   03: CALL        sqrt         1 arg
 *   04: STORE       x
 *   05: HALT
 *
 * =========================================================================
 * HOW OPERATOR PRECEDENCE IS PRESERVED
 * =========================================================================
 *
 * The parser already encoded operator precedence into the tree shape.
 * For  3 + 4 * 2:
 *
 *   BINARY_OP(+)
 *   ├── NUMBER(3)
 *   └── BINARY_OP(*)
 *       ├── NUMBER(4)
 *       └── NUMBER(2)
 *
 * Post-order traversal of this tree:
 *   Visit NUMBER(3)  → PUSH_INT 3
 *   Visit NUMBER(4)  → PUSH_INT 4
 *   Visit NUMBER(2)  → PUSH_INT 2
 *   Visit BINARY_OP(*) → MUL        ← 4*2 happens first ✓
 *   Visit BINARY_OP(+) → ADD        ← then 3 + 8 ✓
 *
 * The IR has the right order automatically — no extra precedence logic needed
 * in the IR compiler or the VM!
 */

#include "ir.h"
#include <stdio.h>
#include <string.h>
#include <math.h>   /* used in future passes; included for completeness */

/* =========================================================================
 * Internal helper: emit one instruction into the program
 * =========================================================================
 *
 * "Emit" means "append one instruction to the instruction list".
 * We call this helper every time the compiler wants to produce an instruction.
 *
 * Parameters:
 *   program    — The IRProgram being built.
 *   instr      — The instruction to append.
 *   error_out  — Buffer to write an error message if the program is full.
 *   error_size — Size of error_out.
 *
 * Returns 1 on success, 0 if the program would exceed IR_MAX_INSTRUCTIONS.
 */
static int emit(IRProgram *program, IRInstruction instr,
                char *error_out, size_t error_size) {
    /* Guard: make sure we have room for another instruction */
    if (program->count >= IR_MAX_INSTRUCTIONS) {
        snprintf(error_out, error_size,
                 "IR error: program too large (max %d instructions)",
                 IR_MAX_INSTRUCTIONS);
        return 0;
    }

    /* Append the instruction at the current end of the list */
    program->instructions[program->count] = instr;
    program->count++;
    return 1;
}

/* =========================================================================
 * Internal helper: emit a IR_PUSH_INT instruction
 * =========================================================================
 * Builds the IRInstruction struct and calls emit().
 */
static int emit_push_int(IRProgram *program, int value,
                         char *err, size_t errsz) {
    IRInstruction instr;
    instr.op        = IR_PUSH_INT;
    instr.int_val   = value;
    instr.float_val = 0.0;      /* unused */
    instr.name[0]   = '\0';     /* unused */
    return emit(program, instr, err, errsz);
}

/* =========================================================================
 * Internal helper: emit a IR_PUSH_FLOAT instruction
 * =========================================================================
 */
static int emit_push_float(IRProgram *program, double value,
                            char *err, size_t errsz) {
    IRInstruction instr;
    instr.op        = IR_PUSH_FLOAT;
    instr.int_val   = 0;        /* unused */
    instr.float_val = value;
    instr.name[0]   = '\0';     /* unused */
    return emit(program, instr, err, errsz);
}

/* =========================================================================
 * Internal helper: emit a simple no-operand instruction (IR_ADD, IR_SUB, etc.)
 * =========================================================================
 */
static int emit_op(IRProgram *program, OpCode op,
                   char *err, size_t errsz) {
    IRInstruction instr;
    instr.op        = op;
    instr.int_val   = 0;
    instr.float_val = 0.0;
    instr.name[0]   = '\0';
    return emit(program, instr, err, errsz);
}

/* =========================================================================
 * Internal helper: emit a named instruction (IR_LOAD, IR_STORE, IR_CALL)
 * =========================================================================
 */
static int emit_named(IRProgram *program, OpCode op,
                      const char *name, int int_val,
                      char *err, size_t errsz) {
    IRInstruction instr;
    instr.op        = op;
    instr.int_val   = int_val;
    instr.float_val = 0.0;
    strncpy(instr.name, name, sizeof(instr.name) - 1);
    instr.name[sizeof(instr.name) - 1] = '\0';
    return emit(program, instr, err, errsz);
}

/* =========================================================================
 * compile_node — Recursively compile one AST node (and its children)
 * =========================================================================
 *
 * This is the heart of the IR compiler.  It is called recursively on
 * every node in the AST.  The key rule is POST-ORDER:
 *   children are compiled first (pushing values onto the stack),
 *   then the current node emits its own instruction(s).
 *
 * Parameters:
 *   program — IRProgram being built.
 *   node    — Current AST node to compile.
 *   err     — Error message buffer.
 *   errsz   — Size of error buffer.
 *
 * Returns 1 on success, 0 on error.
 */
static int compile_node(IRProgram *program, ASTNode *node,
                        char *err, size_t errsz) {
    /* Safety check — should never be NULL if the parser is correct */
    if (node == NULL) {
        snprintf(err, errsz, "IR error: NULL AST node");
        return 0;
    }

    switch (node->type) {

        /* ── Literal number ──────────────────────────────────────────── */
        case AST_NUMBER:
            /*
             * A number is a leaf node — no children to recurse into.
             * Just push the value.
             *
             * Example:  42  →  IR_PUSH_INT 42
             *           3.14 →  IR_PUSH_FLOAT 3.14
             */
            if (node->data.number.is_float) {
                return emit_push_float(program, node->data.number.num.float_value,
                                       err, errsz);
            } else {
                return emit_push_int(program, node->data.number.num.int_value,
                                     err, errsz);
            }

        /* ── Binary operation ────────────────────────────────────────── */
        case AST_BINARY_OP: {
            /*
             * Post-order for  left OP right:
             *   1. Compile left  → stack: [..., left_result]
             *   2. Compile right → stack: [..., left_result, right_result]
             *   3. Emit the operator instruction
             *      → VM pops right_result, pops left_result, pushes answer
             *
             * Example:  5 - 3
             *   IR_PUSH_INT 5   (left)
             *   IR_PUSH_INT 3   (right)
             *   IR_SUB          → VM computes 5 - 3 = 2, pushes 2
             *
             * Note: the case labels below (OP_ADD, OP_SUBTRACT, etc.) are
             * BinaryOperator enum values from ast.h — they describe what the
             * parser saw in the source code.  We map each one to the
             * corresponding IR_ opcode for the VM to execute.
             */

            /* Step 1: compile the left subtree */
            if (!compile_node(program, node->data.binary_op.left, err, errsz))
                return 0;

            /* Step 2: compile the right subtree */
            if (!compile_node(program, node->data.binary_op.right, err, errsz))
                return 0;

            /* Step 3: map the AST operator to an IR opcode and emit it */
            OpCode op;
            switch (node->data.binary_op.op) {
                case OP_ADD:      op = IR_ADD; break;
                case OP_SUBTRACT: op = IR_SUB; break;
                case OP_MULTIPLY: op = IR_MUL; break;
                case OP_DIVIDE:   op = IR_DIV; break;
                case OP_MODULO:   op = IR_MOD; break;
                case OP_POWER:    op = IR_POW; break;
                default:
                    snprintf(err, errsz, "IR error: unknown binary operator");
                    return 0;
            }
            return emit_op(program, op, err, errsz);
        }

        /* ── Unary negation ──────────────────────────────────────────── */
        case AST_UNARY_OP:
            /*
             * Negation:  - operand
             *   1. Compile the operand → stack: [..., value]
             *   2. Emit IR_NEG         → VM pops value, pushes -value
             *
             * Example:  -7
             *   IR_PUSH_INT 7
             *   IR_NEG           → stack has -7
             */
            if (!compile_node(program, node->data.unary_op.operand, err, errsz))
                return 0;
            return emit_op(program, IR_NEG, err, errsz);

        /* ── Function call ───────────────────────────────────────────── */
        case AST_FUNCTION_CALL: {
            /*
             * Function call:  name(arg0, arg1, …, argN-1)
             *
             * We push arguments LEFT TO RIGHT onto the stack, then emit IR_CALL.
             * The VM will pop them right-to-left to reconstruct arg[0]…arg[N-1].
             *
             * Example:  pow(2, 10)
             *   IR_PUSH_INT 2      ← arg[0]
             *   IR_PUSH_INT 10     ← arg[1]
             *   IR_CALL pow 2      ← VM pops 10 (arg[1]), pops 2 (arg[0]),
             *                         computes pow(2,10)=1024, pushes 1024
             */
            int argc = node->data.function_call.arg_count;

            /* Compile each argument in order (left to right) */
            for (int i = 0; i < argc; i++) {
                if (!compile_node(program, node->data.function_call.args[i],
                                  err, errsz))
                    return 0;
            }

            /*
             * Emit IR_CALL with:
             *   name    = function name (e.g. "sqrt")
             *   int_val = argument count (so VM knows how many values to pop)
             */
            return emit_named(program, IR_CALL,
                               node->data.function_call.name, argc,
                               err, errsz);
        }

        /* ── Variable reference ──────────────────────────────────────── */
        case AST_VARIABLE:
            /*
             * Reading a variable:  x
             *   Emit IR_LOAD x  → VM looks up "x" in the symbol table
             *                     and pushes its value onto the stack.
             *
             * If the variable is not defined, the VM will report a runtime error.
             */
            return emit_named(program, IR_LOAD,
                               node->data.variable.name, 0,
                               err, errsz);

        /* ── Assignment statement ────────────────────────────────────── */
        case AST_ASSIGN:
            /*
             * Assignment:  name = expression
             *
             * Steps:
             *   1. Compile the expression (pushes result onto stack)
             *   2. Emit IR_STORE name
             *      → VM pops the value, saves it in the symbol table,
             *        then PUSHES IT BACK so the stack still holds the result.
             *
             * Why push back?  So that after IR_HALT the top of stack is
             * still the assigned value — main.c can print it.
             *
             * Example:  x = 5 + 3
             *   IR_PUSH_INT 5
             *   IR_PUSH_INT 3
             *   IR_ADD            → stack: [8]
             *   IR_STORE x        → x = 8, stack still: [8]
             *   IR_HALT           → result = 8
             */

            /* Step 1: compile the right-hand-side expression */
            if (!compile_node(program, node->data.assign.expr, err, errsz))
                return 0;

            /* Step 2: emit IR_STORE with the variable name */
            return emit_named(program, IR_STORE,
                               node->data.assign.name, 0,
                               err, errsz);

        default:
            snprintf(err, errsz, "IR error: unknown AST node type %d", node->type);
            return 0;
    }
}

/* =========================================================================
 * PUBLIC FUNCTION IMPLEMENTATIONS
 * =========================================================================
 */

/*
 * ir_init — Initialise an empty IRProgram.
 */
void ir_init(IRProgram *program) {
    program->count = 0;
}

/*
 * ir_compile — Compile a complete AST into an IR program.
 *
 * Calls compile_node() on the root to recursively emit all instructions,
 * then appends IR_HALT as the final instruction.
 */
int ir_compile(IRProgram *program, ASTNode *ast,
               char *error_out, size_t error_size) {
    /* Compile the entire tree recursively */
    if (!compile_node(program, ast, error_out, error_size))
        return 0;

    /* Every program must end with IR_HALT so the VM knows when to stop */
    if (!emit_op(program, IR_HALT, error_out, error_size))
        return 0;

    return 1;
}

/*
 * opcode_to_string — Return the printable name of an opcode.
 */
const char* opcode_to_string(OpCode op) {
    switch (op) {
        case IR_PUSH_INT:   return "PUSH_INT";
        case IR_PUSH_FLOAT: return "PUSH_FLOAT";
        case IR_ADD:        return "ADD";
        case IR_SUB:        return "SUB";
        case IR_MUL:        return "MUL";
        case IR_DIV:        return "DIV";
        case IR_MOD:        return "MOD";
        case IR_POW:        return "POW";
        case IR_NEG:        return "NEG";
        case IR_CALL:       return "CALL";
        case IR_LOAD:       return "LOAD";
        case IR_STORE:      return "STORE";
        case IR_HALT:       return "HALT";
        default:            return "UNKNOWN";
    }
}

/*
 * ir_print — Print all instructions in a numbered listing.
 *
 * Format:
 *   00: PUSH_INT    42
 *   01: PUSH_FLOAT  3.140000
 *   02: ADD
 *   03: CALL        sqrt         (1 arg)
 *   04: STORE       x
 *   05: HALT
 */
void ir_print(IRProgram *program) {
    for (int i = 0; i < program->count; i++) {
        IRInstruction *instr = &program->instructions[i];

        /* Print instruction index and opcode name, left-aligned in 12 chars */
        printf("  %02d: %-12s", i, opcode_to_string(instr->op));

        /* Print operands — which ones are relevant depends on the opcode */
        switch (instr->op) {
            case IR_PUSH_INT:
                /* Show the integer value being pushed */
                printf(" %d", instr->int_val);
                break;

            case IR_PUSH_FLOAT:
                /* Show the float value being pushed */
                printf(" %g", instr->float_val);
                break;

            case IR_CALL:
                /* Show the function name and how many args it will pop */
                printf(" %-14s (%d arg%s)",
                       instr->name,
                       instr->int_val,
                       instr->int_val == 1 ? "" : "s");
                break;

            case IR_LOAD:
            case IR_STORE:
                /* Show the variable name */
                printf(" %s", instr->name);
                break;

            default:
                /* IR_ADD, IR_SUB, IR_MUL, IR_DIV, IR_MOD, IR_POW, IR_NEG,
                 * IR_HALT — no operands to show */
                break;
        }

        printf("\n");
    }
}
