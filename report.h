typedef struct Report_Format Report_Format;
struct arena;
struct config;

enum {
	REPORT_FORMAT_MARKDOWN = 1,
};

int report_generate(struct config *, const char *, Report_Format *, struct arena *);
