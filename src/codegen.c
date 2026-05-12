/*
 * codegen.c  —  Code Generator implementation
 *
 * =========================================================================
 * OVERVIEW
 * =========================================================================
 *
 * This file implements the translation from our IR instruction list into
 * a valid C source file.  The approach is a single-pass translation:
 *
 *   1. Pre-scan  — walk the IR once to collect variable names (from
 *                  IR_STORE instructions).  We need these upfront so we
 *                  can emit   double x = 0.0;   declarations at the top
 *                  of main() before any instructions use them.
 *
 *   2. Emit header  — write the #include lines and open main().
 *
 *   3. Emit instructions  — for each IR instruction, write the matching
 *                           C statement(s).  Each statement is prefixed
 *                           with a comment showing the original IR line,
 *                           so the reader can trace the mapping.
 *
 *   4. Emit footer  — close main() with return 0.
 *
 * =========================================================================
 * INSTRUCTION → C TRANSLATION TABLE
 * =========================================================================
 *
 *   IR Instruction          Generated C
 *   ──────────────────────────────────────────────────────────────────────
 *   IR_PUSH_INT  n     →    stack[++top] = n.0;
 *   IR_PUSH_FLOAT f    →    stack[++top] = f;
 *   IR_ADD             →    { double _r = stack[top--]; stack[top] += _r; }
 *   IR_SUB             →    { double _r = stack[top--]; stack[top] -= _r; }
 *   IR_MUL             →    { double _r = stack[top--]; stack[top] *= _r; }
 *   IR_DIV             →    { double _r = stack[top--]; ... stack[top] /= _r; }
 *   IR_MOD             →    { double _r = stack[top--]; ... stack[top] = fmod(...); }
 *   IR_POW             →    { double _r = stack[top--]; stack[top] = pow(...); }
 *   IR_NEG             →    stack[top] = -stack[top];
 *   IR_CALL name 1     →    stack[top] = name(stack[top]);
 *   IR_CALL name 2     →    { double _b = stack[top--]; stack[top] = name(stack[top], _b); }
 *   IR_LOAD  x         →    stack[++top] = x;
 *   IR_STORE x         →    x = stack[top];   (value stays on stack)
 *   IR_HALT            →    printf("Result = %g\n", stack[top]);
 *   ──────────────────────────────────────────────────────────────────────
 *
 * Note on IR_STORE: the VM pops the value, stores it, then pushes it back.
 * We model that in C by simply reading stack[top] without decrementing top
 * — the value stays on the stack, which is equivalent.
 */

#include "codegen.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/* ─────────────────────────────────────────────────────────────────────────
 * cg_write — append formatted text to the output buffer
 *
 * Works like printf but writes into cg->output starting at cg->pos.
 * Sets had_error if the buffer would overflow.
 * ───────────────────────────────────────────────────────────────────────── */
static void cg_write(CodeGen *cg, const char *fmt, ...) {
    if (cg->had_error) return; /* Stop writing once an error has occurred */

    va_list args;
    va_start(args, fmt);

    /* How many bytes remain in the buffer? (leave room for '\0') */
    int remaining = CODEGEN_BUFFER_SIZE - cg->pos - 1;
    int written   = vsnprintf(cg->output + cg->pos, remaining, fmt, args);

    va_end(args);

    if (written < 0 || written >= remaining) {
        /* The output would not fit — set the error flag and stop */
        cg->had_error = 1;
        snprintf(cg->error, sizeof(cg->error),
                 "CodeGen: output buffer full (max %d bytes)",
                 CODEGEN_BUFFER_SIZE);
        return;
    }

    cg->pos += written;
}

/* ─────────────────────────────────────────────────────────────────────────
 * add_unique_name — append name to vars[] if not already present
 * ───────────────────────────────────────────────────────────────────────── */
static void add_unique_name(const char *name,
                             char vars[][32], int *count, int max_vars) {
    for (int j = 0; j < *count; j++) {
        if (strcmp(vars[j], name) == 0) return; /* already have it */
    }
    if (*count < max_vars) {
        strncpy(vars[*count], name, 31);
        vars[*count][31] = '\0';
        (*count)++;
    }
}

/* ─────────────────────────────────────────────────────────────────────────
 * collect_stored_vars — collect names that appear in IR_STORE instructions
 *
 * These are variables that this program DEFINES.
 * They will be declared as  double x = 0.0;  at the top of main().
 * ───────────────────────────────────────────────────────────────────────── */
