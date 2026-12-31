/* boruixone.c —— BORUIX 原生 API（C 侧）实现：syscall 桩 + 句柄池 + 1:1 包装。
 *
 * 不依赖 libc：所有 syscall 经本文件自带的桩（syscall 快路径）。
 * 句柄 = 不透明指针，指向本文件里的静态描述符池（每类型 64 个）。
 */
#include <boruixone.h>

/* ---- syscall 号（domain | op；来源 tools/abi/constants.json）---- */
#define SYS_TASK_EXEC              0x30UL
#define SYS_TASK_SPAWN             0x31UL
#define SYS_TASK_WAIT              0x32UL
#define SYS_TASK_SIGNAL            0x33UL
#define SYS_TASK_EXIT              0x34UL
#define SYS_TASK_THREAD_SPAWN      0x35UL
#define SYS_TASK_THREAD_JOIN       0x36UL
#define SYS_TASK_GETTID            0x38UL
#define SYS_TASK_GETPID            0x39UL
#define SYS_TASK_IDENTITY_QUERY    0x3BUL
#define SYS_TASK_IDENTITY_SET      0x3CUL
#define SYS_TASK_GROUPS_SET        0x3DUL
#define SYS_TASK_GROUPS_GET        0x3EUL
#define SYS_STREAM_CREATE          0x11UL
#define SYS_STREAM_READ            0x12UL
#define SYS_STREAM_WRITE           0x13UL
#define SYS_STREAM_CLOSE           0x14UL
#define SYS_STREAM_DUP             0x15UL
#define SYS_STREAM_LOCK            0x16UL
#define SYS_STREAM_FSTAT           0x17UL
#define SYS_STREAM_FTRUNCATE       0x19UL
#define SYS_STREAM_FSYNC           0x1AUL
#define SYS_STREAM_FCHMOD          0x1BUL
#define SYS_STREAM_FCHOWN          0x1CUL
#define SYS_STREAM_SEEK            0x1DUL
#define SYS_STREAM_FLAGS           0x1EUL
#define SYS_ENTRY_CREATE           0x41UL
#define SYS_ENTRY_READ             0x42UL
#define SYS_ENTRY_UPDATE           0x43UL
#define SYS_ENTRY_DELETE           0x44UL
#define SYS_ENTRY_CHDIR            0x45UL
#define SYS_ENTRY_GETCWD           0x46UL
#define SYS_ENTRY_SYMLINK          0x47UL
#define SYS_ENTRY_READLINK         0x48UL
#define SYS_ENTRY_LINK             0x49UL
#define SYS_MEMORY_MAP             0x21UL
#define SYS_MEMORY_QUERY           0x22UL
#define SYS_MEMORY_GROW            0x23UL
#define SYS_MEMORY_UNMAP           0x24UL
#define SYS_MEMORY_PROTECT         0x25UL
#define SYS_SYNC_CREATE            0x71UL
#define SYS_SYNC_WAIT              0x72UL
#define SYS_SYNC_WAKE              0x73UL
#define SYS_SYNC_DELETE            0x74UL
#define SYS_POWER_OFF              0x91UL
#define SYS_POWER_REBOOT           0x92UL

/* 子动作常量（与 libsys::nr 一致）*/
#define STREAM_OFFSET_CURRENT      (~0UL)
#define ENTRY_READ_READDIR         0UL
#define ENTRY_READ_STAT            1UL
#define ENTRY_UPDATE_RENAME        0UL
#define ENTRY_UPDATE_CHMOD         1UL
#define ENTRY_UPDATE_CHOWN         2UL
#define ENTRY_KIND_DIRECTORY       0UL
#define ENTRY_KIND_FILE            1UL
#define PERM_READ_WRITE            3UL   /* readable|writable */
#define PIPE_ONLY_FLAGS            67UL  /* read|write|pipe */

