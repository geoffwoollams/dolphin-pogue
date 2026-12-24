/* What a GameCube disc starts with: it says where the program is on the disc (its header has that) and where it starts. */
typedef unsigned int u32;
static int asked;
static void report(void *print) { (void)print; }
static int next(void **to, u32 *size, u32 *from)
{
    if (asked++) return 0;
    *to = (void *)0x80004000;
    *size = 0x8000;
    *from = 0x10000;
    return 1;
}
static void *entry(void) { return (void *)0x80004000; }
void _start(void **init, void **main, void **close) { *init = (void *)report, *main = (void *)next, *close = (void *)entry; }
