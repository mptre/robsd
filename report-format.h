#include <stddef.h>
#include <stdint.h>

typedef struct Report_Format Report_Format;
struct arena;
struct arena_scope;

enum {
	Report_Format_Color_Red = UINT32_C(1) << 0,
};

#define report_format_section(format, name, flags)					\
	for (int _section = report_format_section_open((format), (name), (flags));	\
	    _section;									\
	    _section = report_format_section_close(format))

#define report_format_table(format)							\
	for (int _table = report_format_table_open(format);				\
	    _table;									\
	    _table = report_format_table_close(format))

Report_Format *report_format_plain(struct arena *, struct arena_scope *);
Report_Format *report_format_html(struct arena *, struct arena_scope *);
const char *report_format_to_str(Report_Format *);

void report_format_prologue(Report_Format *);
void report_format_epilogue(Report_Format *);
void report_format_subject(Report_Format *, const char *, ...)
	__attribute__((format(printf, 2, 3)));
int report_format_section_open(Report_Format *, const char *, uint32_t);
int report_format_section_close(Report_Format *);
void report_format_verbatim(Report_Format *, const char *, size_t);
void report_format_markdown(Report_Format *, const char *, size_t);
int report_format_table_open(Report_Format *);
int report_format_table_close(Report_Format *);
void report_format_table_row(Report_Format *, const char *, const char *, ...)
	__attribute__((format(printf, 3, 4)));
