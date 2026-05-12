/*
 * vm.c  —  Virtual Machine: executes IR instructions
 *
 * =========================================================================
 * HOW THE VM WORKS
 * =========================================================================
 *
 * The VM is a simple interpreter loop.  It has:
 *
 *   1. A PROGRAM COUNTER (pc) — an integer index into the instruction array.
 *      Starts at 0 and increments by 1 after each instruction.
 *      (Our calculator has no branches or jumps, so it always goes up by 1.)
 *
 *   2. A VALUE STACK — an array of SymbolValue items with a stack_top index.
 *      This is where intermediate computation results are stored.
 *
 *   3. A SYMBOL TABLE — shared with the rest of the pipeline.
 *      IR_LOAD reads from it; IR_STORE writes to it.
 *
 * The main loop (the "fetch-decode-execute cycle"):
 *
 *   pc = 0
 *   loop:
 *       instr = program->instructions[pc]    ← FETCH
 *       pc++
 *       switch (instr.op) {                  ← DECODE + EXECUTE
 *           case IR_ADD:  right = pop(); left = pop(); push(left + right); break;
 *           case IR_HALT: return result;
 *           ...
 *       }
 *
 * =========================================================================
 * STACK OPERATIONS
 * =========================================================================
 *
 * PUSH(v):  stack_top++; stack[stack_top] = v;
 * POP():    v = stack[stack_top]; stack_top--; return v;
 * PEEK():   return stack[stack_top];    (without removing)
 *
 * stack_top starts at -1 (empty stack).
 *
 * =========================================================================
 * BINARY OPERATION CONVENTION (important!)
 * =========================================================================
 *
 * For any two-operand instruction (IR_ADD, IR_SUB, IR_MUL, IR_DIV, IR_MOD,
 * IR_POW):
 *
 *   The LEFT operand was pushed FIRST (it is deeper in the stack).
 *   The RIGHT operand was pushed SECOND (it is on top).
 *
 *   So we pop RIGHT first, then LEFT:
 *     right = pop()
 *     left  = pop()
 *     push(left OP right)
 *
 * This matters for subtraction and division where order is important.
 * Example:  5 - 3
 *   Stack before IR_SUB: [5, 3]   (5 is the left, 3 is the right)
 *   pop() → 3 (right)
 *   pop() → 5 (left)
 *   push(5 - 3 = 2)
 *   Stack after IR_SUB: [2]  ✓
 *
 * =========================================================================
 * FUNCTION CALL CONVENTION
 * =========================================================================
 *
 * For IR_CALL name argc:
 *   Arguments were pushed left-to-right, so arg[argc-1] is on top.
 *   We pop them into a temporary array right-to-left:
 *     for (i = argc-1; i >= 0; i--)  arg_vals[i] = pop()
 *   This gives us arg_vals[0] = first argument, arg_vals[1] = second, etc.
 *
 * =========================================================================
 * TYPE PROMOTION
 * =========================================================================
 *
 * Our calculator supports both int and float values.  When mixing types,
 * the result is always float (just like C):
 *   int + int   = int
 *   int + float = float
 *   float + float = float
 *
 * Division always produces float (consistent with most calculators).
 * Power always produces float (pow() returns double).
 */

#include "vm.h"
#include <stdio.h>
#include <string.h>
#include <math.h>   /* pow, sqrt, sin, cos, etc. */

/* =========================================================================
 * Stack helpers — internal use only
 * =========================================================================
 *
 * These make the VM code cleaner.  Each one checks for overflow/underflow
 * and sets the error state if something goes wrong.
 */

/*
 * stack_push — Push a value onto the VM's value stack.
 * Returns 1 on success, 0 if the stack is full (overflow).
 */
static int stack_push(VM *vm, SymbolValue value) {
    /* Check that we have not exceeded the stack limit */
    if (vm->stack_top >= VM_STACK_MAX - 1) {
        vm->had_error = 1;
        snprintf(vm->error_msg, sizeof(vm->error_msg),
                 "VM error: stack overflow (max depth %d)", VM_STACK_MAX);
        return 0;
    }
    /* Increment the top-pointer and store the value */
    vm->stack_top++;
    vm->stack[vm->stack_top] = value;
    return 1;
}

/*
 * stack_pop — Remove and return the top value from the stack.
 * Returns 1 on success (writes value to *out), 0 if the stack is empty.
 */
