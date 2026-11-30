#define _GNU_SOURCE
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "../../lib/log.c/log.h"
#include "../../lib/c-vector/cvector.h"

#include "../table/table.h"
#include "../grammar/grammar.h"
#include "../rule/rule.h"
#include "../symbol/symbol.h"
#include "../definition/definition.h"
#include "../dfa/dfa.h"

#include "boiler_plate.h"

#include "generate.h"


typedef struct Context {
	struct {
		char *buffer;
		size_t len;
		FILE *fp;
	} includes_out;
	struct {
		char *buffer;
		size_t len;
		FILE *fp;
	} table_out;
	struct {
		char *buffer;
		size_t len;
		FILE *fp;
	} symbol_out;
	struct {
		char *buffer;
		size_t len;
		FILE *fp;
	} ast_out;
	struct {
		char *buffer;
		size_t len;
		FILE *fp;
	} parser_out;
	struct {
		char *buffer;
		size_t len;
		FILE *fp;
	} lexer_out;
	struct {
		char *buffer;
		size_t len;
		FILE *fp;
	} api_out;
	FILE *source_file;
	FILE *header_file;
} Context;

static void generate_includes(Context ctx);
static void generate_table(Context ctx, Grammar grammar, ParseTable table);
static void print_symbol(FILE *fp, Symbol s);
static void print_symbols(Context ctx, Grammar g);
static void generate_token_types(FILE *fp, Grammar g);
static void generate_ast(Context context);
static void generate_lexer(Context context, DFATable table);
static void generate_parser(Context context);
static void generate_ast_types(FILE *fp, Grammar grammar);
static void generate_header(Context context, Grammar grammar);
static size_t children_depth(Grammar grammar, Symbol identifier);
static void generate_api(Context context);

void verbum_generate(cvector(RawRule) raw_rules, Grammar grammar, ParseTable table) {
	(void) raw_rules;
	Context context = { 0 };

	context.includes_out.fp = open_memstream(&context.includes_out.buffer, &context.includes_out.len);
	context.table_out.fp = open_memstream(&context.table_out.buffer, &context.table_out.len);
	context.symbol_out.fp = open_memstream(&context.symbol_out.buffer, &context.symbol_out.len);
	context.parser_out.fp = open_memstream(&context.parser_out.buffer, &context.parser_out.len);
	context.lexer_out.fp = open_memstream(&context.lexer_out.buffer, &context.lexer_out.len);
	context.ast_out.fp = open_memstream(&context.ast_out.buffer, &context.ast_out.len);
	context.api_out.fp = open_memstream(&context.api_out.buffer, &context.api_out.len);
	context.source_file = fopen("verbum.c", "w+");
	context.header_file = fopen("verbum.h", "w+");

	if(context.includes_out.fp == NULL || context.table_out.fp == NULL || context.symbol_out.fp == NULL ||
	   context.parser_out.fp == NULL || context.lexer_out.fp == NULL || context.ast_out.fp == NULL ||
	   context.api_out.fp == NULL || context.source_file == NULL || context.header_file == NULL) {
		// Error;
		return;
	}

	generate_includes(context);
	generate_table(context, grammar, table);
	print_symbols(context, grammar);
	generate_ast(context);

	DFA dfa;

	if(dfa_build(grammar, &dfa)) {
		DFATable lexer_table;

		dfa_table_build(dfa, &lexer_table);
		generate_lexer(context, lexer_table);
		dfa_table_delete(&lexer_table);
	} else {
		log_error("lexer not generated, the grammar's lexical rules are invalid");
	}

	dfa_delete(&dfa);
	generate_parser(context);
	generate_header(context, grammar);
	generate_api(context);

	fclose(context.header_file);
	fclose(context.includes_out.fp);
	fclose(context.table_out.fp);
	fclose(context.symbol_out.fp);
	fclose(context.parser_out.fp);
	fclose(context.lexer_out.fp);
	fclose(context.ast_out.fp);
	fclose(context.api_out.fp);

	if((context.includes_out.len > fwrite(context.includes_out.buffer, 1, context.includes_out.len, context.source_file)) ||
	   (context.table_out.len > fwrite(context.table_out.buffer, 1, context.table_out.len, context.source_file)) ||
	   (context.symbol_out.len > fwrite(context.symbol_out.buffer, 1, context.symbol_out.len, context.source_file)) ||
	   (context.ast_out.len > fwrite(context.ast_out.buffer, 1, context.ast_out.len, context.source_file)) ||
	   (context.lexer_out.len > fwrite(context.lexer_out.buffer, 1, context.lexer_out.len, context.source_file)) ||
	   (context.parser_out.len > fwrite(context.parser_out.buffer, 1, context.parser_out.len, context.source_file)) ||
	   (context.api_out.len > fwrite(context.api_out.buffer, 1, context.api_out.len, context.source_file))) {
		// Error
	}

	fclose(context.source_file);
	free(context.includes_out.buffer);
	free(context.table_out.buffer);
	free(context.symbol_out.buffer);
	free(context.ast_out.buffer);
	free(context.lexer_out.buffer);
	free(context.parser_out.buffer);
	free(context.api_out.buffer);
}

