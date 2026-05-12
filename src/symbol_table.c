/*
 * symbol_table.c  —  Symbol Table implementation
 *
 * A flat array of Symbol structs searched linearly by name.
 * Simple but perfectly adequate for a calculator with a few dozen variables.
 *
 * Lookup:  O(n)   — scan from index 0 until name matches or end reached
 * Insert:  O(n)   — check for existing entry first, then append
 * Space:   O(1)   — fixed-size array, no dynamic memory
 */

#include "symbol_table.h"
#include <stdio.h>
#include <string.h>

/* ─────────────────────────────────────────────────────────────────────────
 * symtable_init — initialise an empty symbol table
 * ───────────────────────────────────────────────────────────────────────── */
void symtable_init(SymbolTable *table) {
    table->count = 0; /* No symbols yet */
}

/* ─────────────────────────────────────────────────────────────────────────
 * symtable_lookup — find a symbol by name, or return NULL
 *
 * Linear scan through all stored symbols.
 * Returns a pointer into the table's array, so the caller can read or
 * update the symbol's value directly.
 * ───────────────────────────────────────────────────────────────────────── */
Symbol* symtable_lookup(SymbolTable *table, const char *name) {
    for (int i = 0; i < table->count; i++) {
        if (strcmp(table->symbols[i].name, name) == 0) {
            return &table->symbols[i]; /* Found — return pointer */
        }
    }
    return NULL; /* Not found */
}

/* ─────────────────────────────────────────────────────────────────────────
 * symtable_insert — add a new variable or update an existing one
 *
 * If the variable already exists, its value is updated in place.
 * If it does not exist, a new entry is appended at the end.
 *
 * Returns 1 on success, 0 if the table is full.
 * ───────────────────────────────────────────────────────────────────────── */
int symtable_insert(SymbolTable *table, const char *name, SymbolValue value) {
    /* Check if the variable already exists — if so, update it */
    Symbol *existing = symtable_lookup(table, name);
    if (existing) {
        existing->value   = value;
        existing->defined = 1;
        return 1;
    }

    /* New variable — check that there is room */
    if (table->count >= MAX_SYMBOLS) {
        return 0; /* Table is full */
    }

    /* Append a new entry at the current end of the array */
    Symbol *sym = &table->symbols[table->count];
    strncpy(sym->name, name, sizeof(sym->name) - 1);
    sym->name[sizeof(sym->name) - 1] = '\0';
    sym->kind    = SYM_VARIABLE;
    sym->value   = value;
    sym->defined = 1;

    table->count++;
    return 1;
}

/* ─────────────────────────────────────────────────────────────────────────
 * symtable_exists — quick check for whether a name is defined
 * ───────────────────────────────────────────────────────────────────────── */
int symtable_exists(SymbolTable *table, const char *name) {
    return symtable_lookup(table, name) != NULL;
}

/* ─────────────────────────────────────────────────────────────────────────
 * symtable_print — print all variables to stdout (for the "vars" command)
 * ───────────────────────────────────────────────────────────────────────── */
void symtable_print(SymbolTable *table) {
    printf("\n");
    printf("╔════════════════════════════════════════╗\n");
    printf("║        SYMBOL TABLE                    ║\n");
    printf("╚════════════════════════════════════════╝\n");
    printf("\n");

    if (table->count == 0) {
        printf("  (empty — no variables defined yet)\n");
    } else {
        printf("  %-15s %-10s %s\n", "Name", "Type", "Value");
        printf("  %-15s %-10s %s\n", "────", "────", "─────");

        for (int i = 0; i < table->count; i++) {
            Symbol *sym = &table->symbols[i];
            printf("  %-15s ", sym->name);
            if (sym->value.is_float)
                printf("%-10s %.6f\n", "float", sym->value.data.float_value);
            else
                printf("%-10s %d\n",   "int",   sym->value.data.int_value);
        }
    }
    printf("\n");
}

/* ─────────────────────────────────────────────────────────────────────────
 * symvalue_int — convenience constructor for an integer SymbolValue
 * ───────────────────────────────────────────────────────────────────────── */
SymbolValue symvalue_int(int value) {
    SymbolValue sv;
    sv.is_float        = 0;
    sv.data.int_value  = value;
    return sv;
}

/* ─────────────────────────────────────────────────────────────────────────
 * symvalue_float — convenience constructor for a float SymbolValue
 * ───────────────────────────────────────────────────────────────────────── */
SymbolValue symvalue_float(double value) {
    SymbolValue sv;
    sv.is_float          = 1;
    sv.data.float_value  = value;
    return sv;
}

/* ─────────────────────────────────────────────────────────────────────────
 * symvalue_to_double — convert any SymbolValue to a C double
 *
 * Used whenever the VM needs to do floating-point arithmetic regardless
 * of whether a value is stored as int or float.
 * ───────────────────────────────────────────────────────────────────────── */
double symvalue_to_double(SymbolValue value) {
    return value.is_float ? value.data.float_value
                          : (double)value.data.int_value;
}
