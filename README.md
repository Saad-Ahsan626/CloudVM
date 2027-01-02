# CloudVM

A mini cloud virtual machine manager for Ubuntu Linux, written in C. Each VM is a real Linux process. The manager admits VMs only when enough CPU, RAM and disk are free and schedules them with FCFS, Round Robin or Priority. Each VM has its own disk file, and its page faults are counted under FIFO and LRU.

## Build

```bash
make
```

## Run

Open two terminals in the project folder.

```bash
./bin/manager
./bin/vmctl
```

The manager first asks for the scheduling policy (FCFS, Round Robin or Priority) and, for Round Robin, the time quantum. Then it opens a menu to show the VM table, logs, memory and disk use or VM records, stop a VM, snapshot a VM, run the benchmarks or shut down. The screens update by themselves until you press Enter. `./bin/vmctl` opens a menu to create one or many VMs. To see the logs and the table at the same time, use a third terminal:

```bash
tail -f logs/cloudvm.log
./bin/monitor
```

The same actions also work as direct commands. With `--policy` the manager skips the policy question:

```bash
./bin/manager --policy rr --quantum 500
./bin/vmctl create --cpu 1 --ram 512 --disk 128 --burst 3000 --prio 2
./bin/vmctl create --count 4
./bin/vmctl list
./bin/vmctl memory
./bin/vmctl snapshot 1
./bin/vmctl records
./bin/vmctl stop 2
./bin/vmctl shutdown
```

Choose Shutdown in the manager menu (or press Ctrl+C, or run `vmctl shutdown`) to stop. The manager prints waiting and turnaround times for every VM. Events are written to `logs/cloudvm.log`.

## Benchmarks

Choose Run benchmarks in the manager menu, or run:

```bash
make bench
```

Compares FCFS, Round Robin and Priority on 8 simulated VMs, then FIFO and LRU page faults for a textbook example, Belady's anomaly and VM-like page requests.

## Demo

```bash
bash tests/run_demo.sh rr
```

Starts the manager, creates 5 VMs, takes a snapshot, waits for them to finish, shuts down, and checks for zombie processes, leftover IPC objects and leftover VM disks.

## Phase 1 features

- Process creation: each VM is a child process (`fork`, `exec`, `waitpid`, `SIGCHLD`)
- IPC: message queue (vmctl to manager), shared memory (VM table for monitor), pipe (manager to logger process)
- Threads: request, control (stop and shutdown), allocator, admit, scheduler, paging and menu threads
- Synchronization: bounded buffer with mutex and semaphores, resource counters protected by a mutex and condition variable
- Deadlock prevention: locks are always taken in the order `table_lock` then `res_lock`
- CPU scheduling: FCFS, Round Robin, Priority; at most 2 VMs run at once, using `SIGSTOP` and `SIGCONT`

## Phase 2 features

- Page replacement: a paging thread makes page requests for every running VM. A VM gets one frame per 128 MB of RAM (2 to 8 frames), and the same requests are counted under FIFO and LRU
- File operations: each VM has a disk image `data/vmN.img`. Pages are read and written in 4096-byte blocks with `open`, `lseek`, `read` and `write`, and the image is deleted when the VM ends
- VM records: one fixed-size record per VM in `data/records.dat`, updated in place with `lseek`
- Snapshot: copies a VM's disk to `data/vmN_snapshot.img` while holding `table_lock` and then `disk_lock`, always in that order
- Admission: a smaller VM can start while a bigger one waits for free CPU, RAM or disk. After 5 VMs have passed the first waiting VM, nobody else can pass it, which prevents starvation
