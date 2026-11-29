#include "report-format.h"
#include "config.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "libks/arena-buffer.h"
#include "libks/arena.h"
#include "libks/buffer.h"
#include "libks/compiler.h"

/* Note, order dependent. */
#include <sys/queue.h>
#include <stdio.h>

/* Note, order dependent. */
#include <lowdown.h>

typedef struct Report_Format_Callbacks {
	void (*prologue)(Report_Format *);
	void (*epilogue)(Report_Format *);
	void (*subject)(Report_Format *, const char *, va_list)
	     __attribute__((format(printf, 2, 0)));
	void (*section_open)(Report_Format *, const char *, uint32_t);
	void (*section_close)(Report_Format *);
	void (*verbatim)(Report_Format *, const char *, size_t);
	void (*markdown)(Report_Format *, const char *, size_t);
	void (*table_open)(Report_Format *);
	void (*table_close)(Report_Format *);
	void (*table_row)(Report_Format *, const char *, const char *, va_list)
	     __attribute__((format(printf, 3, 0)));
} Report_Format_Callbacks;

typedef struct Report_Format {
	struct buffer *report;
	Report_Format_Callbacks callbacks;
	struct {
		struct arena *scratch;
	} arena;
} Report_Format;

static size_t
trim_trailing_lines(const char *str, size_t length)
{
	for (; length > 0 && str[length - 1] == '\n'; length--)
		continue;
	return length;
}

static void
plain_append(Report_Format *format, const char *str, size_t length)
{
	for (size_t i = 0; i < length; i++) {
		char c = str[i];
		switch (c) {
		case '\0':
			buffer_printf(format->report, "\\x%02x", (unsigned char)c);
			break;
		case '\r':
			buffer_printf(format->report, "\\r");
			break;
		default:
			buffer_putc(format->report, c);
		}
	}
}

static void __attribute__((format(printf, 2, 0)))
plain_vprintf(Report_Format *format, const char *fmt, va_list ap)
{
	arena_scope(format->arena.scratch, s);
	struct buffer *append = arena_buffer_alloc(&s, 1 << 8);
	buffer_vprintf(append, fmt, ap);
	plain_append(format, buffer_get_ptr(append), buffer_get_len(append));
}

static void __attribute__((format(printf, 2, 0)))
plain_subject(Report_Format *format, const char *fmt, va_list ap)
{
	buffer_printf(format->report, "Subject: ");
	plain_vprintf(format, fmt, ap);
	buffer_putc(format->report, '\n');
}

static int
plain_has_separator(const Report_Format *format)
{
	const char *report = buffer_get_ptr(format->report);
	size_t report_length = buffer_get_len(format->report);
	return report_length > 1 &&
	    report[report_length - 1] == '\n' && report[report_length - 2] == '\n';
}

static void
plain_section_open(Report_Format *format, const char *header, uint32_t UNUSED(flags))
{
	if (!plain_has_separator(format))
		buffer_putc(format->report, '\n');
	buffer_printf(format->report, "> %s\n", header);
}

static void
plain_verbatim(Report_Format *format, const char *verbatim, size_t verbatim_length)
{
	if (!plain_has_separator(format))
		buffer_putc(format->report, '\n');
	plain_append(format, verbatim, verbatim_length);
	buffer_putc(format->report, '\n');
}

static void
plain_table_close(Report_Format *format)
{
	buffer_putc(format->report, '\n');
}

static void __attribute__((format(printf, 3, 0)))
plain_table_row(Report_Format *format, const char *key, const char *val, va_list ap)
{
	buffer_printf(format->report, "%s: ", key);
	plain_vprintf(format, val, ap);
	buffer_putc(format->report, '\n');
}

Report_Format *
report_format_plain(struct arena *scratch, struct arena_scope *s)
{
	Report_Format *format = arena_calloc(s, 1, sizeof(*format));
	format->report = arena_buffer_alloc(s, 1 << 14);
	format->callbacks = (Report_Format_Callbacks){
	    .subject = plain_subject,
	    .section_open = plain_section_open,
	    .verbatim = plain_verbatim,
	    .markdown = plain_verbatim,
	    .table_close = plain_table_close,
	    .table_row = plain_table_row,
	};
	format->arena.scratch = scratch;
	return format;
}