static void generate_includes(Context ctx) {
	fputs(includes, ctx.includes_out.fp);
}

static void generate_table(Context ctx, Grammar grammar, ParseTable table) {
	FILE *fp = ctx.table_out.fp;
	// C has no empty arrays, a node without children still gets one unused slot
	size_t max_production_length = 1;

	for(size_t i = 0; i < table.num_productions; i += 1) {
		if(table.productions[i].length > max_production_length) {
			max_production_length = table.productions[i].length;
		}
	}

	fputs(table_definitions, fp);
	fprintf(fp, "#define ACTION_TABLE_COLUMNS %zu\n", (size_t) table.num_terminals + 1);
	fprintf(fp, "#define GOTO_TABLE_COLUMNS %zu\n", (size_t) table.num_nonterminals);
	fprintf(fp, "#define NUM_PRODUCTIONS %zu\n", (size_t) table.num_productions);
	fprintf(fp, "#define NUM_NONTERMINALS %zu\n", (size_t) table.num_nonterminals);
	fprintf(fp, "#define MAX_PRODUCTION_LENGTH %zu\n", max_production_length);
	fprintf(fp, "static const ParseTableAction action_table[%zu * ACTION_TABLE_COLUMNS] = {\n", (size_t) table.num_states);

	for(size_t state_index = 0; state_index < table.num_states; state_index += 1) {
		// One past the last terminal is the end of input
		for(size_t terminal_index = 0; terminal_index <= table.num_terminals; terminal_index += 1) {
			ParseTableAction action = parse_table_action_at(&table, state_index, terminal_index);

			fprintf(fp, "0x%08X, ", action);
		}

		fprintf(fp, "\n");
	}

	fprintf(fp, "};\n");
	fprintf(fp, "static const ParseTableGoto goto_table[%zu * GOTO_TABLE_COLUMNS] = {\n", (size_t) table.num_states);

	for(size_t state_index = 0; state_index < table.num_states; state_index += 1) {
		for(size_t nonterminal_index = 0; nonterminal_index < table.num_nonterminals; nonterminal_index += 1) {
			ParseTableGoto g0t0 = parse_table_goto_at(&table, state_index, nonterminal_index);

			fprintf(fp, "0x%08X, ", g0t0);
		}

		fprintf(fp, "\n");
	}

	fprintf(fp, "};\n");

	// C has no empty arrays, a grammar without productions gets one unused entry
	size_t num_entries = table.num_productions > 0 ? table.num_productions : 1;

	fprintf(fp, "/* pop_count\n");
	fprintf(fp, " *\n");
	fprintf(fp, " * Symbols on the right hand side of each production, the entries a reduce pops off both stacks\n");
	fprintf(fp, " */\n");
	fprintf(fp, "static const uint32_t pop_count[%zu] = {\n", num_entries);

	for(size_t i = 0; i < num_entries; i += 1) {
		fprintf(fp, "\t%zu,\n", table.num_productions > 0 ? table.productions[i].length : (size_t) 0);
	}

	fprintf(fp, "};\n");
	fprintf(fp, "/* production_lhs\n");
	fprintf(fp, " *\n");
	fprintf(fp, " * Nonterminal each production reduces to, its goto table column\n");
	fprintf(fp, " */\n");
	fprintf(fp, "static const uint32_t production_lhs[%zu] = {\n", num_entries);

	for(size_t i = 0; i < num_entries; i += 1) {
		fprintf(fp, "\t%zu,\n", table.num_productions > 0 ? table.productions[i].lhs : (size_t) 0);
	}

	fprintf(fp, "};\n");

	size_t num_nonterminal_entries = table.num_nonterminals > 0 ? table.num_nonterminals : 1;
	cvector(bool) hoisted = NULL;

	cvector_resize(hoisted, num_nonterminal_entries, false);

	symbol_set_iterate(grammar.nonterminals, it1, {
		bool unused;
		hoisted[symbol_set_index(grammar.nonterminals, *it1, &unused)] = symbol_is_hoisted(*it1);
	});

	fprintf(fp, "/* first_production\n");
	fprintf(fp, " *\n");
	fprintf(fp, " * First production of each nonterminal, a production's offset from it is its alternative\n");
	fprintf(fp, " */\n");
	fprintf(fp, "static const uint32_t first_production[%zu] = {\n", num_nonterminal_entries);

	// Productions are grouped by nonterminal in ascending order
	for(size_t i = 0, production = 0; i < num_nonterminal_entries; i += 1) {
		while(production < table.num_productions && table.productions[production].lhs < i) {
			production += 1;
		}

		fprintf(fp, "\t%zu,\n", production);
	}

	fprintf(fp, "};\n");
	fprintf(fp, "/* hoisted\n");
	fprintf(fp, " *\n");
	fprintf(fp, " * Whether each nonterminal was hoisted out of a rule, such nodes are hidden from the public interface\n");
	fprintf(fp, " */\n");
	fprintf(fp, "static const bool hoisted[%zu] = {\n", num_nonterminal_entries);

	for(size_t i = 0; i < num_nonterminal_entries; i += 1) {
		fprintf(fp, "\t%s,\n", hoisted[i] ? "true" : "false");
	}

	fprintf(fp, "};\n");

	cvector_free(hoisted);
}

