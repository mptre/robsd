#ifdef __OpenBSD__

#include "config.h"
#include <sys/types.h>
#include <sys/event.h>
#include <err.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "libks/arena-vector.h"
#include "libks/arena.h"
#include "libks/compiler.h"
#include "libks/vector.h"

struct process {
	int pid;
	int done;
};

struct wait_context {
	VECTOR(struct process) pids;

	struct {
		VECTOR(struct kevent)	changes;
		VECTOR(struct kevent)	events;
	} kqueue;
};

static void	usage(void) __attribute__((noreturn));

static int	kqueue_setup(struct wait_context *, int, struct arena_scope *);
static int	kqueue_handle_events(struct wait_context *, int);
static int	parse_pids(struct wait_context *, int, char **);

static void
context_init(struct wait_context *c, struct arena_scope *s)
{
	ARENA_VECTOR_INIT(s, c->pids, 1 << 4);
}

static void
process_wait_done(struct process *pids, int pid)
{
	for (uint64_t i = 0; i < VECTOR_LENGTH(pids); i++) {
		if (pids[i].pid == pid) {
			pids[i].done = 1;
			break;
		}
	}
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

int
main(int argc, char *argv[])
{
	struct wait_context c = {0};
	int waitall = 0;
	int error = 0;
	int kq = -1;
	int ch, nevents;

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

	kq = kqueue();
	if (kq == -1) {
		warn("kqueue");
		error = 1;
		goto out;
	}
	if (kqueue_setup(&c, kq, &s)) {
		error = 1;
		goto out;
	}

	while (waitall && pid_count(&c) > 0) {
		nevents = kevent(kq, NULL, 0, c.kqueue.events, (int)VECTOR_LENGTH(c.kqueue.events),
		    NULL);
		if (nevents == -1) {
			warn("kevent");
			error = 1;
			goto out;
		}
		error = kqueue_handle_events(&c, nevents);
		if (error)
			goto out;
	}

	for (uint64_t i = 0; i < VECTOR_LENGTH(c.pids); i++) {
		if (!c.pids[i].done)
			printf("%d\n", c.pids[i].pid);
	}

out:
	if (kq != -1)
		close(kq);
	arena_free(scratch);
	return error;
}

static void
usage(void)
{
	fprintf(stderr, "usage: robsd-wait [-a] pid ...\n");
	exit(1);
}

static int
kqueue_setup(struct wait_context *c, int kq, struct arena_scope *s)
{
	ARENA_VECTOR_INIT(s, c->kqueue.changes, VECTOR_LENGTH(c->pids));
	for (uint64_t i = 0; i < VECTOR_LENGTH(c->pids); i++) {
		struct kevent *kev = ARENA_VECTOR_ALLOC(c->kqueue.changes);
		EV_SET(kev, UNSAFE_CAST(uintptr_t, c->pids[i].pid),
		    EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, NULL);
	}

	ARENA_VECTOR_INIT(s, c->kqueue.events, VECTOR_LENGTH(c->pids));
	for (uint64_t i = 0; i < VECTOR_LENGTH(c->pids); i++)
		ARENA_VECTOR_ALLOC(c->kqueue.events);

	int nevents = kevent(kq, c->kqueue.changes, (int)VECTOR_LENGTH(c->pids), c->kqueue.events,
	    (int)VECTOR_LENGTH(c->pids), NULL);
	if (nevents == -1) {
		warn("kevent");
		return 1;
	}
	return kqueue_handle_events(c, nevents);
}

static int
kqueue_handle_events(struct wait_context *c, int nevents)
{
	int error = 0;
	int i;

	for (i = 0; i < nevents; i++) {
		const struct kevent *kev = &c->kqueue.events[i];
		int pid;

		pid = (int)kev->ident;
		if (kev->flags & EV_ERROR) {
			int event_errno = (int)kev->data;
			if (event_errno == ESRCH) { /* process already gone */
				process_wait_done(c->pids, pid);
			} else {
				warnc(event_errno, "kevent");
				error = 1;
			}
		} else if (kev->fflags & NOTE_EXIT) {
			process_wait_done(c->pids, pid);
		} else {
			warnx("unknown kevent: ident %lu, filter %d, "
			    "flags %x, fflags %x, data %lld",
			    kev->ident, kev->filter, kev->flags, kev->fflags,
			    kev->data);
			error = 1;
		}
	}

	return error;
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

#else

int
main(void)
{
	return 0;
}

#endif
