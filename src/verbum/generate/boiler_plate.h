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
 * Emitted before the driver, reducing by a production
 */
extern const char * const parser_declarations;

/* parser_driver
 *
 * Emitted after parser_declarations, the shift reduce loop over the tables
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

/* ast_definitions
 *
 * Public token types, emitted in the header after VerbumTokenType
 */
extern const char * const ast_definitions;

/* ast_node_definition
 *
 * The private node every symbol is stored as, emitted after the table constants
 */
extern const char * const ast_node_definition;

/* api_declarations
 *
 * Public interface, emitted in the header after the public types
 */
extern const char * const api_declarations;

/* api_definitions
 *
 * Implementation of the public interface, emitted after the parser
 */
extern const char * const api_definitions;

#endif