/* ---- syscall 桩（syscall 快路径；与 libsys::syscall::invoke 同 ABI）---- */
static long bx_sys(unsigned long nr, unsigned long a1, unsigned long a2,
                   unsigned long a3, unsigned long a4, unsigned long a5,
                   unsigned long a6)
{
    long ret;
    register unsigned long r10 __asm__("r10") = a4;
    register unsigned long r8 __asm__("r8") = a5;
    register unsigned long r9 __asm__("r9") = a6;
    __asm__ volatile("syscall"
        : "=a"(ret)
        : "a"(nr), "D"(a1), "S"(a2), "d"(a3), "r"(r10), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory");
    return ret;
}

/* 错误位：bit63 置位 ⇒ 返回负 errno。 */
static err_t bx_err(long ret)
{
    if (((unsigned long)ret >> 63) != 0)
        return (err_t)(int)(-ret);
    return ERR_OK;
}

/* ---- 小工具（不依赖 libc）---- */
static size_t bx_strlen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static void bx_copy(void *d, const void *s, size_t n)
{
    unsigned char *dd = (unsigned char *)d;
    const unsigned char *ss = (const unsigned char *)s;
    for (size_t i = 0; i < n; i++) dd[i] = ss[i];
}

const char *ErrorStr(err_t e)
{
    switch (e) {
    case ERR_OK: return "ok";
    case ERR_NOT_PERMITTED: return "operation not permitted";
    case ERR_NOT_FOUND: return "not found";
    case ERR_INTERRUPTED: return "interrupted";
    case ERR_IO: return "i/o error";
    case ERR_ARG_LIST_TOO_LONG: return "argument list too long";
    case ERR_EXEC_FORMAT: return "exec format error";
    case ERR_BAD_FD: return "bad handle";
    case ERR_NO_CHILD: return "no child";
    case ERR_WOULD_BLOCK: return "would block";
    case ERR_OUT_OF_MEMORY: return "out of memory";
    case ERR_PERMISSION_DENIED: return "permission denied";
    case ERR_BAD_ADDRESS: return "bad address";
    case ERR_BUSY: return "busy";
    case ERR_ALREADY_EXISTS: return "already exists";
    case ERR_NOT_DIRECTORY: return "not a directory";
    case ERR_IS_DIRECTORY: return "is a directory";
    case ERR_INVALID_PARAM: return "invalid parameter";
    case ERR_NO_SPACE: return "no space";
    case ERR_ILLEGAL_SEEK: return "illegal seek";
    case ERR_READ_ONLY: return "read only";
    case ERR_OUT_OF_RANGE: return "out of range";
    case ERR_NAME_TOO_LONG: return "name too long";
    case ERR_NOT_EMPTY: return "directory not empty";
    case ERR_TOO_MANY_SYMLINKS: return "too many symbolic links";
    case ERR_NOT_SUPPORTED: return "not supported";
    case ERR_CORRUPT: return "corrupt";
    default: return "unknown error";
    }
}

/* ---- 句柄池 ---- */
#define BX_POOL 64

struct boruixone_task   { unsigned long long id; int used; };
struct boruixone_stream { unsigned long long id; int used; int borrowed; };
struct boruixone_sync   { unsigned long long id; int used; };
struct boruixone_thread { unsigned long long id; int used; void *stack; unsigned long long stack_len; };

struct bx_ent {
    unsigned long name_off;
    unsigned long name_len;
    unsigned long long size;
    unsigned long long ino;
    unsigned char kind;
};

struct boruixone_fslist {
    int used;
    char *text;
    unsigned long long text_len;
    struct bx_ent *ents;
    unsigned long long ents_len;
    size_t count;
};

static struct boruixone_task   tasks[BX_POOL];
static struct boruixone_stream streams[BX_POOL];
static struct boruixone_sync   syncs[BX_POOL];
static struct boruixone_thread threads[BX_POOL];
static struct boruixone_fslist lists[BX_POOL];

static struct boruixone_task *task_alloc(unsigned long long id)
{
    for (int i = 0; i < BX_POOL; i++)
        if (!tasks[i].used) { tasks[i].used = 1; tasks[i].id = id; return &tasks[i]; }
    return 0;
}

static struct boruixone_stream *stream_alloc(unsigned long long id)
{
    for (int i = 0; i < BX_POOL; i++)
        if (!streams[i].used) { streams[i].used = 1; streams[i].id = id; streams[i].borrowed = 0; return &streams[i]; }
    return 0;
}

static struct boruixone_sync *sync_alloc(unsigned long long id)
{
    for (int i = 0; i < BX_POOL; i++)
        if (!syncs[i].used) { syncs[i].used = 1; syncs[i].id = id; return &syncs[i]; }
    return 0;
}

static struct boruixone_thread *thread_alloc(unsigned long long id)
{
    for (int i = 0; i < BX_POOL; i++)
        if (!threads[i].used) { threads[i].used = 1; threads[i].id = id; return &threads[i]; }
    return 0;
}

static struct boruixone_fslist *list_alloc(void)
{
    for (int i = 0; i < BX_POOL; i++)
        if (!lists[i].used) { lists[i].used = 1; lists[i].count = 0; return &lists[i]; }
    return 0;
}


/* ================= task ================= */
/* 新参数域（a6）：argv 数组 / 子进程 stdio / cwd —— 布局与内核 SpawnSpec 镜像（7 字）。 */
static void fill_spec(const task_spec_t *spec, unsigned long long sp[7])
{
    unsigned long long argc = 0;
    if (spec->args) while (spec->args[argc]) argc++;
    sp[0] = (unsigned long long)spec->args;
    sp[1] = argc;
    sp[2] = spec->stdin  ? spec->stdin->id  : SPAWN_INHERIT;
    sp[3] = spec->stdout ? spec->stdout->id : SPAWN_INHERIT;
    sp[4] = spec->stderr ? spec->stderr->id : SPAWN_INHERIT;
    sp[5] = spec->cwd ? (unsigned long long)spec->cwd : 0;
    sp[6] = 0;
}

/* envp 收集：显式给了就用；NULL ⇒ 继承本进程 environ（滤掉内核保留键 PATH/PWD）。 */
extern char **environ;
static int bx_prefix(const char *s2, const char *pre)
{
    while (*pre) {
        if (*s2 != *pre) return 0;
        s2++;
        pre++;
    }
    return 1;
}

static size_t collect_env(const task_spec_t *spec, const char *out[64])
{
    const char *const *src = spec->env ? spec->env : (const char *const *)environ;
    size_t n = 0;
    if (!src) return 0;
    for (size_t i = 0; src[i] && n < 64; i++) {
        if (bx_prefix(src[i], "PATH=")) continue;
        if (bx_prefix(src[i], "PWD=")) continue;
        out[n++] = src[i];
    }
    return n;
}

err_t TaskStart(const task_spec_t *spec, task_t *out)
{
    if (!spec || !spec->image || !out) return ERR_INVALID_PARAM;

    unsigned long long sp[7];
    fill_spec(spec, sp);

    const char *envv[64];
    size_t envc = collect_env(spec, envv);

    long r = bx_sys(SYS_TASK_SPAWN, (unsigned long)spec->image, 0, 0,
                    envc ? (unsigned long)envv : 0UL, (unsigned long)envc,
                    (unsigned long)sp);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    struct boruixone_task *t = task_alloc((unsigned long long)r);
    if (!t) return ERR_OUT_OF_MEMORY;
    *out = t;
    return ERR_OK;
}

err_t TaskReplace(const task_spec_t *spec)
{
    if (!spec || !spec->image) return ERR_INVALID_PARAM;
    unsigned long long sp[7];
    fill_spec(spec, sp);
    const char *envv[64];
    size_t envc = collect_env(spec, envv);
    long r = bx_sys(SYS_TASK_EXEC, (unsigned long)spec->image, 0, 0,
                    envc ? (unsigned long)envv : 0UL, (unsigned long)envc,
                    (unsigned long)sp);
    return bx_err(r);   /* 成功不返回 */
}

err_t TaskWait(task_t t, unsigned long long timeout_ns, task_exit_t *exit)
{
    if (!t || !exit) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_TASK_WAIT, t->id, timeout_ns, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;   /* 超时（WouldBlock）不消费句柄 */
    exit->pid = t->id;
    exit->code = (unsigned long long)r;
    exit->signal = 0;
    t->used = 0;                 /* 成功即消费句柄 */
    return ERR_OK;
}

void TaskExit(int code)
{
    bx_sys(SYS_TASK_EXIT, (unsigned long)(unsigned)code, 0, 0, 0, 0, 0);
    for (;;) {}
}

err_t TaskSignal(task_t t, unsigned int sig)
{
    if (!t) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_TASK_SIGNAL, t->id, (unsigned long)sig, 0, 0, 0, 0));
}