/* generate_token_types
 *
 * Emits the TokenType enum. A token's value is its terminal's column in the action table, so a
 * lexed tag indexes the table directly. The layout matches print_symbols:
 * 	[0, T)  terminals, ordered by symbol_set_index(g.terminals)
 * 	T       end of input
 * 	T + 1   invalid text, not a column, the lexer's error token
 *
 * Terminals named by a lexical rule keep that name (VerbumTokenType_identifier). Literals are not
 * valid C identifiers, so they are named by index (VerbumTokenTypeLiteral3) with the literal in a
 * comment.
 *
 * Only names from the grammar follow VerbumTokenType_, built in members omit the underscore so no
 * rule name can collide with them. VerbumASTType does the same.
 */
static void generate_token_types(FILE *fp, Grammar g) {
	size_t num_terminals = symbol_set_size(g.terminals);
	cvector(Symbol) store = NULL;

	cvector_resize(store, num_terminals, (Symbol) { 0 });

	symbol_set_iterate(g.terminals, it1, {
		bool unused;
		store[symbol_set_index(g.terminals, *it1, &unused)] = *it1;
	});

	fprintf(fp, "typedef enum VerbumTokenType {\n");

	for(size_t i = 0; i < num_terminals; i += 1) {
		Symbol s = store[i];
		bool literal = s.lexeme.length > 0 && (s.lexeme.data[0] == '"' || s.lexeme.data[0] == '\'');

		if(literal) {
			fprintf(fp, "\tVerbumTokenTypeLiteral%zu = %zu, /* ", i, i);
			// Keep "*/" in a literal from closing the comment early
			for(size_t j = 0; j < s.lexeme.length; j += 1) {
				fputc(s.lexeme.data[j], fp);

				if(s.lexeme.data[j] == '*' && j + 1 < s.lexeme.length && s.lexeme.data[j + 1] == '/') {
					fputc(' ', fp);
				}
			}
			fprintf(fp, " */\n");
		} else {
			fprintf(fp, "\tVerbumTokenType_");
			print_symbol(fp, s);
			fprintf(fp, " = %zu,\n", i);
		}
	}

	fprintf(fp, "\tVerbumTokenTypeEOF = %zu,\n", num_terminals);
	// Not an action table column, the lexer returns it for text that starts no token
	fprintf(fp, "\tVerbumTokenTypeInvalid = %zu,\n", num_terminals + 1);
	fprintf(fp, "} VerbumTokenType;\n");

	cvector_free(store);
}

/* generate_lexer
 *
 * Emits a table driven lexer: the DFA's transition, accept and codepoint class tables, then a
 * fixed driver over them. Needs Token and TokenType, so it is emitted after the AST section.
 */
