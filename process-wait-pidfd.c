#ifdef __linux__

#include "config.h"
#include <sys/epoll.h>
#include <sys/syscall.h>
#include <err.h>
#include <errno.h>
#include <stdint.h>
#include <unistd.h>
#include "libks/arena-vector.h"
#include "libks/arena.h"
#include "libks/compiler.h"
#include "libks/vector.h"
#include "process-wait.h"

struct pidfd {
	VECTOR(struct epoll_event) events;
	int fd;
};

static int
pidfd_open(pid_t pid)
{
	return (int)syscall(SYS_pidfd_open, pid, 0);
}

static void
pidfd_close(struct process *p, int pid)
{
	for (uint64_t i = 0; i < VECTOR_LENGTH(p); i++) {
		if (p[i].pid != pid)
			continue;
		int fd = p[i].data.i32;
		if (fd != -1)
			close(fd);
		p[i].data.i32 = -1;
	}
}

void *
process_wait_setup(struct process *p, struct arena_scope *s)
{
	struct pidfd *pf = arena_calloc(s, 1, sizeof(*pf));
	pf->fd = epoll_create1(0);
	if (pf->fd == -1) {
		warn("epoll_create");
		goto err;
	}

	for (uint64_t i = 0; i < VECTOR_LENGTH(p); i++)
		p[i].data.i32 = -1;

	for (uint64_t i = 0; i < VECTOR_LENGTH(p); i++) {
		int fd = pidfd_open(p[i].pid);
		if (fd == -1 && errno == ESRCH) {
			process_wait_done(p, p[i].pid);
		} else if (fd == -1) {
			warn("pidfd_open");
			goto err;
		} else {
			struct epoll_event e = {
				.events = EPOLLIN | EPOLLPRI | EPOLLERR,
				.data.fd = p[i].pid,
			};
			if (epoll_ctl(pf->fd, EPOLL_CTL_ADD, fd, &e) == -1) {
				warn("epoll_ctl");
				goto err;
			}
			p[i].data.i32 = fd;
		}
	}

	ARENA_VECTOR_INIT(s, pf->events, VECTOR_LENGTH(p));
	for (uint64_t i = 0; i < VECTOR_LENGTH(p); i++)
		ARENA_VECTOR_ALLOC(pf->events);

	return pf;

err:
	process_wait_teardown(pf, p);
	process_wait_free(pf);
	return NULL;
}

void
process_wait_teardown(void *UNUSED(opaque), struct process *p)
{
	for (uint64_t i = 0; i < VECTOR_LENGTH(p); i++) {
		int fd = p[i].data.i32;
		if (fd != -1)
			close(fd);
	}
}

void
process_wait_free(void *opaque)
{
	if (opaque == NULL)
		return;
	struct pidfd *pf = opaque;

	if (pf->fd != -1)
		close(pf->fd);
}

int
process_wait(void *opaque, struct process *p)
{
	struct pidfd *pf = opaque;

	int n = epoll_wait(pf->fd, pf->events, (int)VECTOR_LENGTH(pf->events), -1);
	if (n == -1) {
		warn("epoll_wait");
		return 1;
	}
	for (int i = 0; i < n; i++) {
		const struct epoll_event *e = &pf->events[i];
		if (!(e->events & (EPOLLIN | EPOLLHUP)))
			continue;
		int pid = e->data.fd;
		process_wait_done(p, pid);
		pidfd_close(p, pid);
	}

	return 0;
}

#else

extern int unused;

#endif
