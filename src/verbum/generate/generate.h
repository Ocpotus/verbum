#ifndef VERBUM_GENERATE_H
#define VERBUM_GENERATE_H

#include <stdio.h>

#include "../table/table.h"
#include "../grammar/grammar.h"


/* Writes the parser source to source_out (not closed) and the header to verbum.h. */
void verbum_generate(Grammar grammar, ParseTable table, FILE *source_out);


#endif
