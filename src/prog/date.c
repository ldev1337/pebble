
#include "ulib.h"

struct utc_tm {
    i64 year;
    int mon, mday, hour, min, sec, wday, yday;
};

static const char *const wd[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *const wday[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const mo[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char *const month[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static const u8 mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

#define OUT_CAP 256
#define WIDTH_MAX 100000

static char outbuf[OUT_CAP];
static usize outlen;
static int outerr;

static int flush_out(void) {
    if (!outlen || outerr) return !outerr;
    if (writeall(1, outbuf, outlen) < 0) outerr = 1;
    outlen = 0;
    return !outerr;
}

static void outc(char c) {
    if (outerr) return;
    if (outlen == sizeof outbuf && !flush_out()) return;
    outbuf[outlen++] = c;
}

static void outs(const char *s) {
    while (*s) outc(*s++);
}

static int leap(i64 y) {
    return !(y % 4) && ((y % 100) || !(y % 400));
}

static void breakdown(u64 t, struct utc_tm *tm) {
    u64 days = t / 86400;
    u32 s = (u32)(t % 86400);
    i64 z = (i64)days + 719468;
    i64 era = z / 146097;
    i64 doe = z - era * 146097;
    i64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    i64 y = yoe + era * 400;
    i64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    i64 mp = (5 * doy + 2) / 153;
    i64 d = doy - (153 * mp + 2) / 5 + 1;
    i64 m = mp + (mp < 10 ? 3 : -9);
    y += m <= 2;

    tm->year = y;
    tm->mon = (int)m - 1;
    tm->mday = (int)d;
    tm->hour = s / 3600;
    tm->min = s / 60 % 60;
    tm->sec = s % 60;
    tm->wday = (int)((days + 4) % 7);
    tm->yday = (int)d - 1;

    for (int i = 0; i < tm->mon; i++)
        tm->yday += mdays[i] + (i == 1 && leap(y));
}

static int weeks_in_year(i64 y, int jan1) {
    return jan1 == 4 || (jan1 == 3 && leap(y)) ? 53 : 52;
}

static void iso_week(const struct utc_tm *t, i64 *year, int *week) {
    int jan1 = (t->wday - t->yday % 7 + 7) % 7;
    int wd = t->wday ? t->wday : 7;
    int w = (t->yday + 1 - wd + 10) / 7;

    *year = t->year;

    if (w < 1) {
        i64 py = t->year - 1;
        int pj = (jan1 + 7 - (leap(py) ? 2 : 1)) % 7;
        *year = py;
        *week = weeks_in_year(py, pj);
    } else if (w > weeks_in_year(t->year, jan1)) {
        *year = t->year + 1;
        *week = 1;
    } else {
        *week = w;
    }
}

static void put_num(u64 n, unsigned width, char pad) {
    char b[24];
    unsigned len = 0;

    do {
        b[len++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);

    while (width > len) {
        outc(pad);
        width--;
    }

    while (len) outc(b[--len]);
}

static void put_year(i64 year, unsigned width, int plus, unsigned base) {
    char b[24];
    u64 n = year < 0 ? (u64)(-(year + 1)) + 1 : (u64)year;
    unsigned len = 0;

    do {
        b[len++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);

    int sign = year < 0 || (plus && (len > base || width > base));

    if (sign) outc(year < 0 ? '-' : '+');

    unsigned pad = width > len + (unsigned)sign ? width - len - (unsigned)sign : 0;
    while (pad--) outc('0');

    while (len) outc(b[--len]);
}

static void format(const char *f, const struct utc_tm *t) {
    while (*f) {
        if (*f != '%') {
            outc(*f++);
            continue;
        }

        f++;
        char flag = 0;
        if (*f == '0' || *f == '+') flag = *f++;

        unsigned width = 0;
        while (*f >= '0' && *f <= '9') {
            unsigned d = (unsigned)(*f++ - '0');
            if (width <= (WIDTH_MAX - d) / 10)
                width = width * 10 + d;
            else
                width = WIDTH_MAX;
        }

        char mod = 0;
        if (*f == 'E' || *f == 'O') mod = *f++;

        char c = *f ? *f++ : '\0';

        switch (c) {
        case '%': outc('%'); break;
        case 'a': outs(wd[t->wday]); break;
        case 'A': outs(wday[t->wday]); break;
        case 'b':
        case 'h': outs(mo[t->mon]); break;
        case 'B': outs(month[t->mon]); break;
        case 'c': format("%a %b %e %T %Y", t); break;
        case 'C':
            put_year(t->year / 100, width ? width : 2, flag == '+', 2);
            break;
        case 'd': put_num(t->mday, 2, '0'); break;
        case 'D': format("%m/%d/%y", t); break;
        case 'e': put_num(t->mday, 2, ' '); break;
        case 'F':
            if (width) {
                if (width < 6) width = 6;
                put_year(t->year, width - 6, flag == '+', 4);
            } else {
                put_year(t->year, 4, 1, 4);
            }
            outc('-');
            put_num(t->mon + 1, 2, '0');
            outc('-');
            put_num(t->mday, 2, '0');
            break;
        case 'g': {
            i64 y;
            int w;
            iso_week(t, &y, &w);
            put_num((u64)(y % 100), 2, '0');
            break;
        }
        case 'G': {
            i64 y;
            int w;
            iso_week(t, &y, &w);
            put_year(y, width, flag == '+', 4);
            break;
        }
        case 'H': put_num(t->hour, 2, '0'); break;
        case 'I': put_num(t->hour % 12 ? t->hour % 12 : 12, 2, '0'); break;
        case 'j': put_num((u64)t->yday + 1, 3, '0'); break;
        case 'm': put_num(t->mon + 1, 2, '0'); break;
        case 'M': put_num(t->min, 2, '0'); break;
        case 'n': outc('\n'); break;
        case 'p': outs(t->hour < 12 ? "AM" : "PM"); break;
        case 'r': format("%I:%M:%S %p", t); break;
        case 'R': format("%H:%M", t); break;
        case 'S': put_num(t->sec, 2, '0'); break;
        case 't': outc('\t'); break;
        case 'T': format("%H:%M:%S", t); break;
        case 'u': put_num(t->wday ? t->wday : 7, 1, '0'); break;
        case 'U': put_num((u64)(t->yday + 7 - t->wday) / 7, 2, '0'); break;
        case 'V': {
            i64 y;
            int w;
            iso_week(t, &y, &w);
            put_num((u64)w, 2, '0');
            break;
        }
        case 'w': put_num(t->wday, 1, '0'); break;
        case 'W': put_num((u64)(t->yday + 7 - (t->wday + 6) % 7) / 7, 2, '0'); break;
        case 'x': format("%m/%d/%y", t); break;
        case 'X': format("%T", t); break;
        case 'y': put_num((u64)(t->year % 100), 2, '0'); break;
        case 'Y': put_year(t->year, width, flag == '+', 4); break;
        case 'z': outs("+0000"); break;
        case 'Z': outs("UTC"); break;
        default:
            outc('%');
            if (mod) outc(mod);
            if (c) outc(c);
            break;
        }
    }
}

static int utc_timezone(void) {
    const char *tz = getenv("TZ");

    if (!tz || !*tz) return 1;

    return !strcmp(tz, "UTC0") || !strcmp(tz, "GMT0") ||
           !strcmp(tz, "UTC") || !strcmp(tz, "GMT");
}

int main(int argc, char **argv) {
    int i = 1;
    int utc = 0;

    if (i < argc && !strcmp(argv[i], "-u")) {
        utc = 1;
        i++;
    }

    if (argc - i > 1 || (i < argc && argv[i][0] != '+'))
        return die(1, "usage: date [-u] [+format]\n");

    if (!utc && !utc_timezone())
        return die(1, "date: non-UTC TZ unsupported; use -u\n");

    const char *fmt = i < argc ? argv[i] + 1 : "%a %b %e %H:%M:%S %Z %Y";

    struct utc_tm tm;
    breakdown(time_sec(), &tm);
    format(fmt, &tm);

    outc('\n');
    return flush_out() ? 0 : 1;
}
