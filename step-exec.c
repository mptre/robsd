#include "step-exec.h"
#include "config.h"
#include <sys/wait.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "libks/arena.h"
#include "libks/compiler.h"
#include "libks/vector.h"
#include "conf.h"
#include "mode.h"
#include "variable-value.h"

#define SIG_NO_RESTART	1

struct step_context {
	struct config		*config;
	const char		*step_name;
	unsigned int		 flags;
	struct {
		struct arena	*scratch;
	} arena;
};

static int	exitstatus(int, int);
static int	waiteof(int, int);
static int	killwaitpg(int, int, int *);
static int	killwaitpg1(int, int, int, int *);
static void	siginstall(int, void (*)(int), int);
static void	sighandler(int);

static int	step_fork(struct step_context *, const char **, pid_t *);
static int	step_timeout(struct step_context *);
static int	step_timeout_backdoor(struct step_context *);

static const char	**resolve_step_command(struct step_context *,
    const char *, struct arena_scope *);

static volatile sig_atomic_t	gotsig;

int
step_exec(const char *step_name, struct config *config, struct arena *scratch,
    unsigned int flags)
{
	struct step_context c = {
		.config		= config,
		.step_name	= step_name,
		.flags		= flags,
		.arena		= {
			.scratch	= scratch,
		},
	};
	const char **command;
	pid_t pid;
	int error, status;

	arena_scope(scratch, s);

	command = resolve_step_command(&c, step_name, &s);
	if (command == NULL) {
		warnx("%s: step script not found", step_name);
		return 1;
	}

	error = step_fork(&c, command, &pid);
	if (error)
		return error;
	if (step_timeout_backdoor(&c) || waitpid(-pid, &status, 0) == -1) {
		if (gotsig) {
			warnx("caught signal %d, kill process group",
			    gotsig);
			if (killwaitpg(pid, 5000, &status))
				warnx("failed to kill process group");
		} else {
			err(1, "waitpid");
		}
	}
	error = exitstatus(status, gotsig);
	if (error)
		warnx("process group exited %d", error);
	/*
	 * In case of robsd-regress timeout, signal failure in order for
	 * robsd-report/robsd-regress-html to include the failing target.
	 */
	if (error == EX_TIMEOUT && config_get_mode(config) == ROBSD_REGRESS)
		printf("FAILED\n");
	return error;
}

static int
exitstatus(int status, int signal)
{
	if (signal == SIGALRM)
		return EX_TIMEOUT;
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	if (WIFSIGNALED(status))
		return 128 + WTERMSIG(status);
	return 1;
}

static int
waiteof(int fd, int timoms)
{
	unsigned int slpms = 1;

	for (;;) {
		char buf[1];
		ssize_t n;

		n = read(fd, buf, sizeof(buf));
		if (n == -1) {
			if (errno == EAGAIN) {
				usleep(slpms * 1000);
				timoms -= (int)slpms;
				if (timoms <= 0)
					return 1;
			} else {
				warn("read");
				return 1;
			}
		} else if (n == 0) {
			break;
		}
	}
	return 0;
}

static int
killwaitpg(int pgid, int timoms, int *status)
{
	warnx("sending term signal");
	if (killwaitpg1(pgid, SIGTERM, timoms, status) == 0)
		return 0;
	warnx("sending kill signal");
	if (killwaitpg1(pgid, SIGKILL, timoms, status) == 0)
		return 0;

	*status = 1;
	return 1;
}

static int
killwaitpg1(int pgid, int signo, int timoms, int *status)
{
	unsigned int slpms = 100;

	if (kill(-pgid, signo) == -1)
		err(1, "kill");

	for (;;) {
		int w;

		w = waitpid(-pgid, status, WNOHANG);
		if (w == -1) {
			warn("waitpid");
			return 1;
		}
		if (w == 0) {
			usleep(slpms * 1000);
			timoms -= (int)slpms;
			if (timoms <= 0)
				return 1;
			continue;
		}

		return 0;
	}
}

