#include "lib/optparse99/optparse99.h"
#include "lib/log.c/log.h"

#include "verbum/verbum.h"
#include "verbum/cli/cli.h"



/* Helper macro for default `--help` option */
#define CLI_HELP_OPTION .short_name = 'h',\
			.long_name = "help",\
			.description = "displays this page",\
			.function = optparse_print_help,


int main(int argc, char **argv) {
#ifdef FORGE_RELEASE
	log_set_level(2);
#endif
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
	struct optparse_cmd commands = {
		.name = "verbum",
		.about = "verbum " VERBUM_VERSION " - ebnf to c parser generator",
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
				.usage = "generate <FILE> [<OPTIONS>] [-- <COMPILER FLAGS...>]",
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
				.function = cli_generate,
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
				.function = cli_version,
			},
			{ END_OF_SUBCOMMANDS },
		},


	};

#pragma GCC diagnostic pop

	optparse_parse(&commands, &argc, &argv);

	return 0;
}
