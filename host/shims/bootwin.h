#ifndef GT_BOOTWIN_H
#define GT_BOOTWIN_H

#define BOOT_TEXT 96

typedef struct {
    char text[BOOT_TEXT];
    volatile long text_seq;
    volatile long done_kb, total_kb;
    volatile long cancel;
} boot_progress;

void boot_text(boot_progress *p, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void boot_steps(boot_progress *p, unsigned long long done, unsigned long long total);
void boot_run(const char *title, void (*work)(void *ctx, boot_progress *p), void *ctx);

#endif