static void generate_lexer(Context context, DFATable table) {
	FILE *fp = context.lexer_out.fp;
	size_t num_ranges = cvector_size(table.ranges);

	fputs(lexer_declarations, fp);

	fprintf(fp, "#define LEXER_NUM_STATES %u\n", table.num_states);
	fprintf(fp, "#define LEXER_NUM_CLASSES %u\n", table.num_classes);
	fprintf(fp, "#define LEXER_NUM_RANGES %zu\n", num_ranges);

	fprintf(fp, "static const uint32_t lexer_transitions[%u * %u] = {\n", table.num_states, table.num_classes);

	for(uint32_t state = 0; state < table.num_states; state += 1) {
		fprintf(fp, "\t");

		for(uint32_t class = 0; class < table.num_classes; class += 1) {
			fprintf(fp, "%u, ", table.next[state * table.num_classes + class]);
		}

		fprintf(fp, "\n");
	}

	fprintf(fp, "};\n");
	fprintf(fp, "static const uint32_t lexer_accept[%u] = {\n", table.num_states);

	for(uint32_t state = 0; state < table.num_states; state += 1) {
		if(table.accept[state] == NonAccepting) {
			fprintf(fp, "\tLEXER_NONE,\n");
		} else {
			fprintf(fp, "\t%u,\n", table.accept[state]);
		}
	}

	fprintf(fp, "};\n");

	// C has no empty arrays, a grammar without terminals gets one range that matches nothing
	fprintf(fp, "static const LexerRange lexer_ranges[%zu] = {\n", num_ranges > 0 ? num_ranges : 1);

	for(size_t i = 0; i < num_ranges; i += 1) {
		fprintf(fp, "\t{ 0x%X, 0x%X, %u },\n", (unsigned) table.ranges[i].first, (unsigned) table.ranges[i].last, table.ranges[i].class);
	}

	if(num_ranges == 0) {
		fprintf(fp, "\t{ 1, 0, 0 },\n");
	}

	fprintf(fp, "};\n");

	fputs(lexer_driver, fp);
}

static void generate_ast(Context context) {
	fputs(ast_node_definition, context.ast_out.fp);
}

/* print_symbol
 *
 * Prints the name of a symbol from the grammar, hoisted symbols have none
 */
static void print_symbol(FILE *fp, Symbol s) {
	fprintf(fp, "%.*s", (int) s.lexeme.length, s.lexeme.data);
}

/* print_escaped
 *
 * Prints bytes so they are valid inside a C string literal
 */
static void print_escaped(FILE *fp, const char *data, size_t length) {
	for(size_t i = 0; i < length; i += 1) {
		char c = data[i];

		if(c == '"' || c == '\\') {
			fprintf(fp, "\\%c", c);
		} else if(c == '\n') {
			fprintf(fp, "\\n");
		} else if(c == '\t') {
			fprintf(fp, "\\t");
		} else {
			fputc(c, fp);
		}
	}
}

/* print_symbol_string
 *
 * Prints a symbol as a C string literal
 */
static void print_symbol_string(FILE *fp, Symbol s) {
	fputc('"', fp);

	if(symbol_is_hoisted(s)) {
		fputc('_', fp);
		print_escaped(fp, s.lexeme.data, s.lexeme.length);
		fprintf(fp, "%u", s.mask >> SYMBOL_MASK_INDEX_OFFSET);
	} else {
		print_escaped(fp, s.lexeme.data, s.lexeme.length);
	}

	fputc('"', fp);
}

/* print_symbols
 *
 * Emits a table of symbol names laid out as:
 * 	[0, T)          terminals, same order as the action table columns
 * 	T               end of input
 * 	[T + 1, T + 1 + N) nonterminals, same order as the goto table columns
 */
static void print_symbols(Context ctx, Grammar g) {
	FILE *fp = ctx.symbol_out.fp;
	size_t num_terminals = symbol_set_size(g.terminals);
	size_t num_nonterminals = symbol_set_size(g.nonterminals);
	size_t num_symbols = num_terminals + 1 + num_nonterminals;
	cvector(Symbol) store = NULL;

	cvector_resize(store, num_symbols, (Symbol) { 0 });

	symbol_set_iterate(g.terminals, it1, {
		bool unused;
		store[symbol_set_index(g.terminals, *it1, &unused)] = *it1;
	});

	symbol_set_iterate(g.nonterminals, it1, {
		bool unused;
		store[num_terminals + 1 + symbol_set_index(g.nonterminals, *it1, &unused)] = *it1;
	});

	fprintf(fp, "static const char *const symbols[%zu] = {\n", num_symbols);

	for(size_t i = 0; i < num_symbols; i += 1) {
		fprintf(fp, "\t");

		if(i == num_terminals) {
			fprintf(fp, "\"$end\"");
		} else {
			print_symbol_string(fp, store[i]);
		}

		fprintf(fp, ",\n");
	}

	fprintf(fp, "};\n");

	cvector_free(store);
}