static int stack_pop(VM *vm, SymbolValue *out) {
    /* Check that there is something to pop */
    if (vm->stack_top < 0) {
        vm->had_error = 1;
        snprintf(vm->error_msg, sizeof(vm->error_msg),
                 "VM error: stack underflow (pop from empty stack)");
        return 0;
    }
    /* Copy the top value out and decrement the pointer */
    *out = vm->stack[vm->stack_top];
    vm->stack_top--;
    return 1;
}

/* =========================================================================
 * Type-promotion helpers
 * =========================================================================
 *
 * When both operands are integers and the result is also expressible as
 * an integer, we keep it as an integer.  Otherwise we promote to float.
 *
 * make_int_or_float — given a double result and two SymbolValue operands,
 * return the result as int if both inputs were int, otherwise as float.
 */
static SymbolValue make_int_or_float(double result, SymbolValue a, SymbolValue b) {
    if (!a.is_float && !b.is_float) {
        /* Both inputs were int → keep result as int */
        return symvalue_int((int)result);
    }
    /* At least one input was float → result is float */
    return symvalue_float(result);
}

/* =========================================================================
 * execute_binary_op — handle all arithmetic binary instructions
 * =========================================================================
 *
 * Called by the main dispatch loop for IR_ADD, IR_SUB, IR_MUL, IR_DIV,
 * IR_MOD, IR_POW.
 *
 * Pops right then left from the stack, applies the operation,
 * and pushes the result.
 */
static int execute_binary_op(VM *vm, OpCode op) {
    SymbolValue right, left;

    /* Pop operands in reverse push order: right first, then left */
    if (!stack_pop(vm, &right)) return 0;
    if (!stack_pop(vm, &left))  return 0;

    /* Convert both to double for the actual computation */
    double l = symvalue_to_double(left);
    double r = symvalue_to_double(right);
    double result;

    switch (op) {
        case IR_ADD:
            result = l + r;
            return stack_push(vm, make_int_or_float(result, left, right));

        case IR_SUB:
            result = l - r;
            return stack_push(vm, make_int_or_float(result, left, right));

        case IR_MUL:
            result = l * r;
            return stack_push(vm, make_int_or_float(result, left, right));

        case IR_DIV:
            /* Runtime division-by-zero check (semantic analysis catches
             * the constant case, but x/y where y=0 at runtime reaches here) */
            if (r == 0.0) {
                vm->had_error = 1;
                snprintf(vm->error_msg, sizeof(vm->error_msg),
                         "Runtime error: division by zero");
                return 0;
            }
            /* Division always produces float */
            return stack_push(vm, symvalue_float(l / r));

        case IR_MOD:
            if (r == 0.0) {
                vm->had_error = 1;
                snprintf(vm->error_msg, sizeof(vm->error_msg),
                         "Runtime error: modulo by zero");
                return 0;
            }
            /* fmod handles float modulo; result type follows operands */
            result = fmod(l, r);
            return stack_push(vm, make_int_or_float(result, left, right));

        case IR_POW:
            /* Power always produces float */
            return stack_push(vm, symvalue_float(pow(l, r)));

        default:
            vm->had_error = 1;
            snprintf(vm->error_msg, sizeof(vm->error_msg),
                     "VM error: unknown binary op %d", op);
            return 0;
    }
}

/* =========================================================================
 * execute_call — handle IR_CALL: pop args, call function, push result
 * =========================================================================
 *
 * The IR_CALL instruction carries:
 *   instr->name     — the function name (e.g. "sqrt")
 *   instr->int_val  — the argument count
 *
 * Arguments are on the stack in left-to-right push order, so the
 * LAST argument is on top.  We collect them right-to-left into arg_vals[].
 */
