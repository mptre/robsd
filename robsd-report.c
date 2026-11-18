#include "config.h"
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "libks/arena.h"
#include "conf.h"
#include "report-format.h"
#include "report.h"

static void	usage(void) __attribute__((noreturn));

int
main(int argc, char *argv[])
{
	struct config *config = NULL;
	const char *config_path = NULL;
	const char *mode = NULL;
	int error = 1;
	int ch;

	if (pledge("stdio rpath flock", NULL) == -1)
		err(1, "pledge");

	while ((ch = getopt(argc, argv, "C:m:")) != -1) {
		switch (ch) {
		case 'C':
			config_path = optarg;
			break;
		case 'm':
			mode = optarg;
			break;
		}
	}
	argc -= optind;
	argv += optind;
	if (argc != 1 || mode == NULL)
		usage();

	struct arena *eternal = arena_alloc("eternal");
	arena_scope(eternal, s);
	struct arena *scratch = arena_alloc("scratch");

	config = config_alloc(mode, config_path, &s, scratch);
	if (config == NULL || config_parse(config))
		goto out;

	Report_Format *format = report_format_plain(&s);
	error = report_generate(config, argv[0], format, scratch);
	if (!error)
		printf("%s", report_format_to_str(format));

out:
	config_free(config);
	arena_free(scratch);
	arena_free(eternal);
	return error;
}

static void
usage(void)
{
	fprintf(stderr, "usage: robsd-report -m mode path\n");
	exit(1);
}
