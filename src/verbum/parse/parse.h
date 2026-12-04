#ifndef VERBUM_PARSE_H
#define VERBUM_PARSE_H

#include "../lexer/lexer.h"
#include "../grammar/grammar.h"


/* Constructs a grammar from a vector of raw rules
 *
 * NOTES:
 * 	the grammar borrows lexemes from the Lexer that produced the rules,
 * 	delete the Grammar before the Lexer
 */
Grammar parse(Lexer *lexer);


#endif