static void generate_parser(Context context) {
	fputs(parser_declarations, context.parser_out.fp);
	fputs(parser_driver, context.parser_out.fp);
}

/* generate_ast_types
 *
 * Emits the VerbumASTType enum. A node's type is the goto table column of its nonterminal, tokens
 * come after the last column. Hoisted nonterminals and the augmented start have no member, so the
 * values may have gaps.
 */
static void generate_ast_types(FILE *fp, Grammar grammar) {
	size_t num_nonterminals = symbol_set_size(grammar.nonterminals);
	cvector(Symbol) store = NULL;

	cvector_resize(store, num_nonterminals, (Symbol) { 0 });

	symbol_set_iterate(grammar.nonterminals, it1, {
		bool unused;
		store[symbol_set_index(grammar.nonterminals, *it1, &unused)] = *it1;
	});

	fprintf(fp, "typedef enum VerbumASTType {\n");

	for(size_t i = 0; i < num_nonterminals; i += 1) {
		// A nonterminal without a rule is never reduced
		bool defined = cvector_size(rule_set_get(grammar.rules, store[i]).definitions) > 0;

		if(defined && !symbol_is_hoisted(store[i]) && !symbol_equals(store[i], grammar.start->identifier)) {
			fprintf(fp, "\tVerbumASTType_");
			print_symbol(fp, store[i]);
			fprintf(fp, " = %zu,\n", i);
		}
	}

	fprintf(fp, "\tVerbumASTTypeToken = %zu,\n", num_nonterminals);
	fprintf(fp, "} VerbumASTType;\n");

	cvector_free(store);
}

static void generate_header(Context context, Grammar grammar) {
	FILE *fp = context.header_file;

	fprintf(fp, "#ifndef VERBUM_H\n");
	fprintf(fp, "#define VERBUM_H\n");
	fprintf(fp, "#include <stdint.h>\n");
	fprintf(fp, "#include <stddef.h>\n");
	fprintf(fp, "#include <stdbool.h>\n");
	fprintf(fp, "#ifdef __cplusplus\n");
	fprintf(fp, "extern \"C\" {\n");
	fprintf(fp, "#endif\n");

	size_t max_depth = 1;

	rule_set_iterate(grammar.rules, it1, {
		// Iteration only ever begins at a public rule
		if(!(it1->mask & RuleMask_Lexical) && !symbol_is_hoisted(it1->identifier)) {
			size_t depth = children_depth(grammar, it1->identifier);

			if(depth > max_depth) {
				max_depth = depth;
			}
		}
	});

	generate_token_types(fp, grammar);
	fputs(ast_definitions, fp);
	generate_ast_types(fp, grammar);

	fprintf(fp, "#define VERBUM_CHILDREN_MAX_DEPTH %zu\n", max_depth);
	fputs(api_declarations, fp);

	fprintf(fp, "#ifdef __cplusplus\n");
	fprintf(fp, "}\n");
	fprintf(fp, "#endif\n");
	fprintf(fp, "#endif\n");
}

/* children_depth
 *
 * Frames verbum_children_next needs to walk a rule. A frame is popped before descending into its
 * last child, so a hoisted symbol only adds a frame when it is not last. A repetition refers to
 * itself last, it is already counted.
 */
static size_t children_depth(Grammar grammar, Symbol identifier) {
	Rule rule = rule_set_get(grammar.rules, identifier);
	size_t result = 1;

	for(Definition *it1 = cvector_begin(rule.definitions); it1 != cvector_end(rule.definitions); it1 += 1) {
		for(size_t i = 0; i < cvector_size(*it1); i += 1) {
			Symbol s = (*it1)[i];

			if(!symbol_is_hoisted(s) || symbol_equals(s, identifier)) {
				continue;
			}

			size_t depth = children_depth(grammar, s);

			if(i + 1 < cvector_size(*it1)) {
				depth += 1;
			}

			if(depth > result) {
				result = depth;
			}
		}
	}

	return result;
}

static void generate_api(Context context) {
	fputs(api_definitions, context.api_out.fp);
}
