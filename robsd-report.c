#include "config.h"
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "libks/arena.h"
#include "conf.h"
#include "report-format.h"
#include "report.h"

static void __attribute__((noreturn))
usage(void)
{
	fprintf(stderr, "usage: robsd-report -m mode -f format path\n");
	exit(1);
}

static Report_Format *
create_format(const char *format, struct arena *scratch, struct arena_scope *s)
{
	if (strcmp(format, "plain") == 0)
		return report_format_plain(scratch, s);
	else if (strcmp(format, "html") == 0)
		return report_format_html(scratch, s);
	else
		return NULL;
}

int
main(int argc, char *argv[])
{
	struct config *config = NULL;
	const char *config_path = NULL;
	const char *format_type = NULL;
	const char *mode = NULL;
	int error = 1;
	int ch;

	if (pledge("stdio rpath flock", NULL) == -1)
		err(1, "pledge");

	while ((ch = getopt(argc, argv, "C:f:m:")) != -1) {
		switch (ch) {
		case 'C':
			config_path = optarg;
			break;
		case 'f':
			format_type = optarg;
			break;
		case 'm':
			mode = optarg;
			break;
		default:
			usage();
		}
	}
	argc -= optind;
	argv += optind;
	if (argc != 1 || mode == NULL || format_type == NULL)
		usage();

	struct arena *eternal = arena_alloc("eternal");
	arena_scope(eternal, s);
	struct arena *scratch = arena_alloc("scratch");

	Report_Format *format = create_format(format_type, scratch, &s);
	if (!format) {
		warnx("%s: unknown format", format_type ? format_type : "(null)");
		goto out;
	}

	config = config_alloc(mode, config_path, &s, scratch);
	if (config == NULL || config_parse(config))
		goto out;

	error = report_generate(config, argv[0], format, scratch);
	if (!error)
		printf("%s", report_format_to_str(format));

out:
	config_free(config);
	arena_free(scratch);
	arena_free(eternal);
	return error;
}