err_t TaskCurrent(unsigned long long *pid)
{
    if (!pid) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_TASK_GETPID, 0, 0, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    *pid = (unsigned long long)r;
    return ERR_OK;
}

/* ================= thread ================= */
#define BX_THREAD_STACK (1024UL * 1024UL)

struct bx_thread_start { void (*entry)(void *); void *arg; };

/* 线程蹦床：内核把 rdi 设成 starter（这里 = 启动记录指针）后直跳本函数入口。 */
static void bx_thread_trampoline(struct bx_thread_start *rec)
{
    rec->entry(rec->arg);
    bx_sys(SYS_TASK_EXIT, 0, 0, 0, 0, 0, 0);
    for (;;) {}
}

err_t ThreadSpawn(void (*entry)(void *), void *arg, thread_t *out)
{
    if (!entry || !out) return ERR_INVALID_PARAM;
    void *stack = 0;
    err_t e = MemoryMap(BX_THREAD_STACK, &stack);
    if (e != ERR_OK) return e;
    /* 启动记录放栈底（栈从顶往下长）；starter 经 rdi 交给蹦床 */
    struct bx_thread_start *rec = (struct bx_thread_start *)stack;
    rec->entry = entry;
    rec->arg = arg;
    /* 内核把 rsp 设成 stack_top 后直跳；SysV ABI 要求函数体入口 rsp % 16 == 8 */
    unsigned long long top = ((unsigned long long)stack + BX_THREAD_STACK) & ~15ULL;
    top -= 8;
    long r = bx_sys(SYS_TASK_THREAD_SPAWN, (unsigned long)bx_thread_trampoline,
                    (unsigned long)top, (unsigned long)rec, 0, 0, 0);
    e = bx_err(r);
    if (e != ERR_OK) { MemoryUnmap(stack, BX_THREAD_STACK); return e; }
    struct boruixone_thread *th = thread_alloc((unsigned long long)r);
    if (!th) return ERR_OUT_OF_MEMORY;
    th->stack = stack;
    th->stack_len = BX_THREAD_STACK;
    *out = th;
    return ERR_OK;
}

