# Testing Guide - Thread Pool KV Server

This guide provides comprehensive testing procedures to verify the thread pool implementation.

## Prerequisites

Compile the server and client:

```bash
gcc -o kv-server-threadpool kv-server-threadpool.c -lpthread
gcc -o kv-client kv-client.c
```

## Test 1: Verify Thread Pool Creation

**Objective:** Confirm that worker threads are created at startup.

### Steps:

1. **Start the server:**

   ```bash
   ./kv-server-threadpool 127.0.0.1 8080
   ```

2. **Expected Output:**

   ```
   Client queue initialized (size: 50)
   Creating worker thread pool (10 threads)...
   [Worker Thread 139876543210000] Started and waiting for clients...
   [Worker Thread 139876543211000] Started and waiting for clients...
   [Worker Thread 139876543212000] Started and waiting for clients...
   [Worker Thread 139876543213000] Started and waiting for clients...
   [Worker Thread 139876543214000] Started and waiting for clients...
   [Worker Thread 139876543215000] Started and waiting for clients...
   [Worker Thread 139876543216000] Started and waiting for clients...
   [Worker Thread 139876543217000] Started and waiting for clients...
   [Worker Thread 139876543218000] Started and waiting for clients...
   [Worker Thread 139876543219000] Started and waiting for clients...
   Worker thread pool created successfully!

   =======================================================
     Thread Pool KV Server started on 127.0.0.1:8080
     Worker threads: 10
     Queue capacity: 50
     Waiting for connections...
   =======================================================
   ```

**✅ Success Criteria:**

- 10 worker threads created
- Each shows "Started and waiting" message
- All threads have unique IDs

---

## Test 2: Single Client - Worker Assignment

**Objective:** Verify a worker picks up a client from the queue.

### Steps:

1. **Server already running from Test 1**

2. **Terminal 2 - Start Client:**

   ```bash
   ./kv-client interactive
   ```

   Then type:

   ```
   connect 127.0.0.1 8080
   ```

3. **Expected Server Output:**

   ```
   [Main Thread] Accepted new client (socket 4)
   [Main Thread] Client socket 4 enqueued. Queue size: 1
   [Worker Thread 139876543210000] Dequeued client socket 4. Queue size: 0
   [Worker Thread 139876543210000] Now serving client socket 4
   ```

4. **In Client - Create and read data:**

   ```
   > create 1 5 hello
   OK
   > read 1
   VALUE: hello
   ```

5. **Expected Server Output:**
   ```
   [Worker Thread 139876543210000] Socket 4 - Command: create 1 5 hello
   [Worker Thread 139876543210000] Socket 4 - Command: read 1
   ```

**✅ Success Criteria:**

- Client socket enqueued by main thread
- Worker thread dequeued the socket
- Same worker handles all client commands
- Queue size goes from 1 to 0

---

## Test 3: Multiple Concurrent Clients

**Objective:** Verify multiple workers handle multiple clients simultaneously.

### Steps:

1. **Open 5 terminals (Terminals 2-6)**

2. **In each terminal, start a client:**

   ```bash
   ./kv-client interactive
   ```

3. **Connect all 5 clients (quickly):**

   ```
   connect 127.0.0.1 8080
   ```

4. **Expected Server Output:**

   ```
   [Main Thread] Accepted new client (socket 4)
   [Main Thread] Client socket 4 enqueued. Queue size: 1
   [Worker Thread 123] Dequeued client socket 4. Queue size: 0
   [Worker Thread 123] Now serving client socket 4

   [Main Thread] Accepted new client (socket 5)
   [Main Thread] Client socket 5 enqueued. Queue size: 1
   [Worker Thread 124] Dequeued client socket 5. Queue size: 0
   [Worker Thread 124] Now serving client socket 5

   [Main Thread] Accepted new client (socket 6)
   [Main Thread] Client socket 6 enqueued. Queue size: 1
   [Worker Thread 125] Dequeued client socket 6. Queue size: 0
   [Worker Thread 125] Now serving client socket 6

   ... (2 more clients)
   ```

