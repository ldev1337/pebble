#include "ulib.h"
/* peb: Pebble ELF bundler. Native and Linux x86-64 ELF files share /bin; the kernel selects the loader. */
#define BIN "/bin"
#define POOL "/var/peb/pool"
#define DB "/var/peb/db"
#define USAGE "usage: peb add [-f] SRC|POOL_NAME [NAME] | rm NAME... | ls [PAT] | info NAME | check [PAT] | up [NAME...] | find [PAT]\n"
#define ELF_ET_EXEC 2
#define ELF_ET_DYN 3
#define ELF_EM_X86_64 62
#define ELF_PT_LOAD 1
#define ELF_PT_INTERP 3
#define ELF_PT_GNU_STACK 0x6474e551u
#define ELF_PF_X 1u
#define ELF_NATIVE 1
#define ELF_LINUX 2
#define ELF_MAX_PH 32
#define ELF_NATIVE_PH 16
#define ELF_NATIVE_MAX (16ULL << 20)
#define LINUX_PIE_BASE 0x555555554000ULL
#define LINUX_USER_LO 0x200000ULL
#define LINUX_USER_HI 0x800000000000ULL
#define PAGE_SIZE 4096ULL
#define IO_SIZE 1024
#define DB_LINE_SIZE (3 * KPATH_MAX + 128)