static void
siginstall(int signo, void (*handler)(int), int restart)
{
	struct sigaction sa;

	if (sigaction(signo, NULL, &sa) == -1)
		err(1, "sigaction");
	sa.sa_handler = handler;
	if (restart == SIG_NO_RESTART)
		sa.sa_flags &= ~SA_RESTART;
	if (sigaction(signo, &sa, NULL) == -1)
		err(1, "sigaction");
}

static void
sighandler(int signo)
{
	gotsig = signo;
}

static int
step_fork(struct step_context *c, const char **command, pid_t *out)
{
	int proc_pipe[2];
	int status, timeout;
	pid_t pid;

	/* NOLINTNEXTLINE(android-cloexec-pipe2) */
	if (pipe2(proc_pipe, O_NONBLOCK) == -1)
		err(1, "pipe2");

	pid = fork();
	if (pid == -1)
		err(1, "fork");
	if (pid == 0) {
		close(proc_pipe[0]);
		if (setsid() == -1)
			err(1, "setsid");

		/* Unblock common signals. */
		siginstall(SIGHUP, SIG_DFL, 0);
		siginstall(SIGINT, SIG_DFL, 0);
		siginstall(SIGQUIT, SIG_DFL, 0);

		/* Signal to the parent that the process group is present. */
		close(proc_pipe[1]);
		execvp(command[0], UNSAFE_CAST(char *const *, command));
		err(1, "%s", command[0]);
	}

	siginstall(SIGPIPE, SIG_IGN, 0);
	siginstall(SIGTERM, sighandler, SIG_NO_RESTART);

	/* Wait for the process group to become present. */
	close(proc_pipe[1]);
	if (waiteof(proc_pipe[0], 1000)) {
		int error;

		warnx("process group failure");
		if (waitpid(pid, &status, 0) == -1)
			return 1;
		error = exitstatus(status, 0);
		return error ? error : 1;
	}
	close(proc_pipe[0]);

	timeout = step_timeout(c);
	if (timeout > 0) {
		if (c->flags & STEP_EXEC_TIMEOUT)
			warnx("timeout %ds", timeout);
		siginstall(SIGALRM, sighandler, 0);
		alarm((unsigned int)timeout);
	}

	*out = pid;
	return 0;
}

static int
step_timeout(struct step_context *c)
{
	arena_scope(c->arena.scratch, s);

	if (config_get_mode(c->config) == ROBSD_REGRESS) {
		const char *name = arena_sprintf(&s, "regress-%s-timeout", c->step_name);
		return config_value(c->config, name, integer, 0);
	} else if (config_get_mode(c->config) == CANVAS) {
		return config_value(c->config, "timeout", integer, 0);
	} else {
		return 0;
	}
}

static int
step_timeout_backdoor(struct step_context *c)
{
	if ((c->flags & STEP_EXEC_TIMEOUT) == 0)
		return 0;

	gotsig = SIGALRM;
	return 1;
}

static const struct config_step *
find_step(struct step_context *c, const char *step_name, struct arena_scope *s)
{
	VECTOR(const struct config_step) steps;
	size_t i;
	unsigned int flags;

	flags = (c->flags & STEP_EXEC_TRACE) ? CONFIG_STEPS_TRACE_COMMAND : 0;
	steps = config_get_steps(c->config, flags, s);
	for (i = 0; i < VECTOR_LENGTH(steps); i++) {
		const struct config_step *cs = &steps[i];

		if (strcmp(cs->name, step_name) == 0)
			return cs;
	}
	return NULL;
}

static const char **
resolve_step_command(struct step_context *c, const char *step_name,
    struct arena_scope *s)
{
	const struct config_step *cs;

	cs = find_step(c, step_name, s);
	if (cs == NULL)
		return NULL;
	return cs->command.val.list;
}