5. **Each client creates unique data:**

   - Client 1: `create 10 4 AAA1`
   - Client 2: `create 20 4 BBB2`
   - Client 3: `create 30 4 CCC3`
   - Client 4: `create 40 4 DDD4`
   - Client 5: `create 50 4 EEE5`

6. **Verify shared data - Client 5 reads all:**
   ```
   > read 10
   VALUE: AAA1
   > read 20
   VALUE: BBB2
   > read 30
   VALUE: CCC3
   > read 40
   VALUE: DDD4
   > read 50
   VALUE: EEE5
   ```

**✅ Success Criteria:**

- 5 different worker threads activated
- All clients can create data
- All clients see shared KV store
- No conflicts or errors

---

## Test 4: Thread Reuse

**Objective:** Verify that workers are reused after client disconnect.

### Steps:

1. **Client 1 connects and does work:**

   ```
   connect 127.0.0.1 8080
   create 100 6 First!
   disconnect
   exit
   ```

2. **Note the Worker Thread ID from server output:**

   ```
   [Worker Thread 139876543210000] Now serving client socket 4
   [Worker Thread 139876543210000] Client socket 4 disconnected
   [Worker Thread 139876543210000] Finished serving socket 4. Ready for next client.
   ```

3. **Immediately connect Client 2:**

   ```bash
   ./kv-client interactive
   ```

   ```
   connect 127.0.0.1 8080
   create 200 7 Second!
   ```

4. **Expected Server Output:**
   ```
   [Worker Thread 139876543210000] Dequeued client socket 5. Queue size: 0
   [Worker Thread 139876543210000] Now serving client socket 5
   ```

**✅ Success Criteria:**

- Same worker thread ID appears for Client 2
- Worker says "Ready for next client"
- No new thread creation
- This proves THREAD REUSE!

---

## Test 5: Shared KV Store with Thread Pool

**Objective:** Verify all workers access the same shared KV store.

### Steps:

1. **Connect 3 clients in 3 terminals**

2. **Client 1 - Create keys:**

   ```
   connect 127.0.0.1 8080
   create 1 3 ONE
   create 2 3 TWO
   ```

3. **Client 2 - Read keys created by Client 1:**

   ```
   connect 127.0.0.1 8080
   read 1
   read 2
   ```

   Expected: `VALUE: ONE` and `VALUE: TWO`

4. **Client 3 - Update a key:**

   ```
   connect 127.0.0.1 8080
   update 1 7 UPDATED
   ```

5. **Client 1 - Read updated value:**

   ```
   read 1
   ```

   Expected: `VALUE: UPDATED`

6. **Client 2 - Delete a key:**

   ```
   delete 2
   ```

7. **Client 3 - Try to read deleted key:**
   ```
   read 2
   ```
   Expected: `ERROR: Key not found`

**✅ Success Criteria:**

- All clients see the same data
- Updates visible across all workers
- Deletes visible across all workers
- Mutex correctly protects shared store

---

## Test 6: Queue Behavior

**Objective:** Observe how queue fills and empties.

### Steps:

1. **Monitor queue size in server output**

2. **Rapidly connect 5 clients:**

   - Open 5 terminals
   - Start clients and connect quickly

3. **Expected Server Output:**
   ```
   [Main Thread] Client socket 4 enqueued. Queue size: 1
   [Worker Thread 123] Dequeued client socket 4. Queue size: 0
   [Main Thread] Client socket 5 enqueued. Queue size: 1
   [Worker Thread 124] Dequeued client socket 5. Queue size: 0
   [Main Thread] Client socket 6 enqueued. Queue size: 1
   [Main Thread] Client socket 7 enqueued. Queue size: 2
   [Worker Thread 125] Dequeued client socket 6. Queue size: 1
   [Worker Thread 126] Dequeued client socket 7. Queue size: 0
   [Main Thread] Client socket 8 enqueued. Queue size: 1
   [Worker Thread 127] Dequeued client socket 8. Queue size: 0
   ```

**Observations:**

- Queue size fluctuates (0, 1, 2...)
- Workers quickly pick up clients
- Queue rarely builds up (workers are fast)

**✅ Success Criteria:**

- Queue sizes are reasonable (0-5)
- No queue overflow errors
- Workers keep queue drained

---

