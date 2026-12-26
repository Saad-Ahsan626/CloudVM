#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/shm.h>
#include "cloudvm.h"
#include "utils.h"

static void usage(void)
{
    fprintf(stderr,
            "Usage:\n"
            "  vmctl create [--cpu N] [--ram MB] [--burst MS] [--prio P] [--count N]\n"
            "  vmctl stop <vm_id>\n"
            "  vmctl list\n"
            "  vmctl shutdown\n"
            "\n"
            "Defaults: --cpu 1 --ram 256 --burst 3000 --prio 5 --count 1\n"
            "Limits:   cpu 1-%d, ram 1-%d MB, prio %d-%d (lower runs first)\n",
            HOST_CPUS, HOST_RAM_MB, MIN_PRIORITY, MAX_PRIORITY);
    exit(EXIT_FAILURE);
}

static int parse_int(const char *s, int min, int max, const char *what)
{
    char *end;
    errno = 0;
    long value = strtol(s, &end, 10);
    if (errno != 0 || *end != '\0' || value < min || value > max) {
        fprintf(stderr, "vmctl: invalid %s '%s' (allowed %d-%d)\n", what, s, min, max);
        exit(EXIT_FAILURE);
    }
    return (int)value;
}

static int open_queue(void)
{
    int qid = msgget(MSG_KEY, 0);
    if (qid < 0) {
        fprintf(stderr, "vmctl: manager is not running (start ./bin/manager first)\n");
        exit(EXIT_FAILURE);
    }
    return qid;
}

static void send_request(int qid, struct vm_request *req)
{
    req->mtype = req->op == OP_CREATE ? MSG_TYPE_CREATE : MSG_TYPE_CONTROL;
    if (msgsnd(qid, req, REQ_SIZE, 0) < 0)
        die("vmctl: msgsnd");
}

static int cmd_create(int argc, char **argv)
{
    struct vm_request req;
    memset(&req, 0, sizeof(req));
    req.op = OP_CREATE;
    req.vcpus = 1;
    req.ram_mb = 256;
    req.burst_ms = 3000;
    req.priority = 5;
    int count = 1;

    for (int i = 2; i < argc; i++) {
        if (i + 1 >= argc)
            usage();
        if (strcmp(argv[i], "--cpu") == 0)
            req.vcpus = parse_int(argv[++i], 1, HOST_CPUS, "cpu");
        else if (strcmp(argv[i], "--ram") == 0)
            req.ram_mb = parse_int(argv[++i], 1, HOST_RAM_MB, "ram");
        else if (strcmp(argv[i], "--burst") == 0)
            req.burst_ms = parse_int(argv[++i], 1, 600000, "burst");
        else if (strcmp(argv[i], "--prio") == 0)
            req.priority = parse_int(argv[++i], MIN_PRIORITY, MAX_PRIORITY, "prio");
        else if (strcmp(argv[i], "--count") == 0)
            count = parse_int(argv[++i], 1, MAX_VMS, "count");
        else
            usage();
    }

    int qid = open_queue();
    for (int i = 0; i < count; i++) {
        send_request(qid, &req);
        printf("Request sent: create VM (cpu=%d ram=%dMB burst=%dms prio=%d)\n",
               req.vcpus, req.ram_mb, req.burst_ms, req.priority);
    }
    return EXIT_SUCCESS;
}

static int cmd_stop(int argc, char **argv)
{
    if (argc != 3)
        usage();
    struct vm_request req;
    memset(&req, 0, sizeof(req));
    req.op = OP_STOP;
    req.vm_id = parse_int(argv[2], 1, MAX_VMS, "vm id");
    send_request(open_queue(), &req);
    printf("Request sent: stop vm%d\n", req.vm_id);
    return EXIT_SUCCESS;
}

static int cmd_shutdown(void)
{
    struct vm_request req;
    memset(&req, 0, sizeof(req));
    req.op = OP_SHUTDOWN;
    send_request(open_queue(), &req);
    printf("Request sent: shutdown manager\n");
    return EXIT_SUCCESS;
}

static int cmd_list(void)
{
    const struct shm_table *t = shm_attach_readonly();
    if (!t || !t->active) {
        fprintf(stderr, "vmctl: manager is not running (start ./bin/manager first)\n");
        if (t)
            shmdt(t);
        return EXIT_FAILURE;
    }
    print_table(t);
    shmdt(t);
    return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        usage();
    if (strcmp(argv[1], "create") == 0)
        return cmd_create(argc, argv);
    if (strcmp(argv[1], "stop") == 0)
        return cmd_stop(argc, argv);
    if (strcmp(argv[1], "list") == 0)
        return cmd_list();
    if (strcmp(argv[1], "shutdown") == 0)
        return cmd_shutdown();
    usage();
    return EXIT_FAILURE;
}
