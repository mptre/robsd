typedef struct Report_Format Report_Format;
struct arena;
struct config;

int report_generate(struct config *, const char *, Report_Format *, struct arena *);
