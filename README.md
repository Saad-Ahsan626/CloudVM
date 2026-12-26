# CloudVM

A mini cloud virtual machine manager for Ubuntu Linux, written in C. Each VM is a real Linux process. The manager admits VMs only when enough CPU and RAM are free and schedules them with FCFS, Round Robin or Priority.

## Build

```bash
make
```

## Run

Open three terminals in the project folder.

```bash
./bin/manager --policy rr
./bin/monitor
./bin/vmctl create --cpu 1 --ram 512 --burst 3000 --prio 2
./bin/vmctl create --count 4
./bin/vmctl list
./bin/vmctl stop 2
./bin/vmctl shutdown
```

Press Ctrl+C in the manager terminal (or run `vmctl shutdown`) to stop. The manager prints waiting and turnaround times for every VM. Events are written to `logs/cloudvm.log`.

## Demo

```bash
bash tests/run_demo.sh rr
```

Starts the manager, creates 5 VMs, waits for them to finish, shuts down, and checks for zombie processes and leftover IPC objects.

## Phase 1 features

- Process creation: each VM is a child process (`fork`, `exec`, `waitpid`, `SIGCHLD`)
- IPC: message queue (vmctl to manager), shared memory (VM table for monitor), pipe (manager to logger process)
- Threads: request, control (stop and shutdown), allocator and scheduler threads
- Synchronization: bounded buffer with mutex and semaphores, resource counters protected by a mutex and condition variable
- Deadlock prevention: locks are always taken in the order `table_lock` then `res_lock`
- CPU scheduling: FCFS, Round Robin, Priority; at most 2 VMs run at once, using `SIGSTOP` and `SIGCONT`
