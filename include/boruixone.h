/* boruixone.h —— BORUIX 原生 API（C 侧）。
 *
 * 设计见 docs 仓 docs/DESIGN/DESIGN-native-api.md。
 * 命名：无前缀、零下划线——对象动词连写（TaskStart / StreamRead）。
 * 句柄：不透明指针（NULL = 无效）；错误：err_t（数值 = errno，与 libsys::Error 一致）。
 */
#ifndef BORUIXONE_H
#define BORUIXONE_H

#include <stddef.h>

typedef struct boruixone_task   *task_t;
typedef struct boruixone_stream *stream_t;
typedef struct boruixone_sync   *sync_t;
typedef struct boruixone_thread *thread_t;
typedef struct boruixone_fslist *fs_list_t;
typedef struct boruixone_future *future_t;

/* 错误码：数值 = errno（与 libsys::Error 逐词对应）。 */
typedef enum err {
    ERR_OK = 0,
    ERR_NOT_PERMITTED = 1,      /* EPERM */
    ERR_NOT_FOUND = 2,          /* ENOENT */
    ERR_INTERRUPTED = 4,        /* EINTR */
    ERR_IO = 5,                 /* EIO */
    ERR_ARG_LIST_TOO_LONG = 7,  /* E2BIG */
    ERR_EXEC_FORMAT = 8,        /* ENOEXEC */
    ERR_BAD_FD = 9,             /* EBADF */
    ERR_NO_CHILD = 10,          /* ECHILD */
    ERR_WOULD_BLOCK = 11,       /* EAGAIN */
    ERR_OUT_OF_MEMORY = 12,     /* ENOMEM */
    ERR_PERMISSION_DENIED = 13, /* EACCES */
    ERR_BAD_ADDRESS = 14,       /* EFAULT */
    ERR_BUSY = 16,              /* EBUSY */
    ERR_ALREADY_EXISTS = 17,    /* EEXIST */
    ERR_NOT_DIRECTORY = 20,     /* ENOTDIR */
    ERR_IS_DIRECTORY = 21,      /* EISDIR */
    ERR_INVALID_PARAM = 22,     /* EINVAL */
    ERR_NO_SPACE = 28,          /* ENOSPC */
    ERR_ILLEGAL_SEEK = 29,      /* ESPIPE */
    ERR_READ_ONLY = 30,         /* EROFS */
    ERR_OUT_OF_RANGE = 34,      /* ERANGE */
    ERR_NAME_TOO_LONG = 36,     /* ENAMETOOLONG */
    ERR_NOT_EMPTY = 39,         /* ENOTEMPTY */
    ERR_TOO_MANY_SYMLINKS = 40, /* ELOOP */
    ERR_NOT_SUPPORTED = 95,     /* ENOTSUP */
    ERR_CORRUPT = 117,          /* EUCLEAN */
    ERR_UNKNOWN = 4095          /* libsys::Error::Unknown(i32)：实际值原样透传 */
} err_t;

const char *ErrorStr(err_t e);

/* ---- 打开标志（与内核 OpenFlags 位布局一致）---- */
#define OPEN_READ     (1u << 0)
#define OPEN_WRITE    (1u << 1)
#define OPEN_CREATE   (1u << 2)
#define OPEN_TRUNCATE (1u << 3)
#define OPEN_APPEND   (1u << 4)
#define OPEN_DIR      (1u << 5)
#define OPEN_PIPE     (1u << 6)
#define OPEN_CLOEXEC  (1u << 7)
#define OPEN_EXCL     (1u << 8)

/* ---- 内存保护位 ---- */
#define PROT_READ  (1u << 0)
#define PROT_WRITE (1u << 1)
#define PROT_EXEC  (1u << 2)

/* ---- 能力位（ADR-040 §2.3）---- */
#define CAP_SYSTEM (1u << 0)
#define CAP_DEVICE (1u << 1)
#define CAP_MEMORY (1u << 2)
#define CAP_KILL   (1u << 3)
#define CAP_OWNER  (1u << 4)

/* ---- 目录项类型（FsKind 返回值）---- */
#define FS_KIND_UNKNOWN  0
#define FS_KIND_FILE     1
#define FS_KIND_DIR      2
#define FS_KIND_CHARDEV  3
#define FS_KIND_BLKDEV   4
#define FS_KIND_SYMLINK  5
#define FS_KIND_FIFO     6
#define FS_KIND_SOCKET   7

/* 「继承父同号 fd」哨兵（与内核 SPAWN_INHERIT 同值） */
#define SPAWN_INHERIT (~0ULL)

/* ---- task ---- */
typedef struct task_spec {
    const char        *image;   /* 映像路径 */
    const char *const *args;    /* NULL 结尾，不含 argv[0] */
    const char *const *env;     /* "KEY=VALUE"，NULL 结尾；NULL = 不传（内核引导环境） */
    stream_t stdin, stdout, stderr;  /* NULL = 继承父；否则 = 子进程 fd 0/1/2 的来源（父进程的句柄） */
    const char *cwd;            /* NULL = 继承父 cwd；否则子进程的 cwd（相对路径按父 cwd 解析） */
} task_spec_t;