## Test 7: Maximum Concurrent Workers (10 Clients)

**Objective:** Fill all 10 worker threads.

### Steps:

1. **Open 10 terminals (Terminals 2-11)**

2. **Connect all 10 clients and keep them busy:**

   In each client:

   ```
   connect 127.0.0.1 8080
   create <unique_key> 4 Test
   ```

3. **Count unique worker thread IDs in server output**

4. **Expected:**

   - Exactly 10 different worker thread IDs
   - All workers show "Now serving"

5. **Connect 11th client:**

   ```bash
   # Terminal 12
   ./kv-client interactive
   ```

   ```
   connect 127.0.0.1 8080
   ```

6. **Expected Server Output:**

   ```
   [Main Thread] Accepted new client (socket 14)
   [Main Thread] Client socket 14 enqueued. Queue size: 1
   ```

   Client 11 is QUEUED (waiting for a worker to finish)

7. **Disconnect Client 1:**
   In Terminal 2:

   ```
   disconnect
   exit
   ```

8. **Expected Server Output:**
   ```
   [Worker Thread 123] Client socket 4 disconnected
   [Worker Thread 123] Finished serving socket 4. Ready for next client.
   [Worker Thread 123] Dequeued client socket 14. Queue size: 0
   [Worker Thread 123] Now serving client socket 14
   ```

**✅ Success Criteria:**

- Exactly 10 workers active simultaneously
- 11th client queued
- When worker becomes free, it picks up queued client
- No thread creation for 11th client (reuse!)

---

## Test 8: Stress Test - 50 Clients

**Objective:** Test server under high load.

### Steps:

1. **Create stress test script `stress_50.sh`:**

   ```bash
   #!/bin/bash
   echo "Starting 50 clients..."
   for i in {1..50}
   do
       ./kv-client batch test_commands.txt &
       echo "Started client $i"
   done
   wait
   echo "All 50 clients completed!"
   ```

2. **Make executable:**

   ```bash
   chmod +x stress_50.sh
   ```

3. **Run:**

   ```bash
   ./stress_50.sh
   ```

4. **Watch server output:**

   - Queue size should fluctuate
   - Should see "Queue size: X" messages
   - Workers should be constantly busy

5. **Expected Results:**
   - All 50 clients eventually served
   - Only 10 threads used (check thread IDs)
   - No errors or crashes

**✅ Success Criteria:**

- Server handles all 50 clients
- Only 10 worker threads used (thread reuse!)
- Queue manages pending clients
- No data corruption

---

## Test 9: Batch Mode - Multiple Concurrent Batches

**Objective:** Test multiple batch clients simultaneously.

### Steps:

1. **Terminal 2-6 (5 terminals):**

   ```bash
   ./kv-client batch test_commands.txt
   ```

   Run all 5 simultaneously!

2. **Expected Server Output:**

   - 5 different workers activated
   - Commands from different clients interleaved
   - All complete successfully

3. **Verify no conflicts:**
   - Connect interactive client
   - Read keys created by batch clients
   - All should be present

**✅ Success Criteria:**

- All 5 batch clients complete
- No errors
- Data integrity maintained

---

## Test 10: Circular Queue Wraparound

**Objective:** Verify circular buffer works correctly.

### Steps:

1. **This test requires many rapid connections**

2. **Create test script `rapid_connect.sh`:**

   ```bash
   #!/bin/bash
   for i in {1..100}
   do
       (
           echo "connect 127.0.0.1 8080"
           sleep 0.1
           echo "create $i 4 Test"
           echo "disconnect"
           echo "exit"
       ) | ./kv-client interactive &

       if [ $((i % 10)) -eq 0 ]; then
           sleep 0.5  # Brief pause every 10 clients
       fi
   done
   wait
   echo "100 rapid connections completed!"
   ```

3. **Run:**

   ```bash
   chmod +x rapid_connect.sh
   ./rapid_connect.sh
   ```

4. **Watch server output:**
   - Queue size will go up and down
   - Should see wraparound (rear/front indices cycle)
   - No crashes or errors

**✅ Success Criteria:**

- All 100 connections handled
- Queue wraparound works correctly
- No queue corruption
- Server stable throughout

---

