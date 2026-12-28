/* The library as an app sees it: only kmbridge.h, loaded at run time.
 *
 *   cc -o library library.c -I../cmd/libkmbridge && ./library <libkmbridge.so> <empty folder>
 */
#define _GNU_SOURCE
#include "kmbridge.h"

#include <dlfcn.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int32_t (*abi)(void);
static int64_t (*start)(const uint8_t *, int32_t, kmb_callback, void *);
static int32_t (*ask)(int64_t, const uint8_t *, int32_t);
static int32_t (*stop)(int64_t);

static atomic_int replies, ready, inside, late, stopped;

#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static void on_message(void *context, const uint8_t *data, int32_t size)
{
    CHECK(context == &replies);
    CHECK(atomic_fetch_add(&inside, 1) == 0); /* one at a time */
    if (atomic_load(&stopped))
        atomic_store(&late, 1);
    if (memmem(data, size, "\"ready\"", 7))
        atomic_store(&ready, 1);
    if (memmem(data, size, "\"result\"", 8))
        atomic_fetch_add(&replies, 1);
    atomic_fetch_sub(&inside, 1);
}

static int wait_for(atomic_int *what, int n)
{
    for (int i = 0; i < 2000 && atomic_load(what) < n; ++i)
        usleep(10000);
    return atomic_load(what) >= n;
}

static int64_t begin(const char *dir, const char *crash)
{
    char config[2048];
    snprintf(config, sizeof config, "{\"data_dir\":\"%s\",\"version\":\"test\",\"demo\":true,\"crash_file\":\"%s\"}", dir, crash);
    atomic_store(&stopped, 0);
    return start((const uint8_t *)config, (int32_t)strlen(config), on_message, &replies);
}

static int32_t say(int64_t h, const char *text) { return ask(h, (const uint8_t *)text, (int32_t)strlen(text)); }

static void on_fault(int s)
{
    (void)s;
    static const char text[] = "the app's own handler\n";
    if (write(1, text, sizeof text - 1)) {}
    _exit(42);
}

int main(int argc, char **argv)
{
    CHECK(argc >= 3);
    setvbuf(stdout, NULL, _IONBF, 0);
    char crash[1024];
    snprintf(crash, sizeof crash, "%s.crash", argv[2]);
    /* the app's handler first, then the library: a fault of the app's is its */
    struct sigaction sa = {.sa_handler = on_fault, .sa_flags = SA_ONSTACK};
    sigaction(SIGSEGV, &sa, NULL);
    void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib)
        printf("%s\n", dlerror());
    CHECK(lib);
    CHECK((abi = dlsym(lib, "kmb_abi_version")) && (start = dlsym(lib, "kmb_start")) && (ask = dlsym(lib, "kmb_send")) && (stop = dlsym(lib, "kmb_stop")));
    CHECK(!dlsym(lib, "sqlite3_open"));
    CHECK(abi() == KMB_ABI);
    if (argc > 3) { /* ways to die, each in a process of its own (below) */
        int64_t h = begin(argv[2], crash);
        CHECK(h > 0 && wait_for(&ready, 1));
        if (!strcmp(argv[3], "panic"))
            say(h, "{\"id\":1,\"method\":\"demo_crash\"}");
        else
            *(volatile int *)8 = 1;
        sleep(10);
        return 1;
    }
    CHECK(start((const uint8_t *)"{}", 2, on_message, NULL) == KMB_BAD_CONFIG);
    CHECK(start((const uint8_t *)"no", 2, on_message, NULL) == KMB_BAD_CONFIG);
    CHECK(say(1, "{}") == KMB_BAD_HANDLE);
    for (int round = 0; round < 2; ++round) {
        atomic_store(&ready, 0);
        atomic_store(&replies, 0);
        int64_t h = begin(argv[2], crash);
        CHECK(h > 0);
        CHECK(begin(argv[2], crash) == KMB_IN_USE);
        for (int i = 0; i < 5000; ++i) {
            char q[96];
            snprintf(q, sizeof q, "{\"id\":%d,\"method\":\"hello\"}", i);
            CHECK(say(h, q) == KMB_OK);
        }
        CHECK(wait_for(&ready, 1));
        CHECK(wait_for(&replies, 5000));
        CHECK(stop(h) == KMB_OK);
        atomic_store(&stopped, 1);
        CHECK(stop(h) == KMB_BAD_HANDLE);
        CHECK(say(h, "{}") == KMB_BAD_HANDLE);
    }
    usleep(200000);
    CHECK(!atomic_load(&late));

    /* a panic of Go's ends the process (abort) and says why in the file */
    char command[4096];
    snprintf(command, sizeof command, "ulimit -c 0; '%s' '%s' '%s' panic 2>/dev/null", argv[0], argv[1], argv[2]);
    int status = system(command);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 128 + SIGABRT); /* (as the shell says it) */
    char said[4096] = "";
    FILE *f = fopen(crash, "r");
    CHECK(f && fread(said, 1, sizeof said - 1, f) > 0);
    fclose(f);
    CHECK(strstr(said, "panic: demo crash") && strstr(said, "goroutine "));
    /* a fault of the app's own still gets to the app's handler */
    snprintf(command, sizeof command, "ulimit -c 0; '%s' '%s' '%s' fault >/dev/null 2>&1", argv[0], argv[1], argv[2]);
    status = system(command);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 42);
    printf("library: ok\n");
    return 0;
}
