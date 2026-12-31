/* boruixone 机内自测（C 侧）：只用 <boruixone.h>。
 *
 * 每个检查打一行 PASS/FAIL，末尾汇总 BORUIXONE-C-SELFTEST pass=N fail=M。
 * 带 child 参数时是子进程模式：打一行并退出 7。
 */
#include <boruixone.h>

static int pass = 0;
static int fail = 0;
static volatile unsigned long long slot = 0;

static void check(const char *name, int ok)
{
    stream_t o;
    StreamStdout(&o);
    Print(o, ok ? "  PASS " : "  FAIL ");
    Print(o, name);
    Print(o, "\n");
    StreamClose(o);
    if (ok) pass++; else fail++;
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int streq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static void worker(void *arg)
{
    slot = (unsigned long long)(unsigned long)arg;
}

#define SELF "/volumes/BORUIX_DATA/3p/boruixone-c-selftest.elf"

extern char *getenv(const char *name);
static const char *const env_one[] = { "BORUIXONE_TEST=1", 0 };

static int c_main(int argc, char **argv)
{
    stream_t o;
    unsigned long long v = 0;
    size_t n = 0;
    err_t e;

    if (argc > 1 && streq(argv[1], "child")) {
        if (argc > 2 && streq(argv[2], "envcheck")) {
            const char *v = getenv("BORUIXONE_TEST");
            return (v && streq(v, "1")) ? 31 : 32;
        }
        if (argc > 2 && streq(argv[2], "envinherit")) {
            const char *args[] = { "child", "envcheck", 0 };
            task_spec_t spec;
            task_t gt = 0;
            task_exit_t gex;
            spec.image = SELF; spec.args = args; spec.env = 0;
            spec.stdin = 0; spec.stdout = 0; spec.stderr = 0; spec.cwd = 0;
            if (TaskStart(&spec, &gt) != ERR_OK) return 36;
            if (TaskWait(gt, 0, &gex) != ERR_OK) return 35;
            return gex.code == 31 ? 33 : 34;
        }
        StreamStdout(&o);
        if (argc > 2 && streq(argv[2], "a b")) {
            Print(o, "C-SELFTEST-CHILD space-ok\n");
            StreamClose(o);
            return 9;
        }
        if (argc > 2 && streq(argv[2], "cwd")) {
            char cwdbuf[256];
            int ok = FsCwd(cwdbuf, sizeof cwdbuf) == ERR_OK && streq(cwdbuf, "/volumes/BORUIX_DATA");
            Print(o, ok ? "C-SELFTEST-CHILD cwd-ok\n" : "C-SELFTEST-CHILD cwd-BAD\n");
            StreamClose(o);
            return ok ? 11 : 12;
        }
        Print(o, "C-SELFTEST-CHILD ran\n");
        StreamClose(o);
        return 7;
    }

    StreamStdout(&o);
    Print(o, "boruixone C selftest\n");
    check("stream.stdout + print", Print(o, "  (stdout ok)\n") == ERR_OK);

    /* fs */
    {
        fs_list_t list = 0;
        e = FsList("/", &list);
        check("fs.list / ok", e == ERR_OK);
        check("fs.list / non-empty", e == ERR_OK && FsCount(list) > 0);
        if (e == ERR_OK) {
            const char *nm = FsName(list, 0);
            check("fs.list first name non-empty", nm && nm[0] != 0);
            FsListFree(list);
        }
        e = FsList("/no/such/dir", &list);
        check("fs.list missing -> ERR_NOT_FOUND", e == ERR_NOT_FOUND);
    }
    check("fs.stat /", FsStat("/", &v, 0) == ERR_OK);

    /* sync */
    {
        sync_t s = 0;
        e = SyncCreate(0, &s);
        check("sync.create", e == ERR_OK);
        if (e == ERR_OK) {
            check("sync.wake", SyncWake(s, 1, 1, &v) == ERR_OK);
            check("sync.wait sees new value", SyncWait(s, 0, 0, &v) == ERR_OK && v == 1);
            check("sync.destroy", SyncDestroy(s) == ERR_OK);
        }
    }

    /* memory */
    {
        void *p = 0;
        e = MemoryMap(4096, &p);
        check("memory.map", e == ERR_OK && p != 0);
        if (e == ERR_OK) {
            unsigned char *b = (unsigned char *)p;
            b[0] = 0xAB;
            b[4095] = 0xCD;
            check("memory map rw", b[0] == 0xAB && b[4095] == 0xCD);
            check("memory.unmap", MemoryUnmap(p, 4096) == ERR_OK);
        }
    }

    /* thread */
    {
        thread_t th = 0;
        e = ThreadSpawn(worker, (void *)42, &th);
        check("thread.spawn", e == ERR_OK);
        if (e == ERR_OK) {
            check("thread.join code 0", ThreadJoin(th, &v) == ERR_OK && v == 0);
            check("thread ran (slot == 42)", slot == 42);
        }
    }

    /* task */
    {
        const char *args[] = { "child", 0 };
        task_spec_t spec;
        task_t t = 0;
        task_exit_t ex;
        spec.image = SELF;
        spec.args = args;
        spec.env = 0;
        spec.stdin = 0;
        spec.stdout = 0;
        spec.stderr = 0;
        spec.cwd = 0;
        e = TaskStart(&spec, &t);
        check("task.start", e == ERR_OK);
        if (e == ERR_OK) {
            e = TaskWait(t, 0, &ex);
            check("task.wait code == 7", e == ERR_OK && ex.code == 7);
            check("task.wait signal == 0", e == ERR_OK && ex.signal == 0);
        }
    }
    /* 新 ABI：带空格的参数（argv 精确数组） */
    {
        const char *args[] = { "child", "a b", 0 };
        task_spec_t spec;
        task_t t = 0;
        task_exit_t ex;
        spec.image = SELF; spec.args = args; spec.env = 0;
        spec.stdin = 0; spec.stdout = 0; spec.stderr = 0; spec.cwd = 0;
        e = TaskStart(&spec, &t);
        if (e == ERR_OK) {
            e = TaskWait(t, 0, &ex);
            check("task.start space arg -> child saw it (code 9)", e == ERR_OK && ex.code == 9);
        } else {
            check("task.start space arg -> child saw it (code 9)", 0);
        }
    }

    /* 新 ABI：子进程 stdout 接管道 */
    {
        stream_t rd = 0, wr = 0;
        if (StreamPipe(&rd, &wr) == ERR_OK) {
            const char *args[] = { "child", 0 };
            task_spec_t spec;
            task_t t = 0;
            task_exit_t ex;
            spec.image = SELF; spec.args = args; spec.env = 0;
            spec.stdin = 0; spec.stdout = wr; spec.stderr = 0; spec.cwd = 0;
            e = TaskStart(&spec, &t);
            StreamClose(wr);   /* 父放掉写端 → 读端等得到 EOF */
            if (e == ERR_OK) {
                char buf[256];
                size_t got = 0, n2 = 0;
                while (StreamRead(rd, buf + got, sizeof buf - got, &n2) == ERR_OK && n2 > 0) {
                    got += n2;
                    if (got >= sizeof buf) break;
                }
                buf[got < sizeof buf ? got : sizeof buf - 1] = 0;
                check("task.start stdout->pipe", streq_n(buf, "C-SELFTEST-CHILD ran", 20));
                TaskWait(t, 0, &ex);
            } else {
                check("task.start stdout->pipe", 0);
            }
            StreamClose(rd);
        } else {
            check("task.start stdout->pipe", 0);
        }
    }

    /* 新 ABI：子进程 cwd */
    {
        const char *args[] = { "child", "cwd", 0 };
        task_spec_t spec;
        task_t t = 0;
        task_exit_t ex;
        spec.image = SELF; spec.args = args; spec.env = 0;
        spec.stdin = 0; spec.stdout = 0; spec.stderr = 0;
        spec.cwd = "/volumes/BORUIX_DATA";
        e = TaskStart(&spec, &t);
        if (e == ERR_OK) {
            e = TaskWait(t, 0, &ex);
            check("task.start cwd -> child saw it (code 11)", e == ERR_OK && ex.code == 11);
        } else {
            check("task.start cwd -> child saw it (code 11)", 0);
        }
    }

    /* 异步模型：TaskWaitAsync / Await / Cancel / AwaitAll */
    {
        const char *args[] = { "child", 0 };
        task_spec_t spec;
        task_t t = 0;
        future_t f = 0;
        task_exit_t ex;
        spec.image = SELF; spec.args = args; spec.env = 0;
        spec.stdin = 0; spec.stdout = 0; spec.stderr = 0; spec.cwd = 0;
        if (TaskStart(&spec, &t) == ERR_OK && TaskWaitAsync(t, 0, &f) == ERR_OK) {
            err_t e3 = Await(f, &ex);
            stream_t oo;
            StreamStdout(&oo);
            Print(oo, "    await err="); PrintNum(oo, (unsigned long long)e3);
            Print(oo, " code="); PrintNum(oo, ex.code);
            Print(oo, "\n");
            StreamClose(oo);
            check("future await -> child code 7", e3 == ERR_OK && ex.code == 7);
        } else {
            check("future await -> child code 7", 0);
        }
    }
    {
        const char *args[] = { "child", 0 };
        task_spec_t spec;
        task_t t = 0;
        future_t f = 0;
        task_exit_t ex;
        spec.image = SELF; spec.args = args; spec.env = 0;
        spec.stdin = 0; spec.stdout = 0; spec.stderr = 0; spec.cwd = 0;
        if (TaskStart(&spec, &t) == ERR_OK && TaskWaitAsync(t, 0, &f) == ERR_OK) {
            FutureCancel(f);
            check("future cancel -> ERR_INTERRUPTED", Await(f, &ex) == ERR_INTERRUPTED);
        } else {
            check("future cancel -> ERR_INTERRUPTED", 0);
        }
    }
    {
        const char *args[] = { "child", 0 };
        task_spec_t spec;
        task_t t1 = 0, t2 = 0;
        future_t fs[2];
        task_exit_t exs[2];
        spec.image = SELF; spec.args = args; spec.env = 0;
        spec.stdin = 0; spec.stdout = 0; spec.stderr = 0; spec.cwd = 0;
        int ok = TaskStart(&spec, &t1) == ERR_OK && TaskStart(&spec, &t2) == ERR_OK
                 && TaskWaitAsync(t1, 0, &fs[0]) == ERR_OK && TaskWaitAsync(t2, 0, &fs[1]) == ERR_OK;
        if (ok) {
            err_t e2 = AwaitAll(fs, 2, exs);
            check("future await_all -> both code 7", e2 == ERR_OK && exs[0].code == 7 && exs[1].code == 7);
        } else {
            check("future await_all -> both code 7", 0);
        }
    }

    /* env 继承 */
    {
        const char *args[] = { "child", "envcheck", 0 };
        task_spec_t spec;
        task_t t = 0;
        task_exit_t ex;
        spec.image = SELF; spec.args = args;
        spec.env = (const char *const *)env_one;
        spec.stdin = 0; spec.stdout = 0; spec.stderr = 0; spec.cwd = 0;
        if (TaskStart(&spec, &t) == ERR_OK && TaskWait(t, 0, &ex) == ERR_OK) {
            check("env 显式传递 -> code 31", ex.code == 31);
        } else {
            check("env 显式传递 -> code 31", 0);
        }
    }
    {
        const char *args[] = { "child", "envinherit", 0 };
        task_spec_t spec;
        task_t t = 0;
        task_exit_t ex;
        spec.image = SELF; spec.args = args;
        spec.env = (const char *const *)env_one;
        spec.stdin = 0; spec.stdout = 0; spec.stderr = 0; spec.cwd = 0;
        if (TaskStart(&spec, &t) == ERR_OK && TaskWait(t, 0, &ex) == ERR_OK) {
            check("env=NULL 继承父环境 -> grandchild 31 (33)", ex.code == 33);
        } else {
            check("env=NULL 继承父环境 -> grandchild 31 (33)", 0);
        }
    }

    /* identity */
    {
        unsigned int uid = 0, gid = 0, caps = 0;
        e = IdentityGet(&uid, &gid, &caps);
        StreamStdout(&o);
        Print(o, "    identity uid="); PrintNum(o, uid);
        Print(o, " gid="); PrintNum(o, gid);
        Print(o, " caps="); PrintNum(o, caps);
        Print(o, "\n");
        check("identity.get uid == 1 (init/System)", e == ERR_OK && uid == 1);
    }

    /* stream 文件 round trip */
    {
        stream_t f = 0;
        const char *path = "/volumes/BORUIX_DATA/3p/boruixone-c-selftest.tmp";
        e = StreamOpen(path, OPEN_READ | OPEN_WRITE | OPEN_CREATE | OPEN_TRUNCATE, &f);
        check("stream.open write", e == ERR_OK);
        if (e == ERR_OK) {
            check("stream.write", StreamWrite(f, "hello boruixone", 15, &n) == ERR_OK && n == 15);
            StreamClose(f);
            f = 0;
            e = StreamOpen(path, OPEN_READ, &f);
            check("stream.open read", e == ERR_OK);
            if (e == ERR_OK) {
                char buf[32];
                size_t got = 0;
                e = StreamRead(f, buf, sizeof buf, &got);
                check("stream.read roundtrip", e == ERR_OK && got == 15 && streq_n(buf, "hello boruixone", 15));
                StreamClose(f);
            }
            check("fs.remove tmp file", FsRemove(path) == ERR_OK);
        }
    }

    Print(o, "BORUIXONE-C-SELFTEST pass=");
    PrintNum(o, (unsigned long long)pass);
    Print(o, " fail=");
    PrintNum(o, (unsigned long long)fail);
    Print(o, "\n");
    StreamClose(o);
    return fail == 0 ? 0 : 1;
}

BORUIXONE_MAIN(c_main)
