/* A GameCube program for the tests. It fills the picture with a colour, and says what it sees on the console's serial port,
 * which goes to log.txt: the controllers, what is on the memory card, the disc, and frames that came over the network.
 * tests/images.py sets what it does. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

enum { CARD = 1, NETWORK = 2, CONTENT = 4 };
struct { char mark[8]; u32 does, color, id; } setup __attribute__((section(".setup"))) = {"SETUP!!", 0, 0x515A51F0, 1};

#define R16(a) (*(volatile u16 *)(0xCC000000 + (a)))
#ifdef WII /* has the serial buses and the controllers elsewhere */
#define R32(a) (*(volatile u32 *)(((a) < 0x6000 ? 0xCC000000 : 0xCD000000) + (a)))
#else
#define R32(a) (*(volatile u32 *)(0xCC000000 + (a)))
#endif

/* ---- the serial buses: channel, then device */
static void pick(int channel, int device) { R32(0x6800 + channel * 0x14) = (1u << device) << 7 | 5 << 4; }
static void let_go(int channel) { R32(0x6800 + channel * 0x14) = 0; }
static u32 pass(int channel, u32 data, int size, int out)
{
    const u32 at = 0x6800 + (u32)channel * 0x14;
    R32(at + 0x10) = data;
    R32(at + 0x0C) = 1u | (u32)out << 2 | (u32)(size - 1) << 4;
    while (R32(at + 0x0C) & 1) {}
    return R32(at + 0x10);
}

/* ---- text */
static char line[200];
static int length;
static void put(const char *text) { while (*text && length < 190) line[length++] = *text++; }
static void number(u32 value)
{
    char digits[11];
    int i = 10;
    digits[10] = 0;
    do digits[--i] = (char)('0' + value % 10), value /= 10; while (value);
    put(digits + i);
}
static void hex(u32 value, int digits) { while (digits--) { char c[2] = {"0123456789abcdef"[value >> digits * 4 & 15], 0}; put(c); } }
static void say(void)
{
    line[length++] = '\r';
    pick(0, 1);
    pass(0, 0xA0010000, 4, 1);
    for (int i = 0; i < length; ++i) pass(0, (u32)(u8)line[i] << 24, 1, 1);
    let_go(0);
    length = 0;
}

/* ---- the picture: 640x480, one colour */
static void picture(u32 color)
{
    volatile u32 *const at = (volatile u32 *)0xC0600000;
    for (int i = 0; i < 640 * 480 / 2; ++i) at[i] = color;
    R16(0x2000) = 0x0F06;
    R16(0x2002) = 0x0001;
    R32(0x2004) = 0x476901AD;
    R32(0x2008) = 0x02EA5140;
    R32(0x200C) = 0x00030018;
    R32(0x2010) = 0x00020019;
    R32(0x2014) = 0x410C410C;
    R32(0x2018) = 0x40ED40ED;
    R32(0x201C) = 0x10000000 | 0x600000 >> 5;
    R32(0x2024) = 0x10000000 | (0x600000 + 1280) >> 5;
    R16(0x2048) = 0x2850;
    R16(0x204A) = 0x0100;
}
static void frame(void)
{
    while (R16(0x202C) >= 200) {}
    while (R16(0x202C) < 200) {}
}

/* ---- the memory card: 16 bytes in its last block but ten */
enum { AT = 200 * 0x2000 };
static void card_command(u32 command, u32 at) { pass(0, command << 24 | (at >> 17 & 127) << 16 | (at >> 9 & 255) << 8 | (at >> 7 & 3), 4, 1); }
static void wait_card(void) { for (int i = 0; i < 3; ++i) frame(); }
static void card(void)
{
    u32 id, count, mark;
    pick(0, 0);
    pass(0, 0, 2, 1);
    id = pass(0, 0, 4, 0);
    let_go(0);
    if (id > 0x80) { put("card: none"); say(); return; }
    pick(0, 0);
    card_command(0x52, AT);
    pass(0, 0, 1, 1);
    pass(0, 0, 4, 1);
    mark = pass(0, 0, 4, 0);
    count = pass(0, 0, 4, 0);
    let_go(0);
    if (mark != 0x504F4755) count = 0;
    put("card: "), number(id), put(" Mbit, started "), number(++count), put(" times"), say();
    pick(0, 0);
    pass(0, 0xF1000000 | (AT >> 17 & 127) << 16 | (AT >> 9 & 255) << 8, 3, 1);
    let_go(0);
    wait_card();
    pick(0, 0);
    card_command(0xF2, AT);
    pass(0, 0, 1, 1);
    pass(0, 0x504F4755, 4, 1);
    pass(0, count, 4, 1);
    let_go(0);
    wait_card();
    put("card: written"), say();
}