typedef struct task_exit {
    unsigned long long pid;
    unsigned long long code;
    unsigned int       signal;  /* 0 = 正常退出（内核缺口未补前恒 0） */
} task_exit_t;

err_t TaskStart(const task_spec_t *spec, task_t *out);
err_t TaskWait(task_t t, unsigned long long timeout_ns, task_exit_t *exit);
void  TaskExit(int code);
err_t TaskSignal(task_t t, unsigned int sig);
err_t TaskCurrent(unsigned long long *pid);
err_t TaskReplace(const task_spec_t *spec);

/* ---- thread ---- */
err_t ThreadSpawn(void (*entry)(void *), void *arg, thread_t *out);
err_t ThreadJoin(thread_t th, unsigned long long *code);
err_t ThreadCurrent(unsigned long long *tid);

/* ---- stream ---- */
err_t StreamOpen(const char *path, unsigned int flags, stream_t *out);
err_t StreamRead(stream_t s, void *buf, size_t cap, size_t *got);
err_t StreamWrite(stream_t s, const void *buf, size_t len, size_t *put);
err_t StreamSeek(stream_t s, long long off, unsigned int whence, unsigned long long *pos);
err_t StreamStat(stream_t s, unsigned long long *size, unsigned int *kind);
err_t StreamClose(stream_t s);
err_t StreamPipe(stream_t *rd, stream_t *wr);
err_t StreamTruncate(stream_t s, unsigned long long len);
err_t StreamSync(stream_t s);
err_t StreamFlags(stream_t s, unsigned long long *flags);
err_t StreamSetFlags(stream_t s, unsigned long long flags);
err_t StreamMode(stream_t s, unsigned int bits);
err_t StreamOwner(stream_t s, unsigned int uid, unsigned int gid);
err_t StreamDupTo(stream_t s, unsigned long long new_fd, stream_t *out);
err_t StreamStdin(stream_t *out);
err_t StreamStdout(stream_t *out);
err_t StreamStderr(stream_t *out);

/* 顶层文本辅助（不是 stream 的方法） */
err_t Print(stream_t s, const char *text);
err_t PrintNum(stream_t s, unsigned long long v);

/* ---- future（异步模型）---- */
err_t TaskWaitAsync(task_t t, unsigned long long timeout_ns, future_t *out);
err_t Await(future_t f, task_exit_t *exit);
err_t AwaitAll(future_t *futs, size_t n, task_exit_t *exits);
err_t FutureCancel(future_t f);
unsigned long long BoruiOneUnobserved(void);
int BoruiOneExitCheck(int rc);

/* 入口包装：跑用户 main，退出前检查未观察的 future（有则 stderr 报数 + 退出码 70）。 */
#define BORUIXONE_MAIN(user_main) \
    int main(int argc, char **argv) \
    { \
        int rc = user_main(argc, argv); \
        return BoruiOneExitCheck(rc); \
    }

/* ---- fs ---- */
err_t FsList(const char *path, fs_list_t *out);
size_t FsCount(fs_list_t list);
const char *FsName(fs_list_t list, size_t i);
unsigned long long FsSize(fs_list_t list, size_t i);
unsigned int FsKind(fs_list_t list, size_t i);
void  FsListFree(fs_list_t list);
err_t FsStat(const char *path, unsigned long long *size, unsigned int *kind);
err_t FsCreate(const char *path);
err_t FsRemove(const char *path);
err_t FsRename(const char *old_path, const char *new_path);
err_t FsMode(const char *path, unsigned int bits);
err_t FsOwner(const char *path, unsigned int uid, unsigned int gid);
err_t FsLink(const char *target, const char *at);
err_t FsSymlink(const char *target, const char *at);
err_t FsReadlink(const char *path, char *buf, size_t cap);
err_t FsCwd(char *buf, size_t cap);
err_t FsChdir(const char *path);

/* ---- sync ---- */
err_t SyncCreate(unsigned long long initial, sync_t *out);
err_t SyncWait(sync_t s, unsigned long long expected, unsigned long long timeout_ns, unsigned long long *now);
err_t SyncWake(sync_t s, unsigned long long value, unsigned long long count, unsigned long long *woke);
err_t SyncDestroy(sync_t s);

/* ---- memory ---- */
err_t MemoryMap(unsigned long long size, void **out);
err_t MemoryMapProt(unsigned long long size, unsigned int prot, void **out);
err_t MemoryUnmap(void *addr, unsigned long long size);
err_t MemoryProtect(void *addr, unsigned long long size, unsigned int prot);
err_t MemoryQuery(void *addr, unsigned long long *info);
err_t MemoryGrow(unsigned long long new_break, unsigned long long *now);

/* ---- identity ---- */
err_t IdentityGet(unsigned int *uid, unsigned int *gid, unsigned int *caps);
err_t IdentitySet(unsigned int uid, unsigned int gid, unsigned int caps);
err_t IdentityGroups(unsigned int *buf, size_t cap, size_t *count);
err_t IdentitySetGroups(const unsigned int *gids, size_t count);

/* ---- power ---- */
err_t PowerOff(void);
err_t PowerReboot(void);

#endif /* BORUIXONE_H */