err_t ThreadJoin(thread_t th, unsigned long long *code)
{
    if (!th) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_TASK_THREAD_JOIN, th->id, 0, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (code) *code = (unsigned long long)r;
    if (th->stack) MemoryUnmap(th->stack, th->stack_len);
    th->stack = 0;
    th->used = 0;                /* 成功即消费句柄 */
    return ERR_OK;
}

err_t ThreadCurrent(unsigned long long *tid)
{
    if (!tid) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_TASK_GETTID, 0, 0, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    *tid = (unsigned long long)r;
    return ERR_OK;
}

/* ================= future（异步模型 §1.5） ================= */
/* 未观察（既没 Await 也没 Cancel）的 future 数：退出时由 BoruiOneExitCheck 报错。 */
static unsigned long long bx_unobserved = 0;

struct boruixone_future {
    int used;
    int cancelled;
    unsigned long long task_id;
    unsigned long long timeout_ns;
    thread_t th;
    err_t err;
    task_exit_t result;
};

static struct boruixone_future futures[BX_POOL];

static struct boruixone_future *future_alloc(void)
{
    for (int i = 0; i < BX_POOL; i++)
        if (!futures[i].used) {
            futures[i].used = 1;
            futures[i].cancelled = 0;
            futures[i].err = ERR_OK;
            futures[i].result.pid = 0;
            futures[i].result.code = 0;
            futures[i].result.signal = 0;
            return &futures[i];
        }
    return 0;
}

static void bx_wait_worker(void *arg)
{
    struct boruixone_future *f = (struct boruixone_future *)arg;
    for (;;) {
        // timeout=0 的语义是「等到为止」：内核在目标暂无等待源时会回 EAGAIN（WouldBlock），
        // 这里用 1 秒切片循环重试，直到真结果（或用户给了有界 timeout 时如实返回）。
        unsigned long long tmo = f->timeout_ns ? f->timeout_ns : 1000000000ULL;
        long r = bx_sys(SYS_TASK_WAIT, f->task_id, tmo, 0, 0, 0, 0);
        err_t e = bx_err(r);
        if (e == ERR_WOULD_BLOCK && f->timeout_ns == 0) {
            continue;
        }
        f->err = e;
        if (e == ERR_OK) {
            f->result.pid = f->task_id;
            f->result.code = (unsigned long long)r;
            f->result.signal = 0;
        }
        return;
    }
}

err_t TaskWaitAsync(task_t t, unsigned long long timeout_ns, future_t *out)
{
    if (!t || !t->used || !out) return ERR_INVALID_PARAM;
    struct boruixone_future *f = future_alloc();
    if (!f) return ERR_OUT_OF_MEMORY;
    f->task_id = t->id;
    f->timeout_ns = timeout_ns;
    err_t e = ThreadSpawn(bx_wait_worker, f, &f->th);
    if (e != ERR_OK) {
        f->used = 0;
        return e;
    }
    t->used = 0;          /* 等待已在飞行：task 句柄就此消费 */
    bx_unobserved++;
    *out = f;
    return ERR_OK;
}

err_t Await(future_t f, task_exit_t *exit)
{
    if (!f || !f->used) return ERR_INVALID_PARAM;
    unsigned long long code = 0;
    err_t e = ThreadJoin(f->th, &code);
    bx_unobserved--;
    err_t r = e;
    if (e == ERR_OK) {
        if (f->cancelled) {
            r = ERR_INTERRUPTED;
        } else {
            r = f->err;
            if (r == ERR_OK && exit) *exit = f->result;
        }
    }
    f->used = 0;
    return r;
}

err_t AwaitAll(future_t *futs, size_t n, task_exit_t *exits)
{
    err_t first = ERR_OK;
    for (size_t i = 0; i < n; i++) {
        task_exit_t ex;
        ex.pid = 0; ex.code = 0; ex.signal = 0;
        err_t e = Await(futs[i], &ex);
        if (exits) exits[i] = ex;
        if (e != ERR_OK && first == ERR_OK) first = e;
    }
    return first;
}

err_t FutureCancel(future_t f)
{
    if (!f || !f->used) return ERR_INVALID_PARAM;
    f->cancelled = 1;
    return ERR_OK;
}

unsigned long long BoruiOneUnobserved(void) { return bx_unobserved; }

int BoruiOneExitCheck(int rc)
{
    if (bx_unobserved == 0) return rc;
    stream_t err;
    if (StreamStderr(&err) == ERR_OK) {
        Print(err, "boruixone: ");
        PrintNum(err, bx_unobserved);
        Print(err, " future(s) never awaited/cancelled\n");
        StreamClose(err);
    }
    return 70;
}

