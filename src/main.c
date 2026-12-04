#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>

#include <libgen.h>

#include "lib/log.c/log.h"
#include "lib/c-vector/cvector.h"
#include "lib/optparse99/optparse99.h"

#include "verbum/lexer/lexer.h"
#include "verbum/lr0/lr0.h"
#include "verbum/lr1/lr1.h"
#include "verbum/lane_table/lane_table.h"
#include "verbum/parse/parse.h"
#include "verbum/table/table.h"
#include "verbum/generate/generate.h"


/* Helper macro for default `--help` option */
#define CLI_HELP_OPTION .short_name = 'h',\
			.long_name = "help",\
			.description = "displays this page",\
			.function = optparse_print_help,



void generate(int argc, char **argv);
void version(int argc, char **argv);

static int keep = false;

int main(int argc, char **argv) {
#ifdef FORGE_RELEASE
	log_set_level(2);
#endif
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
	struct optparse_cmd commands = {
		.name = "verbum",
		.about = "verbum 0.1.0 - ebnf to c parser generator",
		.description = "verbum is an ebnf to c parser generator that produces good code.",
		.usage = "verbum <SUBCOMMAND> [OPTIONS]",
		.options = (struct optparse_opt []) {
			{ CLI_HELP_OPTION },
			{ END_OF_OPTIONS },
		},
		.subcommands = (struct optparse_cmd []) {
			(struct optparse_cmd) {
				.name = "generate",
				.about = "generates parser",
				.description = "generates parser",
				.usage = "generate <FILE> [-- <COMPILER FLAGS...>]",
				.options = (struct optparse_opt []) {
					{ CLI_HELP_OPTION },
					(struct optparse_opt) {
						.short_name = 'k',
						.long_name = "keep",
						.description = "Keeps generated source file when compiler flags are specified",
						.flag = &keep,
						.flag_type = FLAG_TYPE_SET_TRUE,
					},
					{ END_OF_OPTIONS },
				},
				.function = generate,
			},
			(struct optparse_cmd) {
				.name = "version",
				.about = "report verbum version",
				.description = "report verbum version",
				.usage = "version",
				.options = (struct optparse_opt []) {
					{ CLI_HELP_OPTION },
					{ END_OF_OPTIONS },
				},
				.function = version,
			},
			{ END_OF_SUBCOMMANDS },
		},


	};

#pragma GCC diagnostic pop

	optparse_parse(&commands, &argc, &argv);

	return 0;
}


static int compile(char **cmd, const char *source, size_t len);

void generate(int argc, char **argv) {
	if(argc < 2) {
		fprintf(stderr, "Expected file got none!\n");
		exit(EXIT_FAILURE);
	}

	Lexer lexer = lexer_new(argv[1]);
	Grammar grammar = parse(&lexer);
	LR0Automaton lr0 = lr0_new(grammar);
	cvector(size_t) conflicts = NULL;
	LR1Automaton lane_table = lane_table_new(grammar, lr0, &conflicts);
	ParseTable table = parse_table_new(grammar, lane_table);

	log_info("Generated table size for %s: %zu bytes", basename(argv[1]),
			((size_t) (table.num_nonterminals + table.num_states)) * ((size_t) table.num_states) * ((size_t) sizeof(*table.action_table)));

	for(size_t *it1 = cvector_begin(conflicts); it1 != cvector_end(conflicts); it1 += 1) {
		log_info("Conflict for %zu", *it1);
	}

	char **compile_cmd = argc > 2 ? &argv[2] : NULL;
	char *source = NULL;
	size_t source_len = 0;
	FILE *source_out = compile_cmd ? open_memstream(&source, &source_len) : fopen("verbum.c", "w+");

	if(source_out == NULL) {
		perror(compile_cmd ? "open_memstream" : "verbum.c");
		exit(EXIT_FAILURE);
	}

	verbum_generate(grammar, table, source_out);

	if(keep) {
		FILE *keep_file = fopen("verbum.c", "w+");

		if(keep_file == NULL) {
			_exit(127);
		}

		if(fwrite(source, sizeof(*source), source_len, keep_file) < source_len) {
			// Error
			_exit(127);
		}

		fclose(keep_file);
	}

	fclose(source_out);

	parse_table_delete(&table);
	cvector_free(conflicts);
	lr1_delete(lane_table);
	lr0_delete(lr0);
	grammar_delete(&grammar);
	lexer_delete(&lexer);

	if(compile_cmd) {
		int status = compile(compile_cmd, source, source_len);

		free(source);

		if(status != 0) {
			exit(status < 0 ? EXIT_FAILURE : status);
		}
	}
}

void version(int argc, char **argv) {
	(void) argc, (void) argv;

	fputs("verbum 0.1.0\n", stdout);
}

static int compile(char **cmd, const char *source, size_t len) {
	int fds[2];

	if(pipe(fds) == -1) {
		perror("pipe");
		return -1;
	}

	pid_t pid = fork();

	if(pid == -1) {
		perror("fork");
		close(fds[0]);
		close(fds[1]);
		return -1;
	}

	if(pid == 0) {
		if(dup2(fds[0], STDIN_FILENO) == -1) {
			perror("dup2");
			_exit(127);
		}

		close(fds[0]);
		close(fds[1]);
		execvp(cmd[0], cmd);
		fprintf(stderr, "verbum: %s: %s\n", cmd[0], strerror(errno));
		_exit(127);
	}

	close(fds[0]);

	void (*old_sigpipe)(int) = signal(SIGPIPE, SIG_IGN);
	size_t written = 0;

	while(written < len) {
		ssize_t n = write(fds[1], source + written, len - written);

		if(n == -1) {
			if(errno == EINTR) {
				continue;
			}

			if(errno != EPIPE) {
				perror("write");
			}

			break;
		}

		written += (size_t) n;
	}

	close(fds[1]);

	signal(SIGPIPE, old_sigpipe);

	int status;

	while(waitpid(pid, &status, 0) == -1) {
		if(errno != EINTR) {
			perror("waitpid");
			return -1;
		}
	}

	if(WIFEXITED(status)) {
		return WEXITSTATUS(status);
	}

	fprintf(stderr, "verbum: %s terminated by signal %d\n", cmd[0], WTERMSIG(status));

	return -1;
}
