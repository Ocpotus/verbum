#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "../../lib/c-vector/cvector.h"
#include "../../lib/log.c/log.h"

#include "../token/token.h"
#include "../symbol/symbol.h"
#include "../definition/definition.h"
#include "../grammar/grammar.h"
#include "../rule/rule.h"
#include "../lexer/lexer.h"
#include "../token/token.h"
#include "../rule/rule.h"

#include "parse.h"


static const char * const sub_expression_prefixes = "org";
static const Symbol augmented_start = {
	.lexeme = { .data = "π", .length = 2 },
	.mask = SymbolMask_None,
};

/* Context
 *
 * MEMBERS:
 * 	num_*: sub expressions hoisted so far, shared by every rule so hoisted names never collide
 * 	lexical_rules: names of every lexical (':=') rule
 * 	lexical: true while hoisting a lexical rule
 */
typedef struct Context {
	uint32_t num_repetition;
	uint32_t num_optional;
	uint32_t num_group;
	SymbolSet lexical_rules;
	bool lexical;
} Context;

static RawRule get_rule(Lexer *lexer);
static bool rule_referenced(RuleSet rules, Rule target);
static cvector(Definition) hoist(Grammar *g, cvector(Token) body, size_t *position, TokenType sub_end_tag, Context *context);
static Symbol create_sub_expression_identifier(TokenType tag, Context *context);
static bool rule_derives_cycle(RuleSet rules, Symbol identifier, cvector(Symbol) *path, SymbolSet *done);
static void resolve_references(Grammar *g, SymbolSet lexical_rules);


Grammar parse(Lexer *lexer) {
	Grammar result = grammar_new();
	result.rules = rule_set_new();
	Context context = {
		.num_group = 0,
		.num_optional = 0,
		.num_repetition = 0,
		.lexical_rules = symbol_set_new(),
		.lexical = false,
	};

	for(RawRule rr = get_rule(lexer); rr.definition != NULL; rr = get_rule(lexer)) {
		if(rr.lexical) {
			symbol_set_insert(&context.lexical_rules, symbol_from_token(rr.identifier));
		}

		size_t start_position = 0;
		Symbol identifier = symbol_from_token(rr.identifier);

		context.lexical = rr.lexical;

		cvector(Definition) alternatives = hoist(&result, rr.definition, &start_position, TokenType_Invalid, &context);

		for(Definition *it2 = cvector_begin(alternatives); it2 != cvector_end(alternatives); it2 += 1) {
			if(rule_set_insert(&result.rules, identifier, *it2) == NULL) {
				// Error
			}
		}

		if(rr.lexical) {
			rule_set_mark(&result.rules, identifier, RuleMask_Lexical);
		} else {
			symbol_set_insert(&result.nonterminals, identifier);
		}

		cvector_free(alternatives);
		cvector_free(rr.definition);
	}

	// Every rule is known now, so references resolve whatever order rules were written in
	resolve_references(&result, context.lexical_rules);

	rule_set_iterate(result.rules, rule, {
		// Tokens are only referenced as terminals, so lexical rules look unreferenced
		if(!(rule->mask & RuleMask_Lexical) && !rule_referenced(result.rules, *rule)) {
			result.start = rule;
			break;
		}
	});

	if(result.start != NULL) {
		// Copy before inserting, the insert can move the start rule
		Symbol start = result.start->identifier;
		Definition definition = definition_new();

		definition_push_back(&definition, start);
		result.start = rule_set_insert(&result.rules, augmented_start, definition);
		symbol_set_insert(&result.nonterminals, augmented_start);
	}

	rule_set_iterate(result.rules, it1, {
		cvector(Symbol) path = NULL;
		SymbolSet done = symbol_set_new();

		if(rule_derives_cycle(result.rules, it1->identifier, &path, &done)) {
			rule_set_mark(&result.rules, it1->identifier, RuleMask_Cycle);
		}

		cvector_free(path);
		symbol_set_delete(done);
	});

	rule_set_iterate(result.rules, it1, {
		if((it1->mask & RuleMask_Lexical) && (it1->mask & RuleMask_Cycle) &&
		   symbol_set_contains(context.lexical_rules, it1->identifier)) {
			log_error("lexical rule '%.*s' is not regular, it derives a cycle",
					(int) it1->identifier.lexeme.length, it1->identifier.lexeme.data);
		}
	});

	symbol_set_delete(context.lexical_rules);

	return result;
}

/* hoist
 *
 * Converts tokens into symbols, hoisting sub expressions into their own rules
 *
 * PARAMETERS:
 * 	g: grammar to insert hoisted rules and symbols into
 * 	definition: tokens to convert
 * 	position: current position in definition, left after the closing token
 * 	sub_end_tag: closing token expected, TokenType_Invalid if top level
 *
 * RETURNS:
 * 	a definition for each alternative separated by '|'
 */