/* ================= stream ================= */
err_t StreamOpen(const char *path, unsigned int flags, stream_t *out)
{
    if (!path || !out) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_STREAM_CREATE, (unsigned long)path, (unsigned long)flags,
                    PERM_READ_WRITE, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    struct boruixone_stream *s = stream_alloc((unsigned long long)r);
    if (!s) return ERR_OUT_OF_MEMORY;
    *out = s;
    return ERR_OK;
}

err_t StreamRead(stream_t s, void *buf, size_t cap, size_t *got)
{
    if (!s || (!buf && cap)) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_STREAM_READ, s->id, (unsigned long)buf, (unsigned long)cap,
                    STREAM_OFFSET_CURRENT, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (got) *got = (size_t)r;
    return ERR_OK;
}

err_t StreamWrite(stream_t s, const void *buf, size_t len, size_t *put)
{
    if (!s || (!buf && len)) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_STREAM_WRITE, s->id, (unsigned long)buf, (unsigned long)len,
                    STREAM_OFFSET_CURRENT, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (put) *put = (size_t)r;
    return ERR_OK;
}

err_t StreamSeek(stream_t s, long long off, unsigned int whence, unsigned long long *pos)
{
    if (!s) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_STREAM_SEEK, s->id, (unsigned long)off, (unsigned long)whence, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (pos) *pos = (unsigned long long)r;
    return ERR_OK;
}

err_t StreamStat(stream_t s, unsigned long long *size, unsigned int *kind)
{
    if (!s) return ERR_INVALID_PARAM;
    unsigned char buf[88];
    long r = bx_sys(SYS_STREAM_FSTAT, s->id, (unsigned long)buf, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (r < 88) return ERR_OUT_OF_RANGE;
    if (size) *size = *(unsigned long long *)(buf + 8);
    if (kind) *kind = *(unsigned int *)buf;
    return ERR_OK;
}

err_t StreamClose(stream_t s)
{
    if (!s) return ERR_INVALID_PARAM;
    long r = 0;
    if (!s->borrowed) r = bx_sys(SYS_STREAM_CLOSE, s->id, 0, 0, 0, 0, 0);
    s->used = 0;
    return bx_err(r);
}

err_t StreamPipe(stream_t *rd, stream_t *wr)
{
    if (!rd || !wr) return ERR_INVALID_PARAM;
    static const char empty[1] = { 0 };
    long r = bx_sys(SYS_STREAM_CREATE, (unsigned long)empty, PIPE_ONLY_FLAGS, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    unsigned long long packed = (unsigned long long)r;
    unsigned int rfd = (unsigned int)(packed & 0xFFFFFFFFULL);
    unsigned int wfd = (unsigned int)(packed >> 32);
    struct boruixone_stream *a = stream_alloc(rfd);
    struct boruixone_stream *b = stream_alloc(wfd);
    if (!a || !b) { if (a) a->used = 0; if (b) b->used = 0; return ERR_OUT_OF_MEMORY; }
    *rd = a;
    *wr = b;
    return ERR_OK;
}

err_t StreamTruncate(stream_t s, unsigned long long len)
{
    if (!s) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_STREAM_FTRUNCATE, s->id, len, 0, 0, 0, 0));
}

err_t StreamSync(stream_t s)
{
    if (!s) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_STREAM_FSYNC, s->id, 0, 0, 0, 0, 0));
}

err_t StreamFlags(stream_t s, unsigned long long *flags)
{
    if (!s) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_STREAM_FLAGS, s->id, 0, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (flags) *flags = (unsigned long long)r;
    return ERR_OK;
}

err_t StreamSetFlags(stream_t s, unsigned long long flags)
{
    if (!s) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_STREAM_FLAGS, s->id, 1, flags, 0, 0, 0));
}

err_t StreamMode(stream_t s, unsigned int bits)
{
    if (!s) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_STREAM_FCHMOD, s->id, (unsigned long)bits, 0, 0, 0, 0));
}

err_t StreamOwner(stream_t s, unsigned int uid, unsigned int gid)
{
    if (!s) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_STREAM_FCHOWN, s->id, (unsigned long)uid, (unsigned long)gid, 0, 0, 0));
}

err_t StreamDupTo(stream_t s, unsigned long long new_fd, stream_t *out)
{
    if (!s || !out) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_STREAM_DUP, s->id, new_fd, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    struct boruixone_stream *n = stream_alloc((unsigned long long)r);
    if (!n) return ERR_OUT_OF_MEMORY;
    *out = n;
    return ERR_OK;
}

static err_t StreamFromId(unsigned long long id, stream_t *out)
{
    if (!out) return ERR_INVALID_PARAM;
    struct boruixone_stream *s = stream_alloc(id);
    if (!s) return ERR_OUT_OF_MEMORY;
    s->borrowed = 1;   /* 标准流是借来的：StreamClose 只还描述符，不关 fd */
    *out = s;
    return ERR_OK;
}

err_t StreamStdin(stream_t *out) { return StreamFromId(0, out); }
err_t StreamStdout(stream_t *out) { return StreamFromId(1, out); }
err_t StreamStderr(stream_t *out) { return StreamFromId(2, out); }

