/*
 * symbol_table.h  —  Symbol Table for storing variables at runtime
 *
 * =========================================================================
 * WHAT IS A SYMBOL TABLE?
 * =========================================================================
 *
 * A symbol table is a data structure that maps NAMES to VALUES.
 * It is the memory of our calculator — whenever the user assigns a
 * variable (e.g. x = 5), that name-value pair is stored here.
 * When the user later uses x in an expression, we look it up here.
 *
 * In a real compiler, the symbol table also stores:
 *   - Variable types (int, float, string …)
 *   - Scope information (local vs global)
 *   - Whether a variable has been initialised
 *   - Function signatures
 *
 * Our symbol table is intentionally simple: a fixed-size flat array
 * with linear search.  This is easy to understand and fast enough for
 * a calculator with a handful of variables.
 *
 * =========================================================================
 * WHERE IT FITS IN THE PIPELINE
 * =========================================================================
 *
 *   Semantic Analyser  — (we do NOT store things here; variables are
 *                          checked at evaluation time in our design)
 *   IR Compiler        — reads symbol table for nothing; just emits
 *                          OP_LOAD / OP_STORE instructions
 *   Virtual Machine    — READS variables via OP_LOAD
 *                        WRITES variables via OP_STORE
 *
 * The symbol table is SHARED across all expressions in an interactive
 * session.  If the user types  x = 5  and then  x + 1 , the second
 * expression can still see x because both use the same SymbolTable.
 */

#ifndef SYMBOL_TABLE_H
#define SYMBOL_TABLE_H

/* =========================================================================
 * SymbolKind  —  what kind of symbol this is
 * =========================================================================
 * We only support variables right now.  A future version might add
 * constants (pi, e) or user-defined functions.
 */
typedef enum {
    SYM_VARIABLE,   /* A user-defined variable: x = 5        */
    SYM_CONSTANT    /* A built-in constant (reserved for future use) */
} SymbolKind;

/* =========================================================================
 * SymbolValue  —  a value that can be either int or float
 * =========================================================================
 *
 * Our calculator supports two numeric types.  Instead of storing a type
 * tag alongside every number everywhere, we pack it into this struct.
 *
 *   is_float == 0  →  use data.int_value
 *   is_float == 1  →  use data.float_value
 *
 * This is called a "tagged union" — the tag (is_float) tells you which
 * field of the union is valid.
 */
typedef struct {
    int is_float;           /* 0 = integer, 1 = floating-point       */
    union {
        int    int_value;   /* Used when is_float == 0               */
        double float_value; /* Used when is_float == 1               */
    } data;
} SymbolValue;

/* =========================================================================
 * Symbol  —  one entry in the symbol table
 * =========================================================================
 * Stores everything we know about one variable.
 */
typedef struct {
    char        name[32];  /* The variable's name (e.g. "x", "result") */
    SymbolKind  kind;      /* SYM_VARIABLE or SYM_CONSTANT             */
    SymbolValue value;     /* The current value of the variable         */
    int         defined;   /* 1 if the variable has been assigned a value,
                            * 0 if it was declared but not yet assigned  */
} Symbol;

/* =========================================================================
 * SymbolTable  —  the complete table of all known variables
 * =========================================================================
 *
 * A fixed-size array of Symbol structs.  We search it linearly.
 * MAX_SYMBOLS of 100 is more than enough for any interactive session.
 */
#define MAX_SYMBOLS 100

typedef struct {
    Symbol symbols[MAX_SYMBOLS]; /* The flat array of all symbols   */
    int    count;                /* How many symbols are stored now  */
} SymbolTable;

/* =========================================================================
 * PUBLIC FUNCTIONS
 * =========================================================================
 */

/*
 * symtable_init — Prepare a fresh, empty symbol table.
 * Call this once before any other symbol table function.
 */
void symtable_init(SymbolTable *table);

/*
 * symtable_lookup — Find a symbol by name.
 *
 * Searches the table linearly for a symbol whose name matches.
 *
 * Returns a pointer to the Symbol struct (so the caller can read or
 * update its value), or NULL if no such symbol exists.
 *
 * NOTE: The returned pointer is valid only as long as no insert happens
 * (inserting can shift entries if we ever use a hash table instead).
 */
Symbol* symtable_lookup(SymbolTable *table, const char *name);

/*
 * symtable_insert — Add a new variable, or update an existing one.
 *
 * If a symbol with the given name already exists, its value is updated.
 * If it does not exist, a new entry is added.
 *
 * Returns 1 on success, 0 if the table is full (MAX_SYMBOLS reached).
 */
int symtable_insert(SymbolTable *table, const char *name, SymbolValue value);

/*
 * symtable_exists — Check if a variable name is defined.
 * Returns 1 if found, 0 if not.
 */
int symtable_exists(SymbolTable *table, const char *name);

/*
 * symtable_print — Print all variables to stdout (for the "vars" command).
 */
void symtable_print(SymbolTable *table);

/*
 * symvalue_int   — Convenience: create a SymbolValue holding an integer.
 * symvalue_float — Convenience: create a SymbolValue holding a float.
 */
SymbolValue symvalue_int(int value);
SymbolValue symvalue_float(double value);

/*
 * symvalue_to_double — Convert any SymbolValue to a C double.
 *
 * Used whenever we need to do floating-point arithmetic regardless of
 * whether the value is stored as int or float.
 */
double symvalue_to_double(SymbolValue value);

#endif /* SYMBOL_TABLE_H */