static int execute_call(VM *vm, IRInstruction *instr) {
    int argc = instr->int_val;

    /* Safety guard — the semantic analyser should have caught this,
     * but we protect against future functions with many args too */
    if (argc > 10) {
        vm->had_error = 1;
        snprintf(vm->error_msg, sizeof(vm->error_msg),
                 "VM error: too many arguments for function '%s' (max 10)",
                 instr->name);
        return 0;
    }

    /* Collect arguments into a temporary array.
     *
     * Because args were pushed left-to-right:
     *   arg[0] is deepest, arg[argc-1] is on top.
     *
     * We pop right-to-left to fill arg_vals[0…argc-1] in the correct order.
     */
    double arg_vals[10];
    for (int i = argc - 1; i >= 0; i--) {
        SymbolValue v;
        if (!stack_pop(vm, &v)) return 0;
        arg_vals[i] = symvalue_to_double(v);
    }

    /* Dispatch to the appropriate C math function */
    double result;
    const char *name = instr->name;

    if      (strcmp(name, "sqrt")  == 0 && argc == 1) {
        if (arg_vals[0] < 0) {
            vm->had_error = 1;
            snprintf(vm->error_msg, sizeof(vm->error_msg),
                     "Runtime error: sqrt of negative number");
            return 0;
        }
        result = sqrt(arg_vals[0]);
    }
    else if (strcmp(name, "cbrt")  == 0 && argc == 1) { result = cbrt(arg_vals[0]); }
    else if (strcmp(name, "abs")   == 0 && argc == 1) { result = fabs(arg_vals[0]); }
    else if (strcmp(name, "pow")   == 0 && argc == 2) { result = pow(arg_vals[0], arg_vals[1]); }
    else if (strcmp(name, "sin")   == 0 && argc == 1) { result = sin(arg_vals[0]); }
    else if (strcmp(name, "cos")   == 0 && argc == 1) { result = cos(arg_vals[0]); }
    else if (strcmp(name, "tan")   == 0 && argc == 1) { result = tan(arg_vals[0]); }
    else if (strcmp(name, "log")   == 0 && argc == 1) {
        if (arg_vals[0] <= 0) {
            vm->had_error = 1;
            snprintf(vm->error_msg, sizeof(vm->error_msg),
                     "Runtime error: log of non-positive number");
            return 0;
        }
        result = log(arg_vals[0]);
    }
    else if (strcmp(name, "log10") == 0 && argc == 1) {
        if (arg_vals[0] <= 0) {
            vm->had_error = 1;
            snprintf(vm->error_msg, sizeof(vm->error_msg),
                     "Runtime error: log10 of non-positive number");
            return 0;
        }
        result = log10(arg_vals[0]);
    }
    else if (strcmp(name, "exp")   == 0 && argc == 1) { result = exp(arg_vals[0]); }
    else if (strcmp(name, "floor") == 0 && argc == 1) { result = floor(arg_vals[0]); }
    else if (strcmp(name, "ceil")  == 0 && argc == 1) { result = ceil(arg_vals[0]); }
    else if (strcmp(name, "min")   == 0 && argc == 2) {
        result = (arg_vals[0] < arg_vals[1]) ? arg_vals[0] : arg_vals[1];
    }
    else if (strcmp(name, "max")   == 0 && argc == 2) {
        result = (arg_vals[0] > arg_vals[1]) ? arg_vals[0] : arg_vals[1];
    }
    else {
        /* Unknown function — should have been caught by semantic analysis */
        vm->had_error = 1;
        snprintf(vm->error_msg, sizeof(vm->error_msg),
                 "Runtime error: unknown function '%s'", name);
        return 0;
    }

    /* Push the result onto the stack (all function results are float) */
    return stack_push(vm, symvalue_float(result));
}

/* =========================================================================
 * PUBLIC FUNCTION IMPLEMENTATIONS
 * =========================================================================
 */

/*
 * vm_init — Prepare the VM for execution.
 *
 * Sets the stack to empty (stack_top = -1) and links the symbol table.
 */
void vm_init(VM *vm, SymbolTable *symtable) {
    vm->stack_top = -1;         /* -1 means "no elements on the stack"    */
    vm->symtable  = symtable;
    vm->had_error = 0;
    vm->error_msg[0] = '\0';
}

/*
 * vm_execute — Run an IR program from start to IR_HALT.
 *
 * The main fetch-decode-execute loop.  Reads instructions one at a time,
 * dispatches to the appropriate handler, and stops at IR_HALT or error.
 *
 * After successful execution, exactly one value should be on the stack —
 * the final result of the expression.
 */
