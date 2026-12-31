/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* newlib's snprintf pulls these in; nothing here uses files. */
int _close(int f);
int _fstat(int f, void *s);
int _getpid(void);
int _isatty(int f);
int _kill(int p, int s);
int _lseek(int f, int o, int w);
int _read(int f, char *b, int n);
int _write(int f, const char *b, int n);
int _close(int f) { (void)f; return -1; }
int _fstat(int f, void *s) { (void)f; (void)s; return -1; }
int _getpid(void) { return 1; }
int _isatty(int f) { (void)f; return 0; }
int _kill(int p, int s) { (void)p; (void)s; return -1; }
int _lseek(int f, int o, int w) { (void)f; (void)o; (void)w; return -1; }
int _read(int f, char *b, int n) { (void)f; (void)b; (void)n; return -1; }
int _write(int f, const char *b, int n) { (void)f; (void)b; (void)n; return -1; }
