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

int main(int argc, char **argv)
{
    stream_t o;
    unsigned long long v = 0;
    size_t n = 0;
    err_t e;

    if (argc > 1 && streq(argv[1], "child")) {
        StreamStdout(&o);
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
    {
        task_spec_t spec;
        task_t t = 0;
        spec.image = SELF;
        spec.args = 0;
        spec.env = 0;
        spec.stdin = 0;
        spec.stdout = o;      /* 缺口 2：非 NULL → 如实 ERR_NOT_SUPPORTED */
        spec.stderr = 0;
        spec.cwd = 0;
        check("task.start stdio -> ERR_NOT_SUPPORTED", TaskStart(&spec, &t) == ERR_NOT_SUPPORTED);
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