static void
html_append(Report_Format *format, const char *str, size_t length)
{
	for (size_t i = 0; i < length; i++) {
		char c = str[i];
		switch (c) {
		case '&':
			buffer_printf(format->report, "&amp;");
			break;
		case '<':
			buffer_printf(format->report, "&lt;");
			break;
		case '>':
			buffer_printf(format->report, "&gt;");
			break;
		case '"':
			buffer_printf(format->report, "&quot;");
			break;
		case '\0':
			buffer_printf(format->report, "\\x%02x", (unsigned char)c);
			break;
		case '\r':
			break;
		default:
			buffer_putc(format->report, c);
		}
	}
}

static void
html_append_str(Report_Format *format, const char *str)
{
	html_append(format, str, strlen(str));
}

static void __attribute__((format(printf, 2, 0)))
html_vprintf(Report_Format *format, const char *fmt, va_list ap)
{
	arena_scope(format->arena.scratch, s);
	struct buffer *append = arena_buffer_alloc(&s, 1 << 8);
	buffer_vprintf(append, fmt, ap);
	html_append(format, buffer_get_ptr(append), buffer_get_len(append));
}

static void
html_prologue(Report_Format *format)
{
	buffer_printf(format->report,
	    "<!DOCTYPE html>\n"
	    "<html>\n"
	    "<head>\n"
	    "<meta charset=\"utf-8\">\n"
	    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
	    "<meta name=\"color-scheme\" content=\"light dark\">\n"
	    "<style>\n"
	    "body { margin: 0; padding: 8px; max-width: 55em; -webkit-text-size-adjust: 100%% }\n"
	    "summary { font-weight: bold; font-size: 1.17em; margin: 16px 0 4px }\n"
	    "summary.red { color: red }\n"
	    "table { border-collapse: collapse }\n"
	    "td { padding: 0 8px 0 0; vertical-align: top }\n"
	    "td:first-child { font-weight: bold }\n"
	    "pre { white-space: pre-wrap; word-break: break-all; font-size: 12px; margin: 8px 0 }\n"
	    "</style>\n"
	    "</head>\n"
	    "<body>\n");
}

static void
html_epilogue(Report_Format *format)
{
	buffer_printf(format->report, "</body>\n</html>\n");
}

static void
html_section_open(Report_Format *format, const char *name, uint32_t flags)
{
	buffer_printf(format->report, "<details open>\n<summary%s>",
	    (flags & Report_Format_Color_Red) ? " class=\"red\"" : "");
	html_append_str(format, name);
	buffer_printf(format->report, "</summary>\n");
}

static void
html_section_close(Report_Format *format)
{
	buffer_printf(format->report, "</details>\n");
}

static void
html_verbatim(Report_Format *format, const char *verbatim, size_t verbatim_length)
{
	verbatim_length = trim_trailing_lines(verbatim, verbatim_length);
	if (verbatim_length == 0)
		return;

	buffer_printf(format->report, "<pre>");
	html_append(format, verbatim, verbatim_length);
	buffer_printf(format->report, "</pre>\n");
}

static int
is_fence(const char *line)
{
	for (; line[0] == ' '; line++)
		continue;
	return strncmp(line, "```", 3) == 0 || strncmp(line, "~~~", 3) == 0;
}

/* Lowdown does not allow a fenced code block to interrupt a paragraph. Insert an empty line before
   any opening fence directly preceded by a non-empty line. */
static struct buffer *
markdown_separate_fences(struct arena_scope *s, const char *markdown, size_t markdown_length)
{
	struct buffer *src = arena_buffer_alloc(s, markdown_length);
	buffer_puts(src, markdown, markdown_length);
	struct buffer *dst = arena_buffer_alloc(s, markdown_length);
	struct buffer_getline it = {0};
	int inside_fence = 0;
	int is_prev_empty = 0;
	for (const char *line; (line = arena_buffer_getline(s, src, &it));) {
		if (is_fence(line)) {
			if (!inside_fence && !is_prev_empty)
				buffer_putc(dst, '\n');
			inside_fence = !inside_fence;
		}
		buffer_printf(dst, "%s\n", line);
		is_prev_empty = line[0] == '\0';
	}
	return dst;
}