static cvector(Definition) hoist(Grammar *g, cvector(Token) definition, size_t *position, TokenType sub_end_tag, Context *context) {
	cvector(Definition) result = NULL;
	Definition current = definition_new();

	while(*position < cvector_size(definition)) {
		Token current_token = definition[*position];

		if(current_token.tag == TokenType_LeftBrace ||
		   current_token.tag == TokenType_LeftBracket ||
		   current_token.tag == TokenType_LeftParenthesis) {
			// Get sub expression offset by 1
			*position += 1;
			cvector(Definition) sub_alternatives = hoist(g, definition, position, current_token.tag + 1, context);
			Symbol sub_identifier = create_sub_expression_identifier(current_token.tag, context);

			for(Definition *it1 = cvector_begin(sub_alternatives); it1 != cvector_end(sub_alternatives); it1 += 1) {
				if(sub_identifier.mask & SymbolMask_Repetition) {
					definition_push_back(it1, sub_identifier);
				}

				if(rule_set_insert(&g->rules, sub_identifier, *it1) == NULL) {
					// Error
				}
			}

			// λ alternative
			if(sub_identifier.mask & (SymbolMask_Repetition | SymbolMask_Optional)) {
				rule_set_insert(&g->rules, sub_identifier, definition_new());
			}

			cvector_free(sub_alternatives);
			definition_push_back(&current, sub_identifier);

			if(context->lexical) {
				rule_set_mark(&g->rules, sub_identifier, RuleMask_Lexical);
			} else {
				symbol_set_insert(&g->nonterminals, sub_identifier);
			}
		} else if(current_token.tag == TokenType_Single_Literal || current_token.tag == TokenType_Double_Literal) {
			Symbol terminal = symbol_from_token(current_token);

			definition_push_back(&current, terminal);

			// Literals inside lexical rules are text for the lexer, not parser terminals
			if(!context->lexical) {
				symbol_set_insert(&g->terminals, terminal);
			}

			*position += 1;
		} else if(current_token.tag == TokenType_Identifier) {
			// Kept as a plain reference, resolve_references classifies it once every rule is known
			definition_push_back(&current, symbol_from_token(current_token));
			*position += 1;
		} else if(current_token.tag == TokenType_RightBrace ||
			  current_token.tag == TokenType_RightBracket ||
			  current_token.tag == TokenType_RightParenthesis) {
			if(current_token.tag != sub_end_tag) {
				// Error
				// mismatch
			}

			*position += 1;

			break;
		} else if(current_token.tag == TokenType_Pipe) {
			cvector_push_back(result, current);
			current = definition_new();
			*position += 1;
		} else {
			*position += 1;
		}
	}

	cvector_push_back(result, current);

	return result;
}

static Symbol create_sub_expression_identifier(TokenType tag, Context *context) {
	Symbol result = {
		.lexeme = { 0 },
		.mask = SymbolMask_None,
	};
	static const uint8_t offset = SYMBOL_MASK_INDEX_OFFSET;

	switch(tag) {
	case TokenType_LeftParenthesis:
		context->num_group += 1;
		result.lexeme = (Lexeme) {
			.data = &sub_expression_prefixes[2],
			.length = 1,
		};
		result.mask |= SymbolMask_Group;
		result.mask |= context->num_group << offset;
		break;
	case TokenType_LeftBrace:
		context->num_repetition += 1;
		result.lexeme = (Lexeme) {
			.data = &sub_expression_prefixes[1],
			.length = 1,
		};
		result.mask |= SymbolMask_Repetition;
		result.mask |= context->num_repetition << offset; break;
	case TokenType_LeftBracket:
		context->num_optional += 1;
		result.lexeme = (Lexeme) {
			.data = &sub_expression_prefixes[0],
			.length = 1,
		};
		result.mask |= SymbolMask_Optional;
		result.mask |= context->num_optional << offset;
		break;
	default:
		// Error
		break;
	}

	return result;
}

static bool rule_referenced(RuleSet rules, Rule target) {
	rule_set_iterate(rules, it1, {
		// Only syntax rules can reference the start rule
		if(it1->mask & RuleMask_Lexical) {
			continue;
		}

		for(Definition *it2 = cvector_begin(it1->definitions); it2 != cvector_end(it1->definitions); it2 += 1) {
			for(Symbol *it3 = cvector_begin(*it2); it3 != cvector_end(*it2); it3 += 1) {
				if(symbol_equals(*it3, target.identifier)) {
					return true;
				}
			}
		}
	});

	return false;
}