static int collect_stored_vars(IRProgram *program,
                                char vars[][32], int max_vars) {
    int count = 0;
    for (int i = 0; i < program->count; i++) {
        if (program->instructions[i].op == IR_STORE)
            add_unique_name(program->instructions[i].name, vars, &count, max_vars);
    }
    return count;
}

/* ─────────────────────────────────────────────────────────────────────────
 * collect_external_vars — collect names in IR_LOAD but NOT in IR_STORE
 *
 * These are variables that this program READS from the environment
 * (they were set by a previous expression in the REPL, or by the user).
 *
 * In the generated standalone C file, we declare them at the top with a
 * placeholder value and a comment telling the user to fill them in.
 * ───────────────────────────────────────────────────────────────────────── */
static int collect_external_vars(IRProgram *program,
                                  char vars[][32], int max_vars) {
    /* First build the set of stored names so we can exclude them */
    char stored[64][32];
    int  stored_count = collect_stored_vars(program, stored, 64);

    int count = 0;
    for (int i = 0; i < program->count; i++) {
        if (program->instructions[i].op != IR_LOAD) continue;

        const char *name = program->instructions[i].name;

        /* Skip if this name is also STORE'd in this program */
        int is_stored = 0;
        for (int j = 0; j < stored_count; j++) {
            if (strcmp(stored[j], name) == 0) { is_stored = 1; break; }
        }
        if (is_stored) continue;

        add_unique_name(name, vars, &count, max_vars);
    }
    return count;
}

/* ─────────────────────────────────────────────────────────────────────────
 * c_function_name — map our function names to their C math library names
 *
 * Most names are identical (sqrt, sin, cos, …), but "abs" must become
 * "fabs" because the C standard abs() only works on integers.
 * ───────────────────────────────────────────────────────────────────────── */
static const char* c_function_name(const char *name) {
    if (strcmp(name, "abs") == 0) return "fabs";
    return name; /* sqrt, cbrt, sin, cos, tan, log, log10, exp, floor, ceil, pow */
}

/* ─────────────────────────────────────────────────────────────────────────
 * emit_instruction — generate the C statement(s) for one IR instruction
 *
 * Each case writes a C statement prefixed with a comment that shows the
 * original IR instruction, so the reader can see the 1-to-1 mapping.
 * ───────────────────────────────────────────────────────────────────────── */
