#ifdef __OpenBSD__

#include "config.h"
#include <sys/types.h>
#include <sys/event.h>
#include <err.h>
#include <errno.h>
#include <unistd.h>
#include "libks/arena-vector.h"
#include "libks/arena.h"
#include "libks/compiler.h"
#include "libks/vector.h"
#include "process-wait.h"

struct kqueue {
	VECTOR(struct kevent) events;
	int fd;
};

static int
process_wait_core(struct kqueue *kq, struct process *p, struct kevent *changes, int nchanges)
{
	int nevents = kevent(kq->fd, changes, nchanges, kq->events, (int)VECTOR_LENGTH(kq->events),
	    NULL);
	if (nevents == -1) {
		warn("kevent");
		return 1;
	}

	int error = 0;
	for (int i = 0; i < nevents; i++) {
		const struct kevent *kev = &kq->events[i];
		int pid = (int)kev->ident;
		if (kev->flags & EV_ERROR) {
			int event_errno = (int)kev->data;
			if (event_errno == ESRCH) { /* process already gone */
				process_wait_done(p, pid);
			} else {
				warnc(event_errno, "kevent");
				error = 1;
			}
		} else if (kev->fflags & NOTE_EXIT) {
			process_wait_done(p, pid);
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

void *
process_wait_setup(struct process *p, struct arena_scope *s)
{
	struct kqueue *kq = arena_calloc(s, 1, sizeof(*kq));
	kq->fd = kqueue();
	if (kq->fd == -1) {
		warn("kqueue");
		goto err;
	}

	VECTOR(struct kevent) changes;
	ARENA_VECTOR_INIT(s, changes, VECTOR_LENGTH(p));
	for (uint64_t i = 0; i < VECTOR_LENGTH(p); i++) {
		struct kevent *kev = ARENA_VECTOR_ALLOC(changes);
		EV_SET(kev, UNSAFE_CAST(uintptr_t, p[i].pid),
		    EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, NULL);
	}

	ARENA_VECTOR_INIT(s, kq->events, VECTOR_LENGTH(p));
	for (uint64_t i = 0; i < VECTOR_LENGTH(p); i++)
		ARENA_VECTOR_ALLOC(kq->events);

	if (process_wait_core(kq, p, changes, (int)VECTOR_LENGTH(changes)))
		goto err;

	return kq;

err:
	process_wait_free(kq);
	return NULL;
}

void
process_wait_teardown(void *UNUSED(opaque), struct process *UNUSED(p))
{
}

void
process_wait_free(void *opaque)
{
	if (opaque == NULL)
		return;

	struct kqueue *kq = opaque;
	if (kq->fd != -1)
		close(kq->fd);
}

int
process_wait(void *opaque, struct process *p)
{
	struct kqueue *kq = opaque;
	return process_wait_core(kq, p, NULL, 0);
}

#else

extern int unused;

#endif
