#ifndef VERBUM_GENERATE_BOILER_PLATE_H
#define VERBUM_GENERATE_BOILER_PLATE_H


/* lexer_declarations
 *
 * Emitted before the lexer tables, everything the tables and the driver need declared
 */
extern const char * const lexer_declarations;

/* lexer_driver
 *
 * Emitted after the lexer tables, a maximal munch driver over them
 */
extern const char * const lexer_driver;

/* parser_declarations
 *
 * Emitted before the per nonterminal reduce functions
 */
extern const char * const parser_declarations;

/* parser_driver
 *
 * Emitted after parser_reduce, the shift reduce loop over the tables
 */
extern const char * const parser_driver;

/* includes
 *
 * Emitted at the top of the file
 */
extern const char * const includes;

/* table_definitions
 *
 * Emitted at the start of table generation
 */
extern const char *const table_definitions;

extern const char * const ast_definitions;

#endif