static void
html_markdown(Report_Format *format, const char *markdown, size_t markdown_length)
{
	markdown_length = trim_trailing_lines(markdown, markdown_length);
	if (markdown_length == 0)
		return;

	arena_scope(format->arena.scratch, s);
	const struct buffer *bf = markdown_separate_fences(&s, markdown, markdown_length);
	markdown = buffer_get_ptr(bf);
	markdown_length = buffer_get_len(bf);

	const struct lowdown_opts opts = {
		.type = LOWDOWN_HTML,
		.maxdepth = 128,
		.feat = LOWDOWN_AUTOLINK | LOWDOWN_FENCED | LOWDOWN_NOINTEM |
			LOWDOWN_STRIKE | LOWDOWN_TABLES,
		.oflags = LOWDOWN_HTML_ESCAPE | LOWDOWN_HTML_OWASP,
	};
	char *html = NULL;
	size_t html_length = 0;
	if (lowdown_buf(&opts, markdown, markdown_length, &html, &html_length, NULL)) {
		html_length = trim_trailing_lines(html, html_length);
		buffer_puts(format->report, html, html_length);
		buffer_printf(format->report, "\n");
		free(html);
	} else {
		/* Fallback to verbatim. */
		html_verbatim(format, markdown, markdown_length);
	}
}

static void
html_table_open(Report_Format *format)
{
	buffer_printf(format->report, "<table>\n");
}

static void
html_table_close(Report_Format *format)
{
	buffer_printf(format->report, "</table>\n");
}

static void __attribute__((format(printf, 3, 0)))
html_table_row(Report_Format *format, const char *key, const char *val, va_list ap)
{
	buffer_printf(format->report, "<tr><td>");
	html_append_str(format, key);
	buffer_printf(format->report, "</td><td>");
	html_vprintf(format, val, ap);
	buffer_printf(format->report, "</td></tr>\n");
}

Report_Format *
report_format_html(struct arena *scratch, struct arena_scope *s)
{
	Report_Format *format = arena_calloc(s, 1, sizeof(*format));
	format->report = arena_buffer_alloc(s, 1 << 14);
	format->callbacks = (Report_Format_Callbacks){
	    .prologue = html_prologue,
	    .epilogue = html_epilogue,
	    .section_open = html_section_open,
	    .section_close = html_section_close,
	    .verbatim = html_verbatim,
	    .markdown = html_markdown,
	    .table_open = html_table_open,
	    .table_close = html_table_close,
	    .table_row = html_table_row,
	};
	format->arena.scratch = scratch;
	return format;
}

const char *
report_format_to_str(Report_Format *format)
{
	for (;;) {
		const char *report = buffer_get_ptr(format->report);
		size_t report_length = buffer_get_len(format->report);
		int must_trim = report_length > 0 &&
		    (report[report_length - 1] == '\n' || report[report_length - 1] == '\0');
		if (!must_trim)
			break;
		buffer_pop(format->report, 1);
	}
	buffer_putc(format->report, '\n');
	buffer_putc(format->report, '\0');

	return buffer_get_ptr(format->report);
}

void
report_format_prologue(Report_Format *format)
{
	if (format->callbacks.prologue)
		format->callbacks.prologue(format);
}

void
report_format_epilogue(Report_Format *format)
{
	if (format->callbacks.epilogue)
		format->callbacks.epilogue(format);
}

void
report_format_subject(Report_Format *format, const char *fmt, ...)
{
	if (!format->callbacks.subject)
		return;

	va_list ap;
	va_start(ap, fmt);
	format->callbacks.subject(format, fmt, ap);
	va_end(ap);
}

int
report_format_section_open(Report_Format *format, const char *name, uint32_t flags)
{
	format->callbacks.section_open(format, name, flags);
	return 1;
}

int
report_format_section_close(Report_Format *format)
{
	if (format->callbacks.section_close)
		format->callbacks.section_close(format);
	return 0;
}

void
report_format_verbatim(Report_Format *format, const char *verbatim, size_t verbatim_length)
{
	format->callbacks.verbatim(format, verbatim, verbatim_length);
}

void
report_format_markdown(Report_Format *format, const char *markdown, size_t markdown_length)
{
	format->callbacks.markdown(format, markdown, markdown_length);
}

int
report_format_table_open(Report_Format *format)
{
	if (format->callbacks.table_open)
		format->callbacks.table_open(format);
	return 1;
}

int
report_format_table_close(Report_Format *format)
{
	format->callbacks.table_close(format);
	return 0;
}

void
report_format_table_row(Report_Format *format, const char *key, const char *val, ...)
{
	va_list ap;
	va_start(ap, val);
	format->callbacks.table_row(format, key, val, ap);
	va_end(ap);
}
