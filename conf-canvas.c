#include "config.h"
#include <err.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include "libks/arena-buffer.h"
#include "libks/arena.h"
#include "libks/buffer.h"
#include "libks/compiler.h"
#include "libks/vector.h"
#include "conf-priv.h"
#include "conf-token.h"
#include "conf.h"
#include "interpolate.h"
#include "lexer.h"
#include "report.h"
#include "token.h"
#include "variable-value.h"

static int		 config_parse_canvas_directory(struct config *,
    struct lexer *, struct variable_value *);
static int		 config_parse_canvas_step(struct config *,
    struct lexer *, struct variable_value *);
static struct variable	*config_default_canvas_arguments(struct config *, const char *);

static const struct grammar canvas_grammar[] = {
	{ "@",			LIST,		NULL,				FUN,		{ D_FUN(config_default_canvas_arguments) } },
	{ "arguments-path",	STRING,		NULL,				0,		{ "${builddir}/arguments" } },
	{ "canvas-dir",		STRING,		config_parse_canvas_directory,	REQ,		{ NULL } },
	{ "canvas-name",	STRING,		config_parse_string,		REQ,		{ NULL } },
	{ "env",		LIST,		config_parse_list,		0,		{ NULL } },
	{ "step",		INVALID,	config_parse_canvas_step,	REQ|REP,	{ NULL } },
	{ "timeout",		INTEGER,	config_parse_timeout,		0,		{ NULL } },
};

static int
config_canvas_init(struct config *cf)
{
	config_copy_grammar(cf, canvas_grammar, countof(canvas_grammar));

	if (VECTOR_INIT(cf->canvas.steps.v))
		err(1, NULL);

	if (cf->path == NULL) {
		warnx("configuration file missing");
		return 1;
	}

	return 0;
}

static void
config_canvas_free(struct config *cf)
{
	while (!VECTOR_EMPTY(cf->canvas.steps.v)) {
		struct config_step *cs;

		cs = VECTOR_POP(cf->canvas.steps.v);
		variable_value_clear(&cs->command.val);
	}

	VECTOR_FREE(cf->canvas.steps.v);
}

static void
config_canvas_after_parse(struct config *cf)
{
	config_steps_add_script(&cf->canvas.steps, "/dev/null", "end");
}

static struct config_step *
config_canvas_get_steps(struct config *cf, struct arena_scope *UNUSED(s))
{
	return cf->canvas.steps.v;
}

const struct config_callbacks *
config_canvas_callbacks(void)
{
	static const struct config_callbacks callbacks = {
		.init		= config_canvas_init,
		.free		= config_canvas_free,
		.after_parse	= config_canvas_after_parse,
		.get_steps	= config_canvas_get_steps,
	};

	return &callbacks;
}

static int
config_parse_canvas_directory(struct config *cf, struct lexer *lx,
    struct variable_value *val)
{
	int error;

	error = config_parse_directory(cf, lx, val);
	if (error)
		return error;
	config_append(cf, "canvas-dir", val);
	/* Add alias to satisfy required variable. */
	config_append(cf, "robsddir", val);
	return CONFIG_NOP;
}

static int
config_parse_canvas_step(struct config *cf, struct lexer *lx,
    struct variable_value *UNUSED(val))
{
	struct variable_value name = {0};
	struct variable_value command = {0};
	struct config_step *cs;
	struct token *tk;
	unsigned int parallel = 0;
	int invalid = 0;
	int error;

	error = config_parse_string(cf, lx, &name);
	if (error)
		return error;

	arena_scope(cf->arena.scratch, s);

	for (;;) {
		if (lexer_if(lx, TOKEN_COMMAND, &tk)) {
			struct variable_value command_with_env;

			error = config_parse_list(cf, lx, &command);
			if (error)
				goto err;
			if (VECTOR_EMPTY(command.list))
				continue;

			/* Prepend environment. */
			variable_value_init(&command_with_env, LIST);
			const struct variable *env = config_find(cf, "env");
			if (env != NULL) {
				variable_value_append(&command_with_env, "env");
				VECTOR(const char *) v = env->va_val.list;
				for (uint32_t i = 0; i < VECTOR_LENGTH(v); i++)
					variable_value_append(&command_with_env, v[i]);
			}

			variable_value_concat(&command_with_env, &command);
			command = command_with_env;
		} else if (lexer_if(lx, TOKEN_FORMAT, &tk)) {
			struct variable_value format = {0};

			error = config_parse_string(cf, lx, &format);
			if (error)
				goto err;

			if (strcmp(format.str, "markdown") == 0) {
				struct variable_value report_format = {0};

				variable_value_init(&report_format, INTEGER);
				report_format.i64 = REPORT_FORMAT_MARKDOWN;
				config_append(cf, arena_sprintf(&s, "%s-format", name.str),
				    &report_format);
			} else {
				lexer_error(lx, lexer_back(lx, &tk) ? tk->tk_lno : 0,
				    "unknown format '%s'", format.str);
				invalid = 1;
			}
		} else if (lexer_if(lx, TOKEN_PARALLEL, &tk)) {
			parallel = 1;
		} else {
			break;
		}
	}
	if (invalid)
		goto err;

	if (!is_variable_value_valid(&command) || VECTOR_EMPTY(command.list)) {
		lexer_error(lx, lexer_back(lx, &tk) ? tk->tk_lno : 0,
		    "mandatory step option 'command' missing");
		goto err;
	}

	/* Add required variable sentinel. */
	if (VECTOR_EMPTY(cf->canvas.steps.v)) {
		struct variable_value empty = {0};

		config_append(cf, "step", &empty);
	}

	cs = VECTOR_CALLOC(cf->canvas.steps.v);
	if (cs == NULL)
		err(1, NULL);
	cs->name = name.str;
	cs->command.val = command;
	cs->flags.parallel = !!parallel;

	return CONFIG_NOP;

err:
	variable_value_clear(&command);
	return CONFIG_ERROR;
}

static struct variable *
config_default_canvas_arguments(struct config *cf, const char *name)
{
	const char *path = interpolate_str("${arguments-path}",
	    &(struct interpolate_arg){
		.lookup = config_interpolate_lookup,
		.arg = cf,
		.eternal = cf->arena.eternal_scope,
		.scratch = cf->arena.scratch,
	});
	if (path == NULL)
		return NULL;

	arena_scope(cf->arena.scratch, s);

	struct variable_value arguments;
	variable_value_init(&arguments, LIST);
	const struct buffer *bf = arena_buffer_read(&s, path);
	if (bf != NULL) {
		const char *raw = buffer_get_ptr(bf);
		size_t raw_length = buffer_get_len(bf);
		while (raw_length > 0) {
			const char *nul = memchr(raw, '\0', raw_length);
			size_t length = nul != NULL ? (size_t)(nul - raw) : raw_length;

			variable_value_append(&arguments,
			    arena_strndup(cf->arena.eternal_scope, raw, length));
			if (nul == NULL)
				break;
			raw += length + 1;
			raw_length -= length + 1;
		}
	} else if (errno != ENOENT) {
		warn("%s", path);
		variable_value_clear(&arguments);
		return NULL;
	}

	return config_append(cf, name, &arguments);
}
