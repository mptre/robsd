#ifdef __OpenBSD__

#include "config.h"
#include <err.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "libks/arena-vector.h"
#include "libks/arena.h"
#include "libks/vector.h"
#include "process-wait.h"

struct wait_context {
	VECTOR(struct process) pids;
};

void
process_wait_done(struct process *pids, int pid)
{
	for (uint64_t i = 0; i < VECTOR_LENGTH(pids); i++) {
		if (pids[i].pid == pid) {
			pids[i].done = 1;
			break;
		}
	}
}

static void
context_init(struct wait_context *c, struct arena_scope *s)
{
	ARENA_VECTOR_INIT(s, c->pids, 1 << 4);
}

static uint32_t
pid_count(struct wait_context *c)
{
	uint32_t npids = 0;
	for (uint64_t i = 0; i < VECTOR_LENGTH(c->pids); i++) {
		if (!c->pids[i].done)
			npids++;
	}
	return npids;
}

static int
parse_pids(struct wait_context *c, int argc, char **argv)
{
	int error = 0;
	int i;

	for (i = 0; i < argc; i++) {
		const char *errstr;
		long long val = strtonum(argv[i], 1, INT_MAX, &errstr);
		if (val > 0) {
			int pid = (int)val;
			*ARENA_VECTOR_ALLOC(c->pids) = (struct process){.pid = pid};
		} else {
			warnx("%s %s", argv[i], errstr);
			error = 1;
		}
	}
	return error;
}

static void __attribute__((noreturn))
usage(void)
{
	fprintf(stderr, "usage: robsd-wait [-a] pid ...\n");
	exit(1);
}

int
main(int argc, char *argv[])
{
	struct wait_context c = {0};
	void *wait = NULL;
	int waitall = 0;
	int error = 0;
	int ch;

	while ((ch = getopt(argc, argv, "a")) != -1) {
		switch (ch) {
		case 'a':
			waitall = 1;
			break;
		default:
			usage();
		}
	}
	argc -= optind;
	argv += optind;
	if (argc == 0)
		usage();

	struct arena *scratch = arena_alloc("scratch");
	arena_scope(scratch, s);

	context_init(&c, &s);

	if (parse_pids(&c, argc, argv)) {
		error = 1;
		goto out;
	}

	uint32_t before = pid_count(&c);
	wait = process_wait_setup(c.pids, &s);
	if (wait == NULL) {
		error = 1;
		goto out;
	}
	/* The setup is allowed to wait for processes. Hence we could be done already when waiting
	   for a single process. */
	int done = before != pid_count(&c) && !waitall;

	while (!done && pid_count(&c) > 0) {
		error = process_wait(wait, c.pids);
		if (error)
			goto out;
		done = !waitall;
	}

	for (uint64_t i = 0; i < VECTOR_LENGTH(c.pids); i++) {
		if (!c.pids[i].done)
			printf("%d\n", c.pids[i].pid);
	}

out:
	process_wait_free(wait);
	arena_free(scratch);
	return error;
}

#else

int
main(void)
{
	return 0;
}

#endif
