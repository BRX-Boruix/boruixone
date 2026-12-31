/* cat.c —— 用 <boruixone.h> 写的 cat（不碰 libc）。
 *
 * 用法：cat [文件...]；不带参数就从 stdin 读。
 * 出错时向 stderr 打 `cat: <名字>: <ErrorStr>`，退出码 1。
 */
#include <boruixone.h>

#define CHUNK 4096

static err_t copy(stream_t in, stream_t out)
{
    char buf[CHUNK];
    for (;;) {
        size_t got = 0;
        err_t e = StreamRead(in, buf, sizeof buf, &got);
        if (e != ERR_OK) return e;
        if (got == 0) return ERR_OK;
        size_t off = 0;
        while (off < got) {
            size_t put = 0;
            e = StreamWrite(out, buf + off, got - off, &put);
            if (e != ERR_OK) return e;
            if (put == 0) return ERR_NO_SPACE;
            off += put;
        }
    }
}

static void complain(const char *name, err_t e)
{
    stream_t err;
    if (StreamStderr(&err) != ERR_OK) return;
    Print(err, "cat: ");
    Print(err, name);
    Print(err, ": ");
    Print(err, ErrorStr(e));
    Print(err, "\n");
    StreamClose(err);
}

int main(int argc, char **argv)
{
    stream_t out;
    err_t e = StreamStdout(&out);
    if (e != ERR_OK) return 1;

    if (argc <= 1) {
        stream_t in;
        e = StreamStdin(&in);
        if (e != ERR_OK) {
            complain("stdin", e);
            StreamClose(out);
            return 1;
        }
        e = copy(in, out);
        if (e != ERR_OK) complain("stdin", e);
        StreamClose(in);
        StreamClose(out);
        return e == ERR_OK ? 0 : 1;
    }

    int rc = 0;
    for (int i = 1; i < argc; i++) {
        stream_t f;
        e = StreamOpen(argv[i], OPEN_READ, &f);
        if (e != ERR_OK) {
            complain(argv[i], e);
            rc = 1;
            continue;
        }
        e = copy(f, out);
        if (e != ERR_OK) {
            complain(argv[i], e);
            rc = 1;
        }
        StreamClose(f);
    }
    StreamClose(out);
    return rc;
}