static err_t write_all(stream_t s, const char *p, size_t len)
{
    size_t off = 0;
    while (off < len) {
        size_t put = 0;
        err_t e = StreamWrite(s, p + off, len - off, &put);
        if (e != ERR_OK) return e;
        if (put == 0) return ERR_NO_SPACE;
        off += put;
    }
    return ERR_OK;
}

err_t Print(stream_t s, const char *text)
{
    if (!s || !text) return ERR_INVALID_PARAM;
    return write_all(s, text, bx_strlen(text));
}

err_t PrintNum(stream_t s, unsigned long long v)
{
    char buf[20];
    size_t i = sizeof buf;
    unsigned long long n = v;
    for (;;) {
        buf[--i] = (char)('0' + (n % 10));
        n /= 10;
        if (n == 0) break;
    }
    return write_all(s, buf + i, sizeof buf - i);
}


/* ================= fs ================= */
static char *skip_ws(char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* 就地解码 JSON 字符串：把转义后的内容写回原处并在末尾补 NUL。返回关闭引号之后。 */
static char *parse_str(char *p, unsigned long *len, char **out)
{
    if (*p != '"') return 0;
    p++;
    char *dst = p;
    unsigned long n = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        *dst++ = *p++;
        n++;
    }
    if (*p != '"') return 0;
    *dst = 0;
    p++;
    *out = dst - n;
    *len = n;
    return p;
}

static char *parse_num(char *p, unsigned long long *out)
{
    unsigned long long v = 0;
    while (*p >= '0' && *p <= '9') { v = v * 10 + (unsigned long long)(*p - '0'); p++; }
    *out = v;
    return p;
}

static unsigned char kind_from_str(const char *s)
{
    if (str_eq(s, "file")) return FS_KIND_FILE;
    if (str_eq(s, "dir")) return FS_KIND_DIR;
    if (str_eq(s, "chardev")) return FS_KIND_CHARDEV;
    if (str_eq(s, "blkdev")) return FS_KIND_BLKDEV;
    if (str_eq(s, "link")) return FS_KIND_SYMLINK;
    if (str_eq(s, "fifo")) return FS_KIND_FIFO;
    if (str_eq(s, "sock")) return FS_KIND_SOCKET;
    return FS_KIND_UNKNOWN;
}

/* 解析 [{"name":"..","type":"..","size":N,"ino":N}, ...]（已就地解码）。 */
static size_t parse_list(char *t, struct bx_ent *ents, size_t cap)
{
    size_t cnt = 0;
    char *p = t;
    while (*p && *p != '[') p++;
    if (*p != '[') return 0;
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p != '{') break;
        p++;
        struct bx_ent e;
        e.name_off = 0; e.name_len = 0; e.size = 0; e.ino = 0; e.kind = 0;
        while (*p) {
            p = skip_ws(p);
            if (*p == '}') { p++; break; }
            if (*p == ',') { p++; continue; }
            char *key = 0;
            unsigned long klen = 0;
            p = parse_str(p, &klen, &key);
            if (!p) return cnt;
            p = skip_ws(p);
            if (*p == ':') p++;
            p = skip_ws(p);
            if (str_eq(key, "name")) {
                unsigned long nl = 0;
                char *ns = 0;
                p = parse_str(p, &nl, &ns);
                if (!p) return cnt;
                e.name_off = (unsigned long)(ns - t);
                e.name_len = nl;
            } else if (str_eq(key, "type")) {
                unsigned long tl = 0;
                char *ts = 0;
                p = parse_str(p, &tl, &ts);
                if (!p) return cnt;
                e.kind = kind_from_str(ts);
            } else if (str_eq(key, "size")) {
                p = parse_num(p, &e.size);
            } else if (str_eq(key, "ino")) {
                p = parse_num(p, &e.ino);
            } else {
                if (*p == '"') { unsigned long l = 0; char *s = 0; p = parse_str(p, &l, &s); }
                else { unsigned long long v = 0; p = parse_num(p, &v); }
                if (!p) return cnt;
            }
        }
        if (cnt < cap && e.name_len) ents[cnt++] = e;
    }
    return cnt;
}

