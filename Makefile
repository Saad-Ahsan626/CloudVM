CC = gcc
CFLAGS = -Wall -Wextra -O2 -pthread -Icommon -Imanager
BIN = bin

COMMON_SRC = common/utils.c
COMMON_HDR = common/cloudvm.h common/utils.h common/pages.h
MANAGER_SRC = manager/main.c manager/process.c manager/scheduler.c manager/buffer.c \
              manager/allocator.c manager/ipc.c manager/logger.c manager/menu.c \
              manager/paging.c manager/diskio.c common/pages.c
MANAGER_HDR = manager/manager.h manager/process.h manager/scheduler.h manager/buffer.h \
              manager/allocator.h manager/ipc.h manager/logger.h manager/menu.h \
              manager/paging.h manager/diskio.h

PROGRAMS = $(BIN)/manager $(BIN)/vm_worker $(BIN)/vmctl $(BIN)/monitor $(BIN)/bench

all: $(PROGRAMS)

$(BIN)/manager: $(MANAGER_SRC) $(MANAGER_HDR) $(COMMON_SRC) $(COMMON_HDR)
	$(CC) $(CFLAGS) -o $@ $(MANAGER_SRC) $(COMMON_SRC)

$(BIN)/vm_worker: vm_worker/vm_worker.c
	$(CC) $(CFLAGS) -o $@ vm_worker/vm_worker.c

$(BIN)/vmctl: vmctl/vmctl.c $(COMMON_SRC) $(COMMON_HDR)
	$(CC) $(CFLAGS) -o $@ vmctl/vmctl.c $(COMMON_SRC)

$(BIN)/monitor: monitor/monitor.c $(COMMON_SRC) $(COMMON_HDR)
	$(CC) $(CFLAGS) -o $@ monitor/monitor.c $(COMMON_SRC)

$(BIN)/bench: benchmarks/bench.c common/pages.c $(COMMON_HDR)
	$(CC) $(CFLAGS) -o $@ benchmarks/bench.c common/pages.c

bench: $(BIN)/bench
	./$(BIN)/bench

demo: all
	bash tests/run_demo.sh

clean:
	rm -f $(PROGRAMS)

.PHONY: all bench demo clean