static void emit_instruction(CodeGen *cg, IRInstruction *instr, int idx,
                              const char vars[][32], int var_count) {
    switch (instr->op) {

        /* ── Push integer literal ────────────────────────────────────── */
        case IR_PUSH_INT:
            /*
             * Increment top first (pre-increment), then store the value.
             * We cast to double (the .0 suffix) so the stack is always double.
             */
            cg_write(cg, "    /* %02d: PUSH_INT  %4d  */  stack[++top] = %d.0;\n",
                     idx, instr->int_val, instr->int_val);
            break;

        /* ── Push float literal ──────────────────────────────────────── */
        case IR_PUSH_FLOAT:
            cg_write(cg, "    /* %02d: PUSH_FLOAT %6g */  stack[++top] = %g;\n",
                     idx, instr->float_val, instr->float_val);
            break;

        /* ── Addition ────────────────────────────────────────────────── */
        case IR_ADD:
            /*
             * Pop right (_r), leave left on top, add:
             *   stack: [..., left, right]
             *   _r = right (popped)
             *   stack[top] = left + right
             */
            cg_write(cg, "    /* %02d: ADD              */  "
                     "{ double _r = stack[top--]; stack[top] += _r; }\n", idx);
            break;

        /* ── Subtraction ─────────────────────────────────────────────── */
        case IR_SUB:
            /* Same pattern: left is deeper, right (_r) is on top */
            cg_write(cg, "    /* %02d: SUB              */  "
                     "{ double _r = stack[top--]; stack[top] -= _r; }\n", idx);
            break;

        /* ── Multiplication ──────────────────────────────────────────── */
        case IR_MUL:
            cg_write(cg, "    /* %02d: MUL              */  "
                     "{ double _r = stack[top--]; stack[top] *= _r; }\n", idx);
            break;

        /* ── Division ────────────────────────────────────────────────── */
        case IR_DIV:
            /*
             * Division gets a runtime zero-check in the generated code.
             * The semantic analyser already caught constant /0 cases,
             * but the generated code runs standalone — it needs its own guard.
             */
            cg_write(cg, "    /* %02d: DIV              */  "
                     "{ double _r = stack[top--];\n", idx);
            cg_write(cg, "    /*                        */    "
                     "if (_r == 0.0) { fprintf(stderr, \"Error: division by zero\\n\"); return 1; }\n");
            cg_write(cg, "    /*                        */    "
                     "stack[top] /= _r; }\n");
            break;

        /* ── Modulo ──────────────────────────────────────────────────── */
        case IR_MOD:
            /* fmod() handles floating-point modulo in C */
            cg_write(cg, "    /* %02d: MOD              */  "
                     "{ double _r = stack[top--];\n", idx);
            cg_write(cg, "    /*                        */    "
                     "if (_r == 0.0) { fprintf(stderr, \"Error: modulo by zero\\n\"); return 1; }\n");
            cg_write(cg, "    /*                        */    "
                     "stack[top] = fmod(stack[top], _r); }\n");
            break;

        /* ── Power ───────────────────────────────────────────────────── */
        case IR_POW:
            cg_write(cg, "    /* %02d: POW              */  "
                     "{ double _r = stack[top--]; stack[top] = pow(stack[top], _r); }\n", idx);
            break;

        /* ── Unary negation ──────────────────────────────────────────── */
        case IR_NEG:
            /* Negate in place — top does not move */
            cg_write(cg, "    /* %02d: NEG              */  "
                     "stack[top] = -stack[top];\n", idx);
            break;

        /* ── Function call ───────────────────────────────────────────── */
        case IR_CALL: {
            int         argc   = instr->int_val;
            const char *fname  = instr->name;
            const char *cfname = c_function_name(fname); /* e.g. "abs" → "fabs" */

            if (argc == 1) {
                /*
                 * Single-argument function: apply in place.
                 * stack[top] = func(stack[top])
                 */
                cg_write(cg, "    /* %02d: CALL %-8s 1  */  "
                         "stack[top] = %s(stack[top]);\n",
                         idx, fname, cfname);
            } else if (strcmp(fname, "min") == 0) {
                /* min has no 2-arg version in standard C — use ternary */
                cg_write(cg, "    /* %02d: CALL min      2  */  "
                         "{ double _b = stack[top--];"
                         " stack[top] = stack[top] < _b ? stack[top] : _b; }\n", idx);
            } else if (strcmp(fname, "max") == 0) {
                cg_write(cg, "    /* %02d: CALL max      2  */  "
                         "{ double _b = stack[top--];"
                         " stack[top] = stack[top] > _b ? stack[top] : _b; }\n", idx);
            } else {
                /*
                 * Generic 2-argument function (currently only pow):
                 *   _b = right arg (on top)
                 *   stack[top] = left arg → replace with func(left, right)
                 */
                cg_write(cg, "    /* %02d: CALL %-8s 2  */  "
                         "{ double _b = stack[top--]; stack[top] = %s(stack[top], _b); }\n",
                         idx, fname, cfname);
            }
            break;
        }

        /* ── Load variable ───────────────────────────────────────────── */
        case IR_LOAD:
            /*
             * Push the C variable onto the stack.
             * The C variable was declared at the top of main().
             */
            cg_write(cg, "    /* %02d: LOAD  %-10s */  stack[++top] = %s;\n",
                     idx, instr->name, instr->name);
            break;

        /* ── Store variable ──────────────────────────────────────────── */
        case IR_STORE:
            /*
             * Copy the top-of-stack into the C variable.
             * We do NOT decrement top — the value stays on the stack,
             * matching the VM's behaviour (store then push back).
             *
             * So after STORE x:  x holds the value, AND stack[top] == x.
             */
            cg_write(cg, "    /* %02d: STORE %-10s */  %s = stack[top];\n",
                     idx, instr->name, instr->name);
            break;

        /* ── End of program ──────────────────────────────────────────── */
        case IR_HALT:
            /*
             * Print the final result.
             *
             * If the program had a STORE (it was an assignment like x = 5),
             * we show  "x = <value>".
             * Otherwise (plain expression like 2 + 3), we show "Result = <value>".
             *
             * Either way, the answer is always at stack[top].
             */
            cg_write(cg, "    /* %02d: HALT             */  ", idx);
            if (var_count > 0) {
                cg_write(cg, "printf(\"%s = %%g\\n\", stack[top]);\n", vars[0]);
            } else {
                cg_write(cg, "printf(\"Result = %%g\\n\", stack[top]);\n");
            }
            break;

        default:
            cg_write(cg, "    /* %02d: UNKNOWN opcode   */  /* unsupported */\n", idx);
            break;
    }
}