VMResult vm_execute(VM *vm, IRProgram *program) {
    VMResult final;
    final.success = 0;
    final.error_msg[0] = '\0';

    /* Reset the stack at the start of each execution.
     * This lets us call vm_execute() multiple times on the same VM
     * (e.g. in a REPL where the user enters many expressions). */
    vm->stack_top = -1;
    vm->had_error = 0;
    vm->error_msg[0] = '\0';

    /* The program counter — our current position in the instruction array */
    int pc = 0;

    /* ── MAIN EXECUTION LOOP ─────────────────────────────────────────── */
    while (pc < program->count) {

        /* FETCH: get the current instruction */
        IRInstruction *instr = &program->instructions[pc];

        /* Advance the program counter BEFORE executing.
         * (For our simple calculator there are no jumps, but it is good
         * practice to increment before executing so that future jump
         * instructions can overwrite pc to go somewhere else.) */
        pc++;

        /* DECODE + EXECUTE: act on the opcode */
        switch (instr->op) {

            /* ── Push integer literal ──────────────────────────────── */
            case IR_PUSH_INT:
                if (!stack_push(vm, symvalue_int(instr->int_val)))
                    goto error;
                break;

            /* ── Push float literal ────────────────────────────────── */
            case IR_PUSH_FLOAT:
                if (!stack_push(vm, symvalue_float(instr->float_val)))
                    goto error;
                break;

            /* ── Binary arithmetic ─────────────────────────────────── */
            case IR_ADD:
            case IR_SUB:
            case IR_MUL:
            case IR_DIV:
            case IR_MOD:
            case IR_POW:
                if (!execute_binary_op(vm, instr->op))
                    goto error;
                break;

            /* ── Unary negation ────────────────────────────────────── */
            case IR_NEG: {
                SymbolValue val;
                if (!stack_pop(vm, &val)) goto error;
                /* Negate: preserve the type (int stays int, float stays float) */
                if (val.is_float) {
                    if (!stack_push(vm, symvalue_float(-val.data.float_value)))
                        goto error;
                } else {
                    if (!stack_push(vm, symvalue_int(-val.data.int_value)))
                        goto error;
                }
                break;
            }

            /* ── Function call ─────────────────────────────────────── */
            case IR_CALL:
                if (!execute_call(vm, instr))
                    goto error;
                break;

            /* ── Load variable ─────────────────────────────────────── */
            case IR_LOAD: {
                /*
                 * Look up the variable in the symbol table and push its value.
                 * If not found → runtime error (undefined variable).
                 */
                Symbol *sym = symtable_lookup(vm->symtable, instr->name);
                if (!sym) {
                    vm->had_error = 1;
                    snprintf(vm->error_msg, sizeof(vm->error_msg),
                             "Runtime error: undefined variable '%s'",
                             instr->name);
                    goto error;
                }
                if (!stack_push(vm, sym->value)) goto error;
                break;
            }

            /* ── Store variable ────────────────────────────────────── */
            case IR_STORE: {
                /*
                 * Pop the top value off the stack, store it in the symbol
                 * table under instr->name, then push the value BACK so the
                 * result is still available after the assignment.
                 */
                SymbolValue val;
                if (!stack_pop(vm, &val)) goto error;

                /* Write to symbol table — creates variable if it doesn't exist */
                if (!symtable_insert(vm->symtable, instr->name, val)) {
                    vm->had_error = 1;
                    snprintf(vm->error_msg, sizeof(vm->error_msg),
                             "Runtime error: symbol table full");
                    goto error;
                }

                /* Push value back so it is available as the expression result */
                if (!stack_push(vm, val)) goto error;
                break;
            }

            /* ── End of program ────────────────────────────────────── */
            case IR_HALT: {
                /*
                 * The program is done.  The final result should be on top
                 * of the stack.  Pop it and return it.
                 */
                SymbolValue result;
                if (!stack_pop(vm, &result)) {
                    /* Empty stack at IR_HALT means the program produced no value */
                    vm->had_error = 1;
                    snprintf(vm->error_msg, sizeof(vm->error_msg),
                             "VM error: no result on stack at HALT");
                    goto error;
                }
                final.success = 1;
                final.value   = result;
                return final;
            }

            default:
                vm->had_error = 1;
                snprintf(vm->error_msg, sizeof(vm->error_msg),
                         "VM error: unknown opcode %d at instruction %d",
                         instr->op, pc - 1);
                goto error;
        }
    }

    /* Fell off the end of the program without hitting IR_HALT — abnormal */
    vm->had_error = 1;
    snprintf(vm->error_msg, sizeof(vm->error_msg),
             "VM error: program ended without HALT");

error:
    /* Copy the error message into the result and return failure */
    strncpy(final.error_msg, vm->error_msg, sizeof(final.error_msg) - 1);
    final.error_msg[sizeof(final.error_msg) - 1] = '\0';
    final.success = 0;
    return final;
}