/* ---- the network adapter */
static u32 net_read(u32 at, int size)
{
    pick(0, 2);
    pass(0, 0x80000000 | at << 8, 4, 1);
    const u32 value = pass(0, 0, size, 0);
    let_go(0);
    return value >> (4 - size) * 8;
}
static void net_write(u32 at, u32 value, int size)
{
    pick(0, 2);
    pass(0, 0xC0000000 | at << 8, 4, 1);
    pass(0, value << (4 - size) * 8, size, 1);
    let_go(0);
}
static u32 page = 1;
static u8 packet[1600];
static int net_open(void)
{
    pick(0, 2);
    pass(0, 0, 2, 1);
    const u32 id = pass(0, 0, 4, 0);
    let_go(0);
    if (id != 0x04020200) { put("network: none"), say(); return 0; }
    net_write(0, 1, 1);
    net_write(0, 0, 1);
    net_write(0x0A, 0x0100, 2);
    net_write(0x16, 0x0100, 2);
    net_write(0x18, 0x0100, 2);
    net_write(0x1A, 0x0F00, 2);
    net_write(0x20, 0x0009BF00, 4);
    net_write(0x24, setup.id, 2);
    net_write(0x01, 0x10, 1);
    net_write(0x08, 0, 1);
    net_write(0x00, 8, 1);
    put("network: ready"), say();
    return 1;
}
/* to everyone, or to the one with that number */
static void net_send(u32 to, u32 count, u32 size)
{
    for (u32 i = 0; i < size; ++i) packet[i] = (u8)(i * 7 + count);
    for (u32 i = 0; i < 6; ++i) packet[i] = to ? i == 1 ? 0x09 : i == 2 ? 0xBF : 0 : 0xFF, packet[6 + i] = i == 1 ? 0x09 : i == 2 ? 0xBF : 0;
    if (to) packet[4] = (u8)(to >> 8), packet[5] = (u8)to;
    packet[10] = (u8)(setup.id >> 8), packet[11] = (u8)setup.id;
    packet[12] = 0x88, packet[13] = 0xB5, packet[14] = (u8)(size >> 8), packet[15] = (u8)size, packet[16] = (u8)count;
    pick(0, 2);
    pass(0, 0xC0000000 | 0x48 << 8, 4, 1);
    for (u32 i = 0; i < size; ++i) pass(0, (u32)packet[i] << 24, 1, 1);
    let_go(0);
    net_write(0, 8 | 4, 1);
}
static u32 got, wrong, heard_from, got_from[16]; /* by the sender's number */
static void net_receive(void)
{
    for (int most = 0; most < 16; ++most)
    {
        const u32 end = net_read(0x16, 1);
        if (end == page) return;
        const u32 status = net_read(page << 8, 4);
        const u32 next = (status >> 24 | (status >> 16 & 15) << 8);
        const u32 size = ((status >> 20 & 15) | (status >> 8 & 255) << 4) - 4;
        if (next < 1 || next > 15 || size > 1518) { put("network: a broken page"), say(); page = end; }
        else
        {
            u32 at = (page << 8) + 4;
            for (u32 i = 0; i < size; ++i)
            {
                packet[i] = (u8)net_read(at, 1);
                if (++at == 0x1000) at = 0x100;
            }
            page = next;
            const u32 said = (u32)packet[14] << 8 | packet[15];
            int good = packet[12] == 0x88 && packet[13] == 0xB5 && said <= size && said >= 18;
            for (u32 i = 17; good && i < said; ++i) good = packet[i] == (u8)(i * 7 + packet[16]);
            if (good) ++got, heard_from = (u32)packet[10] << 8 | packet[11], ++got_from[heard_from & 15];
            else ++wrong;
        }
        net_write(0x18, page << 8, 2);
    }
}

#ifdef WII
static void content(void), content_again(void);
#endif

void _start(void)
{
    u32 before[4] = {~0u, ~0u, ~0u, ~0u};
    int network = 0;
    picture(setup.color);
    put("test: started, id "), number(setup.id), say();
    for (u32 i = 0; i < 4; ++i) R32(0x6400 + i * 12) = 0x00400300;
    R32(0x6438) = 0x80000000;
    R32(0x6430) = 0x00F702F0;
    if (setup.does & CARD) card();
#ifdef WII
    if (setup.does & CONTENT) content();
#endif
    if (setup.does & NETWORK) network = net_open();
    for (u32 count = 0;; ++count)
    {
        frame();
        for (u32 i = 0; i < 4; ++i)
        {
            const u32 high = R32(0x6404 + i * 12), low = R32(0x6408 + i * 12);
            const u32 sticks = (high >> 12 & 15) << 4 | (high >> 4 & 15), now = (high & 0x80000000) ? 0xFFFFFFFF : (high >> 16 & 0x1FFF) << 16 | sticks;
            (void)low;
            if (now == before[i]) continue;
            before[i] = now;
            put("pad "), number(i + 1), put(": ");
            if (now == 0xFFFFFFFF) put("none");
            else hex(now >> 16, 4), put(" "), hex(high & 0xFFFF, 4), put(" "), hex(low, 8);
            say();
        }
        if (network)
        {
            net_receive();
            if (count % 2) net_send(count % 4 == 1 ? 0 : heard_from, count, 60 + count * 37 % 1455);
            if (count % 120 == 119)
            {
                put("network: "), number(got), put(" good, "), number(wrong), put(" wrong, from");
                for (u32 i = 0; i < 16; ++i)
                    if (got_from[i]) put(" "), number(i), put(":"), number(got_from[i]);
                say();
            }
        }
#ifdef WII
        if (setup.does & CONTENT && count % 60 == 59) content_again();
#endif
        if (count % 300 == 299) put("frame "), number(count + 1), say();
    }
}
