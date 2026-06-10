struct arena_scope;

struct process {
	int pid;
	int done;
};

void *process_wait_setup(struct process *, struct arena_scope *);
void process_wait_free(void *);
int process_wait(void *, struct process *);

void process_wait_done(struct process *, int);