/* =========================================================================
 * PUBLIC FUNCTION IMPLEMENTATIONS
 * =========================================================================
 */

/*
 * codegen_init — Reset a CodeGen to an empty state.
 */
void codegen_init(CodeGen *cg) {
    cg->pos       = 0;
    cg->had_error = 0;
    cg->error[0]  = '\0';
    cg->output[0] = '\0';
}

/*
 * codegen_generate — Translate a complete IRProgram into C source code.
 *
 * Two-pass approach:
 *   Pass 1: collect variable names (needed for declarations at top of main)
 *   Pass 2: emit header, declarations, one C statement per IR instruction,
 *           and the closing brace.
 */
int codegen_generate(CodeGen *cg, IRProgram *program, const char *source_expr) {

    /* ── Pass 1: collect variable names ─────────────────────────────── */
    char stored_vars[64][32];   /* variables defined (STORE'd) here     */
    char external_vars[64][32]; /* variables read (LOAD'd) from outside  */
    int  stored_count   = collect_stored_vars(program, stored_vars, 64);
    int  external_count = collect_external_vars(program, external_vars, 64);


    /* ── File header ─────────────────────────────────────────────────── */
    cg_write(cg, "/* =================================================================\n");
    cg_write(cg, " * Generated by Calculator 9  —  Code Generator\n");
    cg_write(cg, " *\n");
    cg_write(cg, " * Source expression: %s\n", source_expr);
    cg_write(cg, " *\n");
    cg_write(cg, " * Compile:  gcc -o result generated.c -lm\n");
    cg_write(cg, " * Run:      ./result\n");
    cg_write(cg, " * ================================================================= */\n");
    cg_write(cg, "#include <stdio.h>\n");
    cg_write(cg, "#include <math.h>    /* sqrt, pow, sin, fabs, fmod, ... */\n");
    cg_write(cg, "\n");

    /* ── main() opening ──────────────────────────────────────────────── */
    cg_write(cg, "int main(void) {\n");
    cg_write(cg, "\n");
    cg_write(cg, "    /*\n");
    cg_write(cg, "     * The value stack — mirrors the VM's runtime stack.\n");
    cg_write(cg, "     * 'top' starts at -1 (empty).  Instructions push and pop\n");
    cg_write(cg, "     * values here exactly as the VM does at runtime.\n");
    cg_write(cg, "     */\n");
    cg_write(cg, "    double stack[256];\n");
    cg_write(cg, "    int    top = -1;\n");

    /* ── Variable declarations ───────────────────────────────────────── */
    if (stored_count > 0 || external_count > 0) {
        cg_write(cg, "\n");
    }

    if (stored_count > 0) {
        cg_write(cg, "    /* Variables assigned in this program */\n");
        for (int i = 0; i < stored_count; i++) {
            cg_write(cg, "    double %s = 0.0;\n", stored_vars[i]);
        }
    }

    if (external_count > 0) {
        cg_write(cg, "\n");
        cg_write(cg, "    /*\n");
        cg_write(cg, "     * External variables — these were set by earlier expressions\n");
        cg_write(cg, "     * in the REPL.  Set them to the correct values before compiling.\n");
        cg_write(cg, "     */\n");
        for (int i = 0; i < external_count; i++) {
            cg_write(cg, "    double %s = 0.0; /* <-- set this value */\n",
                     external_vars[i]);
        }
    }

    /* ── Generated instructions ──────────────────────────────────────── */
    cg_write(cg, "\n");
    cg_write(cg, "    /* ── IR instructions translated to C ───────────────────── */\n");

    for (int i = 0; i < program->count; i++) {
        emit_instruction(cg, &program->instructions[i], i,
                         (const char (*)[32])stored_vars, stored_count);
        if (cg->had_error) return 0;
    }

    /* ── main() footer ───────────────────────────────────────────────── */
    cg_write(cg, "\n");
    cg_write(cg, "    return 0;\n");
    cg_write(cg, "}\n");

    return !cg->had_error;
}

/*
 * codegen_print — Print the generated C code to stdout.
 */
void codegen_print(CodeGen *cg) {
    printf("%s", cg->output);
}

/*
 * codegen_write_file — Write the generated C code to a named file.
 */
int codegen_write_file(CodeGen *cg, const char *filename) {
    FILE *f = fopen(filename, "w");
    if (!f) {
        snprintf(cg->error, sizeof(cg->error),
                 "CodeGen: cannot open '%s' for writing", filename);
        return 0;
    }
    fprintf(f, "%s", cg->output);
    fclose(f);
    return 1;
}