err_t FsList(const char *path, fs_list_t *out)
{
    if (!path || !out) return ERR_INVALID_PARAM;
    unsigned long long cap = 4096;
    unsigned long long prev = ~0ULL;
    void *buf = 0;
    unsigned long long bufcap = 0;
    long n = 0;
    for (int guard = 0; guard < 16; guard++) {
        void *m = 0;
        err_t e = MemoryMap(cap, &m);
        if (e != ERR_OK) { if (buf) MemoryUnmap(buf, bufcap); return e; }
        long r = bx_sys(SYS_ENTRY_READ, (unsigned long)path, (unsigned long)m, cap,
                        ENTRY_READ_READDIR, 0, 0);
        e = bx_err(r);
        if (e != ERR_OK) { MemoryUnmap(m, cap); if (buf) MemoryUnmap(buf, bufcap); return e; }
        n = r;
        if (buf) MemoryUnmap(buf, bufcap);
        buf = m;
        bufcap = cap;
        if ((unsigned long long)n == prev || cap >= (1u << 20)) break;
        prev = (unsigned long long)n;
        cap *= 2;
    }
    if (!buf) return ERR_OUT_OF_MEMORY;
    if (n < 0 || (unsigned long long)n >= bufcap) {
        MemoryUnmap(buf, bufcap);
        return ERR_OUT_OF_RANGE;
    }
    ((char *)buf)[n] = 0;   /* 就地 NUL 终止，后面的扫描就有界了 */

    unsigned long long ents_len = ((unsigned long long)n / 8 + 8) * sizeof(struct bx_ent);
    ents_len = (ents_len + 4095ULL) & ~4095ULL;
    void *em = 0;
    err_t e = MemoryMap(ents_len, &em);
    if (e != ERR_OK) { MemoryUnmap(buf, bufcap); return e; }
    size_t cnt = parse_list((char *)buf, (struct bx_ent *)em,
                            (size_t)(ents_len / sizeof(struct bx_ent)));

    struct boruixone_fslist *l = list_alloc();
    if (!l) { MemoryUnmap(em, ents_len); MemoryUnmap(buf, bufcap); return ERR_OUT_OF_MEMORY; }
    l->text = (char *)buf;
    l->text_len = bufcap;
    l->ents = (struct bx_ent *)em;
    l->ents_len = ents_len;
    l->count = cnt;
    *out = l;
    return ERR_OK;
}

size_t FsCount(fs_list_t list) { return list ? list->count : 0; }

const char *FsName(fs_list_t list, size_t i)
{
    if (!list || i >= list->count) return 0;
    return list->text + list->ents[i].name_off;
}

unsigned long long FsSize(fs_list_t list, size_t i)
{
    if (!list || i >= list->count) return 0;
    return list->ents[i].size;
}

unsigned int FsKind(fs_list_t list, size_t i)
{
    if (!list || i >= list->count) return 0;
    return (unsigned int)list->ents[i].kind;
}

void FsListFree(fs_list_t list)
{
    if (!list) return;
    if (list->text) MemoryUnmap(list->text, list->text_len);
    if (list->ents) MemoryUnmap(list->ents, list->ents_len);
    list->text = 0;
    list->ents = 0;
    list->count = 0;
    list->used = 0;
}

err_t FsStat(const char *path, unsigned long long *size, unsigned int *kind)
{
    if (!path) return ERR_INVALID_PARAM;
    unsigned char buf[88];
    long r = bx_sys(SYS_ENTRY_READ, (unsigned long)path, (unsigned long)buf, 88,
                    ENTRY_READ_STAT, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (r < 88) return ERR_OUT_OF_RANGE;
    if (size) *size = *(unsigned long long *)(buf + 8);
    if (kind) *kind = *(unsigned int *)buf;
    return ERR_OK;
}

err_t FsCreate(const char *path)
{
    if (!path) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_CREATE, (unsigned long)path, ENTRY_KIND_DIRECTORY,
                         PERM_READ_WRITE, 0, 0, 0));
}

err_t FsRemove(const char *path)
{
    if (!path) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_DELETE, (unsigned long)path, 0, 0, 0, 0, 0));
}

err_t FsRename(const char *old_path, const char *new_path)
{
    if (!old_path || !new_path) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_UPDATE, (unsigned long)old_path, (unsigned long)new_path,
                         0, ENTRY_UPDATE_RENAME, 0, 0));
}

err_t FsMode(const char *path, unsigned int bits)
{
    if (!path) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_UPDATE, (unsigned long)path, (unsigned long)bits, 0,
                         ENTRY_UPDATE_CHMOD, 0, 0));
}

err_t FsOwner(const char *path, unsigned int uid, unsigned int gid)
{
    if (!path) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_UPDATE, (unsigned long)path, (unsigned long)uid,
                         (unsigned long)gid, ENTRY_UPDATE_CHOWN, 0, 0));
}

err_t FsLink(const char *target, const char *at)
{
    if (!target || !at) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_LINK, (unsigned long)target, (unsigned long)at, 0, 0, 0, 0));
}

err_t FsSymlink(const char *target, const char *at)
{
    if (!target || !at) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_SYMLINK, (unsigned long)target, (unsigned long)at, 0, 0, 0, 0));
}

err_t FsReadlink(const char *path, char *buf, size_t cap)
{
    if (!path || !buf || cap == 0) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_ENTRY_READLINK, (unsigned long)path, (unsigned long)buf,
                    (unsigned long)cap, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if ((unsigned long long)r >= cap) return ERR_OUT_OF_RANGE;
    buf[r] = 0;
    return ERR_OK;
}

