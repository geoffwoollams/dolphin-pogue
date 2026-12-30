/* The same program as a Wii title, which also looks for its downloadable content (title 00010005-wTSE) as games do: it asks
 * the console's system, and reads bytes that count by seven. */
#define WII
#include "game.c"

/* ---- the console's system: a request in memory that both see, and one answer at a time */
#define WII32(a) (*(volatile u32 *)(0xCD000000 + (a)))
static volatile u32 request[8] __attribute__((aligned(32))), vectors[16] __attribute__((aligned(32)));
static volatile u32 title[2] __attribute__((aligned(32))), numbers[8] __attribute__((aligned(32)));
static u8 view[0xD8] __attribute__((aligned(32))), data[0x8000] __attribute__((aligned(32)));
static u32 place(const volatile void *at) { return (u32)at & 0x3FFFFFFF; }
static int ask(u32 command, int file, u32 a, u32 b, u32 c, u32 d)
{
    request[0] = command, request[1] = 0, request[2] = (u32)file, request[3] = a, request[4] = b, request[5] = c, request[6] = d;
    WII32(0) = place(request);
    WII32(4) = 1;
    /* (that it was heard, also what was said while the console started) */
    while (!(WII32(4) & 4))
        if (WII32(4) & 2) WII32(4) = 2;
    WII32(4) = 4;
    return (int)request[1];
}
static int open(const char *path, u32 mode) { return ask(1, 0, place(path), mode, 0, 0); }
static void vector(int which, const volatile void *at, u32 size) { vectors[which * 2] = place(at), vectors[which * 2 + 1] = size; }
static int system_file, content_file[2];
static int call(u32 what, u32 in, u32 out) { return ask(7, system_file, what, in, out, place(vectors)); }

static void result(const char *what, int value)
{
    put("content: "), put(what), put(" ");
    if (value < 0) put("-"), value = -value;
    number((u32)value), say();
}
static int wrong_bytes(int which, u32 from, u32 size)
{
    int bad = 0, got;
    numbers[0] = (u32)content_file[which], numbers[1] = from, numbers[2] = 0;
    vector(0, &numbers[0], 4), vector(1, &numbers[1], 4), vector(2, &numbers[2], 4);
    if (call(0x23, 3, 0) != (int)from) return -1;
    for (u32 i = 0; i < size; ++i) data[i] = 0;
    vector(0, &numbers[0], 4), vector(1, data, size);
    if ((got = call(0x0A, 1, 1)) != (int)size) return -2;
    for (u32 i = 0; i < size; ++i) bad += data[i] != (u8)((from + i) * 7);
    return bad;
}
static void content(void)
{
    title[0] = 0x00010005, title[1] = 0x77545345;
    system_file = open("/dev/es", 0);
    vector(0, title, 8), vector(1, &numbers[4], 4);
    result("tickets", call(0x12, 1, 1) ? -1 : (int)numbers[4]);
    vector(0, title, 8), vector(1, &numbers[4], 4);
    result("parts", call(0x10, 1, 1) ? -1 : (int)numbers[4]);
    for (int i = 0; i < 2; ++i)
    {
        numbers[0] = (u32)i + 1;
        vector(0, title, 8), vector(1, view, sizeof view), vector(2, &numbers[0], 4);
        content_file[i] = call(0x24, 3, 0);
        result(i ? "shared part opened" : "opened", content_file[i] >= 0);
    }
    result("wrong at the start", wrong_bytes(0, 0, 0x8000));
    result("wrong in the middle", wrong_bytes(0, 32771, 5000));
    result("wrong at the end", wrong_bytes(0, 69000, 1000));
    result("wrong in the shared part", wrong_bytes(1, 0, 500));
    result("written", open("/title/00010005/77545345/content/00000001.app", 2) >= 0);
    static const char gone[64] __attribute__((aligned(32))) = "/title/00010005/77545345/content/00000001.app";
    static const char folder[64] __attribute__((aligned(32))) = "/title/00010005/77545345/content";
    const int storage = open("/dev/fs", 0);
    result("removed", ask(6, storage, 7, place(gone), 64, 0) >= 0);
    vector(0, folder, 64), vector(1, &numbers[4], 4);
    result("files", ask(7, storage, 4, 1, 1, place(vectors)) ? -1 : (int)numbers[4]);
    result("shop", open("/shared2/ec/shopsetu.log", 1) >= 0);
}
static void content_again(void) { result("wrong again", wrong_bytes(0, 12345, 3000)); }