// AI generated
/* rule_derives_cycle
 *
 * Depth first search for a cycle reachable from a rule, the rule itself need not be on the cycle.
 * A repetition's reference to itself is ignored, it only encodes the repetition.
 *
 * PARAMETERS:
 * 	rules: rules to search
 * 	identifier: rule to search from
 * 	path: rules on the current search path, a reference back into it is a cycle
 * 	done: rules already fully searched without finding a cycle
 *
 * RETURNS:
 * 	true if a cycle can be derived from identifier, false if not
 */
static bool rule_derives_cycle(RuleSet rules, Symbol identifier, cvector(Symbol) *path, SymbolSet *done) {
	cvector(Definition) definitions = rule_set_get(rules, identifier).definitions;

	cvector_push_back(*path, identifier);

	for(Definition *it1 = cvector_begin(definitions); it1 != cvector_end(definitions); it1 += 1) {
		for(Symbol *it2 = cvector_begin(*it1); it2 != cvector_end(*it1); it2 += 1) {
			if(it2->mask & SymbolMask_Terminal) {
				continue;
			}

			// Hoisting appends a repetition to its own alternatives (_r = X _r | ε), that loop is
			// how a repetition is encoded and not a cycle in the user's grammar
			if((it2->mask & SymbolMask_Repetition) && symbol_equals(*it2, identifier)) {
				continue;
			}

			for(Symbol *it3 = cvector_begin(*path); it3 != cvector_end(*path); it3 += 1) {
				if(symbol_equals(*it2, *it3)) {
					return true;
				}
			}

			if(symbol_set_contains(*done, *it2)) {
				continue;
			}

			if(rule_derives_cycle(rules, *it2, path, done)) {
				return true;
			}
		}
	}

	cvector_pop_back(*path);
	symbol_set_insert(done, identifier);

	return false;
}

/* resolve_references
 *
 * Classifies every identifier a rule references, run once every rule has been read so a rule can
 * be referenced before it is defined. A syntax rule referencing a lexical rule sees it as a
 * terminal named after the rule and the lexical rule is marked as a token. A lexical rule
 * referencing a syntax rule is an error, text cannot be constructed from syntax. Literals keep
 * their quotes and hoisted sub expressions carry a mask, so neither is mistaken for a reference.
 *
 * PARAMETERS:
 * 	g: grammar whose rules are resolved
 * 	lexical_rules: name of every lexical rule
 */
static void resolve_references(Grammar *g, SymbolSet lexical_rules) {
	rule_set_iterate(g->rules, it1, {
		bool lexical = it1->mask & RuleMask_Lexical;

		for(Definition *it2 = cvector_begin(it1->definitions); it2 != cvector_end(it1->definitions); it2 += 1) {
			for(Symbol *it3 = cvector_begin(*it2); it3 != cvector_end(*it2); it3 += 1) {
				// Literals and hoisted sub expressions
				if(it3->mask != SymbolMask_None || it3->lexeme.data[0] == '\'' || it3->lexeme.data[0] == '"') {
					continue;
				}

				if(symbol_set_contains(lexical_rules, *it3)) {
					if(!lexical) {
						rule_set_mark(&g->rules, *it3, RuleMask_Token);
						it3->mask |= SymbolMask_Terminal;
						symbol_set_insert(&g->terminals, *it3);
					}
				} else if(symbol_set_contains(g->nonterminals, *it3)) {
					if(lexical) {
						log_error("lexical rule '%.*s' references syntax rule '%.*s'",
								(int) it1->identifier.lexeme.length, it1->identifier.lexeme.data,
								(int) it3->lexeme.length, it3->lexeme.data);
					}
				} else {
					log_error("rule '%.*s' references undefined rule '%.*s'",
							(int) it1->identifier.lexeme.length, it1->identifier.lexeme.data,
							(int) it3->lexeme.length, it3->lexeme.data);
				}
			}
		}
	});
}

static RawRule get_rule(Lexer *lexer) {
	RawRule result = { 0 };
	Token current = lexer_get_token(lexer);

	if(current.tag == TokenType_EOF) {
		return result;
	}

	if(current.tag != TokenType_Identifier) {
		// Error
		return result;
	}

	result.identifier = current;
	Token define_operator = lexer_get_token(lexer);

	if(define_operator.tag != TokenType_Equal && define_operator.tag != TokenType_ColonEqual) {
		// Error
		return (RawRule) { 0 };
	}

	result.lexical = define_operator.tag == TokenType_ColonEqual;

	do {
		current = lexer_get_token(lexer);

		if(current.tag == TokenType_Semicolon) {
			break;
		} else if(current.tag != TokenType_Comma) {
			cvector_push_back(result.definition, current);
		}
	} while(current.tag != TokenType_EOF);

	return result;
}