err_t FsCwd(char *buf, size_t cap)
{
    if (!buf || cap == 0) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_ENTRY_GETCWD, (unsigned long)buf, (unsigned long)cap, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if ((unsigned long long)r >= cap) return ERR_OUT_OF_RANGE;
    buf[r] = 0;
    return ERR_OK;
}

err_t FsChdir(const char *path)
{
    if (!path) return ERR_INVALID_PARAM;
    return bx_err(bx_sys(SYS_ENTRY_CHDIR, (unsigned long)path, 0, 0, 0, 0, 0));
}

/* ================= sync ================= */
err_t SyncCreate(unsigned long long initial, sync_t *out)
{
    if (!out) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_SYNC_CREATE, initial, 0, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    struct boruixone_sync *s = sync_alloc((unsigned long long)r);
    if (!s) return ERR_OUT_OF_MEMORY;
    *out = s;
    return ERR_OK;
}

err_t SyncWait(sync_t s, unsigned long long expected, unsigned long long timeout_ns,
               unsigned long long *now)
{
    if (!s) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_SYNC_WAIT, s->id, expected, timeout_ns, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (now) *now = (unsigned long long)r;
    return ERR_OK;
}

err_t SyncWake(sync_t s, unsigned long long value, unsigned long long count,
               unsigned long long *woke)
{
    if (!s) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_SYNC_WAKE, s->id, value, count, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (woke) *woke = (unsigned long long)r;
    return ERR_OK;
}

err_t SyncDestroy(sync_t s)
{
    if (!s) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_SYNC_DELETE, s->id, 0, 0, 0, 0, 0);
    s->used = 0;
    return bx_err(r);
}

/* ================= memory ================= */
err_t MemoryMap(unsigned long long size, void **out)
{
    return MemoryMapProt(size, PROT_READ | PROT_WRITE, out);
}

err_t MemoryMapProt(unsigned long long size, unsigned int prot, void **out)
{
    if (!out) return ERR_INVALID_PARAM;
    long r = bx_sys(SYS_MEMORY_MAP, size, 0, 0, (unsigned long)prot, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    *out = (void *)r;
    return ERR_OK;
}

err_t MemoryUnmap(void *addr, unsigned long long size)
{
    return bx_err(bx_sys(SYS_MEMORY_UNMAP, (unsigned long)addr, size, 0, 0, 0, 0));
}

err_t MemoryProtect(void *addr, unsigned long long size, unsigned int prot)
{
    return bx_err(bx_sys(SYS_MEMORY_PROTECT, (unsigned long)addr, size, (unsigned long)prot, 0, 0, 0));
}

err_t MemoryQuery(void *addr, unsigned long long *info)
{
    if (!info) return ERR_INVALID_PARAM;
    unsigned long long v = 0;
    long r = bx_sys(SYS_MEMORY_QUERY, (unsigned long)addr, (unsigned long)&v, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    *info = v;
    return ERR_OK;
}

err_t MemoryGrow(unsigned long long new_break, unsigned long long *now)
{
    long r = bx_sys(SYS_MEMORY_GROW, new_break, 0, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (now) *now = (unsigned long long)r;
    return ERR_OK;
}

/* ================= identity ================= */
err_t IdentityGet(unsigned int *uid, unsigned int *gid, unsigned int *caps)
{
    struct { unsigned int uid, gid, caps; } info;
    long r = bx_sys(SYS_TASK_IDENTITY_QUERY, (unsigned long)&info, 0, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (uid) *uid = info.uid;
    if (gid) *gid = info.gid;
    if (caps) *caps = info.caps;
    return ERR_OK;
}

err_t IdentitySet(unsigned int uid, unsigned int gid, unsigned int caps)
{
    return bx_err(bx_sys(SYS_TASK_IDENTITY_SET, (unsigned long)uid, (unsigned long)gid,
                         0, (unsigned long)caps, 0, 0));
}

err_t IdentityGroups(unsigned int *buf, size_t cap, size_t *count)
{
    long r = bx_sys(SYS_TASK_GROUPS_GET, (unsigned long)buf, (unsigned long)cap, 0, 0, 0, 0);
    err_t e = bx_err(r);
    if (e != ERR_OK) return e;
    if (count) *count = (size_t)r;
    return ERR_OK;
}

err_t IdentitySetGroups(const unsigned int *gids, size_t count)
{
    unsigned int info[10];   /* GroupsInfo: count@0 reserved@4 gids[8] = 40 字节 */
    long r = bx_sys(SYS_TASK_GROUPS_SET, (unsigned long)gids, (unsigned long)count,
                    0, 0, (unsigned long)info, 0);
    return bx_err(r);
}

/* ================= power ================= */
err_t PowerOff(void)
{
    return bx_err(bx_sys(SYS_POWER_OFF, 0, 0, 0, 0, 0, 0));
}

err_t PowerReboot(void)
{
    return bx_err(bx_sys(SYS_POWER_REBOOT, 0, 0, 0, 0, 0, 0));
}
