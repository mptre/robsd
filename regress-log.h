struct buffer;

#define REGRESS_LOG_FAILED		0x00000001U
#define REGRESS_LOG_SKIPPED		0x00000002U
#define REGRESS_LOG_XFAILED		0x00000004U
#define REGRESS_LOG_XPASSED		0x00000008U
#define REGRESS_LOG_NEWLINE		0x00000010U
#define REGRESS_LOG_PEEK		0x00000020U
#define REGRESS_LOG_INFO		0x00000040U

int	regress_log_parse(const char *, struct buffer *, unsigned int);
int	regress_log_peek(const char *, unsigned int);
int	regress_log_trim(const char *, struct buffer *);
