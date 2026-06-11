#include <stdint.h>

struct arena_scope;

struct process {
	int pid;
	int done;

	union {
		int32_t i32;
	} data;
};

void *process_wait_setup(struct process *, struct arena_scope *);
void process_wait_teardown(void *, struct process *);
void process_wait_free(void *);
int process_wait(void *, struct process *);

void process_wait_done(struct process *, int);
