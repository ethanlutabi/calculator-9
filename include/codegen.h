/*
 * codegen.h  —  Code Generator: translates IR into C source code
 *
 * =========================================================================
 * WHAT IS CODE GENERATION?
 * =========================================================================
 *
 * Code generation is the FINAL stage of the compiler pipeline.
 * Instead of executing the IR directly (what the VM does), the code
 * generator translates each IR instruction into an equivalent line of C.
 *
 * The result is a complete .c file that:
 *   - Can be compiled with:  gcc -o result generated.c -lm
 *   - Runs independently — it no longer needs our interpreter at all
 *   - Produces the exact same answer the VM would produce
 *
 * =========================================================================
 * THE FULL PIPELINE (calculator 9)
 * =========================================================================
 *
 *   Source code
 *     └─► Lexer            →  tokens
 *           └─► Parser     →  AST
 *                 └─► Semantic Analyser  →  validated AST
 *                           └─► IR Compiler  →  IRProgram
 *                                     ├─► VM          →  result (execute now)
 *                                     └─► Code Gen    →  generated.c  ← NEW
 *
 * Notice: the IR has TWO backends now.  The same IR can be either:
 *   (a) executed immediately by the VM, or
 *   (b) translated into standalone C code by the code generator.
 *
 * This is exactly how real compilers work — LLVM, GCC, and Clang all
 * separate the front end (parsing, analysis, IR) from the back end
 * (code generation for x86, ARM, WebAssembly, etc.).
 *
 * =========================================================================
 * HOW THE GENERATED C WORKS
 * =========================================================================
 *
 * The generated C mimics the VM exactly:
 *   - It has a double stack[256] array, just like the VM's value stack.
 *   - Each IR instruction becomes one or two C statements.
 *   - Variable declarations are added at the top for any STORE'd names.
 *
 * Example: for the input  z = sqrt(9) + 1
 *
 *   IR instructions        Generated C
 *   ──────────────────────────────────────────────────────────────
 *   IR_PUSH_INT  9    →    stack[++top] = 9.0;
 *   IR_CALL sqrt 1    →    stack[top] = sqrt(stack[top]);
 *   IR_PUSH_INT  1    →    stack[++top] = 1.0;
 *   IR_ADD            →    { double _r = stack[top--]; stack[top] += _r; }
 *   IR_STORE     z    →    z = stack[top];
 *   IR_HALT           →    printf("z = %g\n", stack[top]);
 *
 * =========================================================================
 * WHY GENERATE C AND NOT ASSEMBLY?
 * =========================================================================
 *
 * Generating x86 or ARM assembly would be more "authentic", but it requires
 * knowing the exact register layout, calling conventions, and system ABI
 * for each target platform.
 *
 * Generating C instead gives us:
 *   - Portability: the same generated C compiles on any platform
 *   - Readability: a human can easily read and understand the output
 *   - Correctness: the C compiler handles all the low-level details for us
 *   - Education: the mapping from IR instruction to C statement is 1-to-1
 *
 * This technique — generating C from an IR — is called "C as a portable
 * assembly language", and is used by real compilers (Cython, early C++
 * compilers, and many others).
 */

#ifndef CODEGEN_H
#define CODEGEN_H

#include "ir.h"    /* We translate from IRProgram to C */
#include <stddef.h>

/* =========================================================================
 * Buffer size for the generated C code
 * =========================================================================
 *
 * 64 KB is more than enough for any expression our calculator can produce.
 * A typical generated file is under 100 lines.
 */
#define CODEGEN_BUFFER_SIZE 65536

/* =========================================================================
 * CodeGen  —  state for the code generator
 * =========================================================================
 *
 * The generator writes into a single large string buffer (output[]).
 * When done, the caller can either print it or write it to a file.
 */
typedef struct {
    char output[CODEGEN_BUFFER_SIZE]; /* The generated C source code      */
    int  pos;                         /* Current write position in output  */
    int  had_error;                   /* 1 if an error occurred            */
    char error[256];                  /* Error message if had_error == 1   */
} CodeGen;

/* =========================================================================
 * PUBLIC FUNCTIONS
 * =========================================================================
 */

/*
 * codegen_init — Initialise a CodeGen before use.
 * Clears the output buffer and resets the error state.
 */
void codegen_init(CodeGen *cg);

/*
 * codegen_generate — Translate an IRProgram into C source code.
 *
 * Parameters:
 *   cg          — The CodeGen to write into.
 *   program     — The compiled IR to translate.
 *   source_expr — The original source string (used only as a comment).
 *
 * Returns 1 on success, 0 if the buffer overflowed or another error occurred.
 * On failure, cg->error holds the reason.
 */
int codegen_generate(CodeGen *cg, IRProgram *program, const char *source_expr);

/*
 * codegen_print — Print the generated C code to stdout.
 */
void codegen_print(CodeGen *cg);

/*
 * codegen_write_file — Write the generated C code to a file.
 *
 * Returns 1 on success, 0 if the file could not be opened.
 */
int codegen_write_file(CodeGen *cg, const char *filename);

#endif /* CODEGEN_H */