struct elf64_ehdr {
    u8 ident[16];
    u16 type, machine;
    u32 version;
    u64 entry, phoff, shoff;
    u32 flags;
    u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct elf64_phdr {
    u32 type, flags;
    u64 offset, vaddr, paddr, filesz, memsz, align;
};
struct db_entry {
    char *name, *hash, *size, *source;
    int kind;
};
static int force;
static unsigned temp_seq;
static char io_buf[IO_SIZE];

static const char *kind_name(int kind) { return kind == ELF_NATIVE ? "native" : kind == ELF_LINUX ? "linux" : "unknown"; }
static int rep(int r, const char *what) {
    if (r) errfile("peb", what, r);
    return r != 0;
}
static int mk(const char *path) { return is_dir(path) ? 0 : mkdir(path); }
static int range_ok(u64 off, u64 len, u64 size) { return off <= size && len <= size - off; }
static int read_at(int fd, u64 off, void *buf, usize n) {
    if (off > (u64)(~0UL >> 1)) return E_NOEXEC;
    long p = lseek(fd, (long)off, KSEEK_SET);
    if (p < 0 || (u64)p != off) return E_NOEXEC;
    usize done = 0;
    while (done < n) {
        long r = read(fd, (char *)buf + done, n - done);
        if (r < 0) return (int)r;
        if (!r) return E_NOEXEC;
        done += (usize)r;
    }
    return 0;
}

/* Match the kernel's exact dispatch rule: ET_DYN + e_entry==0 + no PT_INTERP is native.
 * Such a Linux ELF is inherently ambiguous and will also be routed to the native loader. */
static int elf_probe(const char *path, int *kind) {
    struct vnode vn;
    struct elf64_ehdr h;
    struct elf64_phdr ph[ELF_MAX_PH];
    char interp[KPATH_MAX];
    int fd = open(path, O_RDONLY), r = 0, has_interp = 0, loads = 0, entry_x = 0;
    u64 lo = ~(u64)0, hi = 0;
    if (fd < 0) return fd;
    if (vfs_stat(path, &vn) || vn.type != KT_FILE) {
        r = E_NOEXEC;
        goto out;
    }
    if (vn.size < sizeof h) {
        r = E_NOEXEC;
        goto out;
    }
    if ((r = read_at(fd, 0, &h, sizeof h))) goto out;
    if (memcmp(h.ident, "\177ELF\2\1\1", 7) || (h.ident[7] && h.ident[7] != 3) || h.machine != ELF_EM_X86_64 || h.version != 1 || h.ehsize != sizeof h || h.phentsize != sizeof(struct elf64_phdr) || !h.phnum || h.phnum > ELF_MAX_PH ||
        (h.type != ELF_ET_DYN && h.type != ELF_ET_EXEC) || h.phoff < sizeof h || !range_ok(h.phoff, (u64)h.phnum * sizeof(struct elf64_phdr), vn.size)) {
        r = E_NOEXEC;
        goto out;
    }
    if ((r = read_at(fd, h.phoff, ph, (usize)h.phnum * sizeof *ph))) goto out;
    for (int i = 0; i < h.phnum; i++) {
        struct elf64_phdr *p = &ph[i];
        if (p->type == ELF_PT_INTERP) {
            if (has_interp || p->filesz < 2 || p->filesz >= sizeof interp || !range_ok(p->offset, p->filesz, vn.size) || read_at(fd, p->offset, interp, (usize)p->filesz) || interp[0] != '/' || interp[p->filesz - 1] != 0) {
                r = E_NOEXEC;
                goto out;
            }
            has_interp = 1;
        }
        if (p->type != ELF_PT_LOAD) continue;
        if (!p->memsz || p->filesz > p->memsz || !range_ok(p->offset, p->filesz, vn.size) || p->vaddr > ~(u64)0 - p->memsz) {
            r = E_NOEXEC;
            goto out;
        }
        u64 end = p->vaddr + p->memsz;
        if (p->vaddr < lo) lo = p->vaddr;
        if (end > hi) hi = end;
        if ((p->flags & ELF_PF_X) && h.entry >= p->vaddr && h.entry < end) entry_x = 1;
        loads++;
    }
    if (!loads || !entry_x || lo >= hi) {
        r = E_NOEXEC;
        goto out;
    }
    if (h.type == ELF_ET_DYN && !h.entry && !has_interp) {
        if (h.phnum > ELF_NATIVE_PH || h.phoff > 0xffffffffULL || hi - lo > ELF_NATIVE_MAX || h.entry < lo || h.entry >= hi) {
            r = E_NOEXEC;
            goto out;
        }
        for (int i = 0; i < h.phnum; i++) {
            struct elf64_phdr *p = &ph[i];
            if (p->type == ELF_PT_LOAD && (p->vaddr > ELF_NATIVE_MAX || p->memsz > ELF_NATIVE_MAX || p->offset > 0xffffffffULL || p->filesz > 0xffffffffULL)) {
                r = E_NOEXEC;
                goto out;
            }
            if (p->type == ELF_PT_GNU_STACK && p->memsz > ELF_NATIVE_MAX) {
                r = E_NOEXEC;
                goto out;
            }
        }
        *kind = ELF_NATIVE;
    } else {
        u64 bias = h.type == ELF_ET_DYN ? LINUX_PIE_BASE : 0;
        if (h.entry > ~(u64)0 - bias || h.entry + bias >= LINUX_USER_HI) {
            r = E_NOEXEC;
            goto out;
        }
        for (int i = 0; i < h.phnum; i++) {
            struct elf64_phdr *p = &ph[i];
            if (p->type != ELF_PT_LOAD) continue;
            if (p->vaddr > ~(u64)0 - bias) {
                r = E_NOEXEC;
                goto out;
            }
            u64 va = p->vaddr + bias;
            if (va < LINUX_USER_LO || va >= LINUX_USER_HI || p->memsz > LINUX_USER_HI - va) {
                r = E_NOEXEC;
                goto out;
            }
            u64 end = va + p->memsz;
            u64 maplo = va & ~(PAGE_SIZE - 1), maphi = (end + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
            if (maplo < LINUX_USER_LO || maplo >= maphi || maphi > LINUX_USER_HI) {
                r = E_NOEXEC;
                goto out;
            }
        }
        *kind = ELF_LINUX;
    }
out:
    if (close(fd) < 0 && !r) r = E_IO;
    return r;
}

static int stream_file(const char *src, int out, u32 *hash, u64 *size) {
    int in = open(src, O_RDONLY), e = 0;
    long nr;
    if (in < 0) return in;
    *hash = 2166136261u;
    *size = 0;
    while ((nr = read(in, io_buf, sizeof io_buf)) > 0) {
        if (*size > ~(u64)0 - (u64)nr) {
            e = E_IO;
            break;
        }
        for (long i = 0; i < nr; i++) *hash = (*hash ^ (u8)io_buf[i]) * 16777619u;
        *size += (u64)nr;
        if (out >= 0 && writeall(out, io_buf, (usize)nr)) {
            e = E_IO;
            break;
        }
    }
    if (nr < 0 && !e) e = (int)nr;
    if (close(in) < 0 && !e) e = E_IO;
    return e;
}

static void temp_path(char *out, usize cap, const char *dir, const char *tag) {
    char pid[24], tick[24], seq[16];
    utoa((unsigned long)getpid(), 10, pid, sizeof pid);
    utoa((unsigned long)clock_ticks(), 16, tick, sizeof tick);
    utoa(++temp_seq, 10, seq, sizeof seq);
    out[0] = 0;
    append(out, cap, dir);
    append(out, cap, "/.");
    append(out, cap, tag);
    append(out, cap, ".");
    append(out, cap, pid);
    append(out, cap, ".");
    append(out, cap, tick);
    append(out, cap, ".");
    append(out, cap, seq);
}
static int path_exists(const char *path, int *exists, struct kstat *st) {
    struct kstat local;
    int r = lstat(path, st ? st : &local);
    if (!r) {
        *exists = 1;
        return 0;
    }
    if (r == E_NOENT) {
        *exists = 0;
        return 0;
    }
    return r;
}
static int unused_path(char *path, usize cap, const char *dir, const char *tag) {
    for (int i = 0; i < 32; i++) {
        int exists, r;
        temp_path(path, cap, dir, tag);
        if ((r = path_exists(path, &exists, 0))) return r;
        if (!exists) return 0;
    }
    return E_EXIST;
}
static int new_temp_file(char *path, usize cap, const char *dir, const char *tag) {
    for (int i = 0; i < 32; i++) {
        temp_path(path, cap, dir, tag);
        int fd = open(path, O_WRONLY | O_CREAT | O_EXCL);
        if (fd != E_EXIST) return fd;
    }
    return E_EXIST;
}
static int stage_copy(const char *src, char *tmp, usize cap, u32 *hash, u64 *size) {
    int fd = new_temp_file(tmp, cap, BIN, "peb"), r;
    if (fd < 0) return fd;
    r = stream_file(src, fd, hash, size);
    if (!r && fsync(fd) < 0) r = E_IO;
    if (close(fd) < 0 && !r) r = E_IO;
    if (r) unlink(tmp);
    return r;
}

static int db_read(char **out) {
    int fd = open(DB, O_RDONLY), r;
    *out = 0;
    if (fd == E_NOENT) return 0;
    if (fd < 0) return fd;
    *out = readfd(fd, 0);
    r = close(fd);
    if (!*out) return E_NOMEM;
    if (r < 0) {
        free(*out);
        *out = 0;
        return E_IO;
    }
    return 0;
}
static int line_named(const char *line, const char *name) {
    usize n = strlen(name);
    return !strncmp(line, name, n) && line[n] == ' ';
}
static const char *dbl(const char *db, const char *name) {
    while (db && *db) {
        if (line_named(db, name)) return db;
        db = strchr(db, '\n');
        if (db) db++;
    }
    return 0;
}
static int dbset(const char *name, const char *line) {
    char *db = 0, *out, *p;
    char tmp[128], bak[128];
    usize oldlen, linelen = line ? strlen(line) : 0, cap;
    int r, fd, exists, backed = 0;
    struct kstat st;
    if ((r = db_read(&db))) return r;
    oldlen = db ? strlen(db) : 0;
    if (oldlen > ~(usize)0 - linelen - 2) {
        free(db);
        return E_NOMEM;
    }
    cap = oldlen + linelen + 2;
    if (!(out = p = malloc(cap))) {
        free(db);
        return E_NOMEM;
    }
    for (const char *s = db; s && *s;) {
        const char *e = strchr(s, '\n');
        usize n = e ? (usize)(e - s) + 1 : strlen(s);
        if (!line_named(s, name)) {
            memcpy(p, s, n);
            p += n;
        }
        s += n;
    }
    if (line) {
        memcpy(p, line, linelen);
        p += linelen;
        *p++ = '\n';
    }
    fd = new_temp_file(tmp, sizeof tmp, "/var/peb", "db");
    if (fd < 0) {
        r = fd;
        goto done;
    }
    r = writeall(fd, out, (usize)(p - out));
    if (!r && fsync(fd) < 0) r = E_IO;
    if (close(fd) < 0 && !r) r = E_IO;
    if (r) {
        unlink(tmp);
        goto done;
    }
    if ((r = path_exists(DB, &exists, &st))) {
        unlink(tmp);
        goto done;
    }
    if (exists) {
        if (st.type != KT_FILE) {
            unlink(tmp);
            r = E_INVAL;
            goto done;
        }
        if ((r = unused_path(bak, sizeof bak, "/var/peb", "dbbak"))) {
            unlink(tmp);
            goto done;
        }
        if ((r = rename(DB, bak))) {
            unlink(tmp);
            goto done;
        }
        backed = 1;
    }
    if ((r = rename(tmp, DB))) {
        if (backed) rename(bak, DB);
        unlink(tmp);
        goto done;
    }
    if (backed) unlink(bak);
    r = 0;
done:
    free(out);
    free(db);
    return r;
}

static int name_valid(const char *s) {
    usize n = strlen(s);
    if (!n || n > 34 || !strcmp(s, ".") || !strcmp(s, "..")) return 0;
    for (usize i = 0; i < n; i++)
        if ((unsigned char)s[i] <= 32 || (unsigned char)s[i] >= 127 || s[i] == '/') return 0;
    return 1;
}
static int encode_source(const char *src, char *out, usize cap) {
    static const char hex[] = "0123456789ABCDEF";
    usize n = 0;
    for (; *src; src++) {
        unsigned char c = (unsigned char)*src;
        int safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' || c == '.' || c == '_' || c == '-';
        usize need = safe ? 1 : 3;
        if (n + need >= cap) return E_NAMETOOLONG;
        if (safe) out[n++] = (char)c;
        else {
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 15];
        }
    }
    out[n] = 0;
    return 0;
}
static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static int decode_source(const char *src, int encoded, char *out, usize cap) {
    usize n = 0;
    if (!encoded) return strlcpy(out, src, cap) < cap ? 0 : E_NAMETOOLONG;
    while (*src) {
        unsigned char c = (unsigned char)*src++;
        if (c == '%') {
            int a, b;
            if (!src[0] || !src[1]) return E_INVAL;
            a = hexval(src[0]);
            b = hexval(src[1]);
            if (a < 0 || b < 0 || !(c = (unsigned char)((a << 4) | b))) return E_INVAL;
            src += 2;
        }
        if (n + 1 >= cap) return E_NAMETOOLONG;
        out[n++] = (char)c;
    }
    out[n] = 0;
    return 0;
}
static int parse_entry(char *line, struct db_entry *e) {
    char *p = line, *b;
    e->name = tok(&p);
    b = tok(&p);
    e->kind = 0;
    if (!e->name || !b) return 0;
    if (!strcmp(b, "native")) {
        e->kind = ELF_NATIVE;
        e->hash = tok(&p);
    } else if (!strcmp(b, "linux")) {
        e->kind = ELF_LINUX;
        e->hash = tok(&p);
    } else e->hash = b; /* legacy: name hash size source */
    e->size = tok(&p);
    e->source = tok(&p);
    return e->hash && e->size && e->source;
}
static int make_db_line(char *line, usize cap, const char *name, int kind, u32 hash, u64 size, const char *source) {
    char hx[16], sz[24], enc[3 * KPATH_MAX + 1];
    int r = encode_source(source, enc, sizeof enc);
    if (r) return r;
    utoa(hash, 16, hx, sizeof hx);
    utoa((unsigned long)size, 10, sz, sizeof sz);
    usize need = strlen(name) + strlen(kind_name(kind)) + strlen(hx) + strlen(sz) + strlen(enc) + 4;
    if (need >= cap) return E_NAMETOOLONG;
    line[0] = 0;
    append(line, cap, name);
    append(line, cap, " ");
    append(line, cap, kind_name(kind));
    append(line, cap, " ");
    append(line, cap, hx);
    append(line, cap, " ");
    append(line, cap, sz);
    append(line, cap, " ");
    append(line, cap, enc);
    return 0;
}

/* Download hook: future repositories can fill a pool entry here. */
static int fetch(const char *name, const char *dst) {
    (void)name;
    (void)dst;
    return E_NOENT;
}

static int add(const char *arg, const char *requested_name) {
    char src[KPATH_MAX], name[40], dst[KPATH_MAX], tmp[128], bak[128];
    char line[DB_LINE_SIZE];
    struct vnode vn;
    struct kstat st;
    char *db = 0;
    u32 hash;
    u64 size;
    int kind, staged_kind, r, own, exists, backed = 0;
    if (strchr(arg, '/')) {
        if ((r = abspath(arg, src, sizeof src))) return r;
    } else if (path_join(src, sizeof src, POOL, arg)) return E_NAMETOOLONG;
    if ((r = vfs_stat(src, &vn))) {
        if (r != E_NOENT || (r = fetch(arg, src))) return r;
    }
    if ((r = elf_probe(src, &kind))) return r;
    base_name(requested_name ? requested_name : arg, name, sizeof name);
    if (!name_valid(name)) return E_INVAL;
    if (path_join(dst, sizeof dst, BIN, name)) return E_NAMETOOLONG;
    if ((r = db_read(&db))) return r;
    own = dbl(db, name) != 0;
    free(db);
    if ((r = path_exists(dst, &exists, &st))) return r;
    if (exists && st.type == KT_DIR) return E_ISDIR;
    if (exists && st.type != KT_FILE && st.type != KT_LINK) return E_INVAL;
    if (exists && !own && !force) return E_EXIST;
    if ((r = stage_copy(src, tmp, sizeof tmp, &hash, &size))) return r;
    if ((r = elf_probe(tmp, &staged_kind)) || staged_kind != kind) {
        unlink(tmp);
        return r ? r : E_NOEXEC;
    }
    if ((r = make_db_line(line, sizeof line, name, kind, hash, size, src))) {
        unlink(tmp);
        return r;
    }
    if (exists) {
        if ((r = unused_path(bak, sizeof bak, BIN, "pebbak"))) {
            unlink(tmp);
            return r;
        }
        if ((r = rename(dst, bak))) {
            unlink(tmp);
            return r;
        }
        backed = 1;
    }
    if ((r = rename(tmp, dst))) {
        if (backed) rename(bak, dst);
        unlink(tmp);
        return r;
    }
    if ((r = dbset(name, line))) {
        unlink(dst);
        if (backed) rename(bak, dst);
        return r;
    }
    if (backed) unlink(bak);
    char sizebuf[24];
    utoa((unsigned long)size, 10, sizebuf, sizeof sizebuf);
    printf("%s %s ELF %s (%s bytes)\n", own ? "updated" : "installed", kind_name(kind), name, sizebuf);
    return 0;
}

static int rm(const char *name) {
    char *db = 0, path[KPATH_MAX], bak[128];
    struct kstat st;
    int r, exists, backed = 0;
    if (!name_valid(name)) return E_INVAL;
    if ((r = db_read(&db))) return r;
    r = dbl(db, name) ? 0 : E_NOENT;
    free(db);
    if (r) return r;
    if (path_join(path, sizeof path, BIN, name)) return E_NAMETOOLONG;
    if ((r = path_exists(path, &exists, &st))) return r;
    if (exists) {
        if (st.type == KT_DIR) return E_ISDIR;
        if ((r = unused_path(bak, sizeof bak, BIN, "pebbak"))) return r;
        if ((r = rename(path, bak))) return r;
        backed = 1;
    }
    if ((r = dbset(name, 0))) {
        if (backed) rename(bak, path);
        return r;
    }
    if (backed) unlink(bak);
    return 0;
}

/* m: 0 ls (substring), 1 info (exact), 2 check (substring), 3 update (exact). */
static int walk(int m, const char *query) {
    char *db = 0, *p, *line;
    int r, rc = 0, count = 0;
    if ((r = db_read(&db))) return rep(r, DB);
    p = db;
    while (p && (line = nextline(&p))) {
        struct db_entry e;
        char path[KPATH_MAX], source[KPATH_MAX], hx[16], sz[24];
        int actual = 0, er;
        if (!parse_entry(line, &e) || !name_valid(e.name)) continue;
        if (query && (m & 1 ? strcmp(e.name, query) : !strstr(e.name, query))) continue;
        count++;
        if (path_join(path, sizeof path, BIN, e.name)) {
            rc = 1;
            continue;
        }
        er = elf_probe(path, &actual);
        if (m == 0) {
            if (decode_source(e.source, e.kind != 0, source, sizeof source)) strlcpy(source, "<invalid>", sizeof source);
            printf("%-20s %-7s %8s  %s\n", e.name, kind_name(e.kind ? e.kind : actual), e.size, source);
        } else if (m == 1) {
            if (decode_source(e.source, e.kind != 0, source, sizeof source)) strlcpy(source, "<invalid>", sizeof source);
            printf("name   %s\npath   %s\ntype   %s\nsize   %s bytes\nhash   %s\nsource %s\n", e.name, path, kind_name(actual ? actual : e.kind), e.size, e.hash, source);
        } else if (m == 2) {
            const char *status;
            u32 h;
            u64 n;
            if (er) status = er == E_NOENT ? "MISSING" : "INVALID";
            else if (stream_file(path, -1, &h, &n)) status = "UNREADABLE";
            else {
                utoa(h, 16, hx, sizeof hx);
                utoa((unsigned long)n, 10, sz, sizeof sz);
                status = strcmp(hx, e.hash) || strcmp(sz, e.size) || (e.kind && e.kind != actual) ? "MODIFIED" : "ok";
            }
            printf("%-20s %s\n", e.name, status);
            rc |= strcmp(status, "ok") != 0;
        } else {
            if ((r = decode_source(e.source, e.kind != 0, source, sizeof source))) rc |= rep(r, e.name);
            else rc |= rep(add(source, e.name), e.name);
        }
    }
    free(db);
    if (!count && query) {
        errmsg("peb", query, "not installed");
        return 1;
    }
    if (m == 0) printf("%d package(s)\n", count);
    return rc;
}

static int find(const char *query) {
    struct kdirent e;
    char *db = 0, path[KPATH_MAX];
    int r = db_read(&db);
    if (r) return rep(r, DB);
    for (int i = 0; !readdir(POOL, i, &e); i++) {
        int kind = 0;
        const char *type = "invalid";
        if (e.type != KT_FILE || (query && !strstr(e.name, query))) continue;
        if (!path_join(path, sizeof path, POOL, e.name) && !elf_probe(path, &kind)) type = kind_name(kind);
        printf("%c %-20s %8u  %s\n", dbl(db, e.name) ? '*' : ' ', e.name, e.size, type);
    }
    free(db);
    return 0;
}

int main(int argc, char **argv) {
    const char *cmd, *query;
    int n, rc = 0;
    if (argc < 2) return die(2, USAGE);
    if (mk("/var") || mk("/var/peb") || mk(POOL) || mk(BIN)) return die(1, "peb: cannot create package directories\n");
    cmd = argv[1];
    if (!strcmp(cmd, "add") || !strcmp(cmd, "install")) {
        int i = 2;
        if (i < argc && !strcmp(argv[i], "-f")) force = 1, i++;
        n = argc - i;
        if (n < 1 || n > 2) return die(2, USAGE);
        return rep(add(argv[i], n > 1 ? argv[i + 1] : 0), argv[i]);
    }
    n = argc - 2;
    if ((!strcmp(cmd, "rm") || !strcmp(cmd, "remove"))) {
        if (!n) return die(2, USAGE);
        for (int i = 2; i < argc; i++) rc |= rep(rm(argv[i]), argv[i]);
        return rc;
    }
    if (n > 1) return die(2, USAGE);
    query = n ? argv[2] : 0;
    if (!strcmp(cmd, "ls") || !strcmp(cmd, "list")) return walk(0, query);
    if (!strcmp(cmd, "info") && query) return walk(1, query);
    if (!strcmp(cmd, "check")) return walk(2, query);
    if (!strcmp(cmd, "up") || !strcmp(cmd, "update")) return walk(3, query);
    if (!strcmp(cmd, "find")) return find(query);
    return die(2, USAGE);
}