## Test 11: Long-Running Clients

**Objective:** Verify server stability over time.

### Steps:

1. **Connect 10 clients**

2. **Each client performs operations periodically:**

   ```
   connect 127.0.0.1 8080
   create 100 4 Test
   read 100
   update 100 4 New1
   read 100
   update 100 4 New2
   read 100
   ... (continue for 5-10 minutes)
   ```

3. **Leave running for 10 minutes**

4. **Verify:**
   - No memory leaks
   - No crashes
   - All operations still work
   - Queue still functions

**✅ Success Criteria:**

- Server runs stably
- No performance degradation
- No memory leaks (check with `top` or `htop`)

---

## Test 12: Worker Statistics

**Objective:** Verify load distribution across workers.

### Steps:

1. **Run stress test (50+ clients)**

2. **After completion, analyze server logs:**

   ```bash
   grep "Now serving" server.log | awk '{print $3}' | sort | uniq -c
   ```

3. **Expected:**
   - All 10 workers used
   - Relatively even distribution
   - Some workers may serve more clients (that's OK)

**Example Output:**

```
5 [Worker Thread 123]
6 [Worker Thread 124]
4 [Worker Thread 125]
5 [Worker Thread 126]
6 [Worker Thread 127]
5 [Worker Thread 128]
4 [Worker Thread 129]
5 [Worker Thread 130]
5 [Worker Thread 131]
5 [Worker Thread 132]
```

**✅ Success Criteria:**

- All workers used
- Load relatively balanced

---

## Debugging Commands

### Monitor Server Process

```bash
# Check thread count
ps -eLf | grep kv-server-threadpool | wc -l
# Should show 11 threads (1 main + 10 workers)

# Monitor memory usage
top -p $(pgrep kv-server-threadpool)

# Check for memory leaks
valgrind --leak-check=full ./kv-server-threadpool 127.0.0.1 8080
```

### Monitor Queue State

Add this debug output to code (temporary):

```c
// In queue_enqueue():
printf("DEBUG: Queue state - front:%d rear:%d count:%d\n",
       client_queue.front, client_queue.rear, client_queue.count);
```

### Check for Deadlocks

```bash
# Use helgrind to detect race conditions and deadlocks
valgrind --tool=helgrind ./kv-server-threadpool 127.0.0.1 8080
```

---

## Common Issues and Solutions

### Issue 1: "Queue is full" messages

**Cause:** All workers busy, queue capacity reached

**Solutions:**

- Increase QUEUE_SIZE
- Increase THREAD_POOL_SIZE
- Optimize client handling time

### Issue 2: Workers not picking up clients

**Cause:** Condition variable not signaled

**Debug:**

- Check `pthread_cond_signal()` is called after enqueue
- Verify mutex is held when signaling
- Check workers are not deadlocked

### Issue 3: Queue count incorrect

**Cause:** Race condition in queue operations

**Debug:**

- Verify all queue access is mutex-protected
- Check for proper wraparound (modulo arithmetic)
- Ensure count++ and count-- are atomic (within mutex)

### Issue 4: Crashes under load

**Possible Causes:**

- Buffer overflow in command handling
- Memory leaks (malloc without free)
- Race condition in KV store

**Debug:**

- Run with valgrind
- Check all memory allocations are freed
- Verify mutex protection of shared data

---

## Success Summary

After completing all tests, you should observe:

✅ **Thread Pool:**

- 10 workers created at startup
- Workers reused for multiple clients
- No per-client thread creation

✅ **Queue:**

- Circular buffer works correctly
- Enqueue/dequeue operations thread-safe
- Queue handles wraparound properly

✅ **Condition Variables:**

- Workers wait when queue empty
- Main thread signals workers correctly
- Queue-full condition handled properly

✅ **Performance:**

- Handles 50+ concurrent clients with 10 threads
- No crashes under stress
- Consistent performance over time

✅ **Thread Safety:**

- No race conditions
- No deadlocks
- Shared KV store protected correctly

✅ **Scalability:**

- Fixed thread count regardless of client count
- Queue absorbs traffic bursts
- Predictable resource usage

---

Congratulations! If all tests pass, you have a production-quality thread pool server! 🎉
