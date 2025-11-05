/*
 * KV-SERVER-THREADPOOL.C - Key-Value Server with Worker Thread Pool
 *
 * This program implements a high-performance TCP server using a WORKER THREAD POOL.
 * Instead of creating a new thread for each client (high overhead), this server:
 *   1. Creates a FIXED pool of worker threads at startup
 *   2. Uses a SHARED QUEUE to hold pending client connections
 *   3. Worker threads fetch clients from the queue and serve them
 *   4. After serving a client, workers return to the queue for the next client
 *
 * This design is MORE EFFICIENT and used in real-world production servers!
 */

// ============================================================================
// HEADER FILES (Libraries we need to include)
// ============================================================================

#include <stdio.h>      // Standard Input/Output library - for printf, scanf, etc.
#include <stdlib.h>     // Standard library - for malloc, free, atoi, etc.
#include <string.h>     // String manipulation - for strcmp, strlen, strcpy, etc.
#include <unistd.h>     // UNIX standard functions - for close(), read(), write()
#include <sys/socket.h> // Socket programming - for socket(), bind(), listen(), accept()
#include <netinet/in.h> // Internet address structures - for sockaddr_in, INADDR_ANY
#include <arpa/inet.h>  // Internet operations - for inet_addr(), htons()
#include <pthread.h>    // POSIX threads library - for pthread_create(), pthread_mutex_lock(), etc.

// ============================================================================
// CONSTANTS (Fixed values used throughout the program)
// ============================================================================

// BUFFER_SIZE: Maximum size of the buffer used for sending/receiving data
#define BUFFER_SIZE 1024

// MAX_KV_PAIRS: Maximum number of key-value pairs the server can store
#define MAX_KV_PAIRS 1000

// THREAD_POOL_SIZE: Number of worker threads in the pool
// This is how many clients can be served SIMULTANEOUSLY
// Data type: Integer constant
// Why this number: Good balance between performance and resource usage
#define THREAD_POOL_SIZE 10

// QUEUE_SIZE: Maximum number of pending clients in the queue
// If queue is full, new clients must wait until a slot opens
// Data type: Integer constant
#define QUEUE_SIZE 50

// ============================================================================
// DATA STRUCTURES (Custom data types we define)
// ============================================================================

/*
 * KVPair Structure - Represents one key-value pair
 * Same as before - stores key, value, and in_use flag
 */
typedef struct
{
    int key;     // The integer key
    char *value; // Pointer to the string value (dynamically allocated)
    int in_use;  // Flag: 0 = empty, 1 = occupied
} KVPair;

/*
 * ClientQueue Structure - Thread-safe queue for pending client connections
 *
 * This structure implements a CIRCULAR QUEUE (ring buffer) to hold client sockets.
 * The queue is shared between the main thread (producer) and worker threads (consumers).
 *
 * Fields:
 * - sockets[]: Array holding client socket file descriptors
 * - front: Index of the front of the queue (where we dequeue from)
 * - rear: Index of the rear of the queue (where we enqueue to)
 * - count: Number of clients currently in the queue
 * - mutex: Protects access to the queue (prevents race conditions)
 * - not_empty: Condition variable - signals workers when queue has clients
 * - not_full: Condition variable - signals main thread when queue has space
 *
 * Why circular queue?
 * - Efficient use of fixed-size array
 * - O(1) enqueue and dequeue operations
 * - No need to shift elements
 *
 * How it works:
 * - Enqueue: Place socket at rear, increment rear (wrap around if needed)
 * - Dequeue: Take socket from front, increment front (wrap around if needed)
 * - Full: count == QUEUE_SIZE
 * - Empty: count == 0
 */
typedef struct
{
    int sockets[QUEUE_SIZE];  // Array of client sockets
    int front;                // Front index (dequeue position)
    int rear;                 // Rear index (enqueue position)
    int count;                // Number of clients in queue
    pthread_mutex_t mutex;    // Mutex to protect queue access
    pthread_cond_t not_empty; // Condition variable: queue is not empty
    pthread_cond_t not_full;  // Condition variable: queue is not full
} ClientQueue;

// ============================================================================
// GLOBAL VARIABLES (Variables accessible throughout the program)
// ============================================================================

/*
 * kv_store - The main storage array for all key-value pairs
 * Same as before - shared by all threads, protected by kv_store_mutex
 */
KVPair kv_store[MAX_KV_PAIRS];

/*
 * kv_store_mutex - Mutex for protecting access to kv_store
 * Ensures thread-safe operations on the key-value store
 */
pthread_mutex_t kv_store_mutex;

/*
 * client_queue - Shared queue of pending client connections
 *
 * Data type: ClientQueue structure
 *
 * Purpose: Acts as a buffer between the main thread (which accepts connections)
 *          and worker threads (which serve clients).
 *
 * Flow:
 * 1. Main thread: accept() → enqueue() → signal workers
 * 2. Worker thread: wait for signal → dequeue() → handle_client()
 * 3. Worker thread: finish client → go back to step 2
 *
 * Thread Safety: All access protected by queue's internal mutex
 */
ClientQueue client_queue;

/*
 * server_running - Flag to control server shutdown
 *
 * Data type: Integer (used as boolean)
 * Values: 1 = running, 0 = shutting down
 *
 * Purpose: Allows graceful shutdown of all worker threads
 * When set to 0, workers will exit their loops
 */
int server_running = 1;

// ============================================================================
// QUEUE OPERATIONS (Thread-safe client queue management)
// ============================================================================

/*
 * queue_init() - Initialize the client queue
 *
 * Parameters: None
 *
 * Returns: void
 *
 * Purpose: Sets up the queue data structure and initializes synchronization primitives.
 *          Must be called once at server startup, before creating worker threads.
 *
 * What it does:
 * 1. Initialize queue indices (front, rear, count)
 * 2. Initialize mutex for protecting queue access
 * 3. Initialize condition variables for producer-consumer synchronization
 *
 * Thread Safety: Called only once at startup (single-threaded), no locking needed
 */
void queue_init()
{
    // Initialize queue indices
    client_queue.front = 0; // Start of queue
    client_queue.rear = 0;  // End of queue
    client_queue.count = 0; // Queue is empty

    // Initialize the mutex
    // pthread_mutex_init() sets up a mutex for use
    // Parameters: pointer to mutex, attributes (NULL = default)
    pthread_mutex_init(&client_queue.mutex, NULL);

    // Initialize condition variables
    // pthread_cond_init() sets up a condition variable
    // Condition variables are used for thread signaling (wait/signal)
    pthread_cond_init(&client_queue.not_empty, NULL); // Signals workers when clients available
    pthread_cond_init(&client_queue.not_full, NULL);  // Signals main thread when space available
}

/*
 * queue_enqueue() - Add a client socket to the queue
 *
 * Parameters:
 *   - client_socket (int): The socket file descriptor to add
 *
 * Returns: void
 *
 * Purpose: Called by main thread when a new client connects.
 *          Adds the client socket to the queue so a worker can serve it.
 *
 * How it works:
 * 1. Lock the queue mutex
 * 2. Wait if queue is full (using condition variable)
 * 3. Add socket to rear of queue
 * 4. Update rear index and count
 * 5. Signal workers that queue is not empty
 * 6. Unlock mutex
 *
 * Thread Safety: Uses mutex and condition variables for synchronization
 *
 * Blocking Behavior: If queue is full, this function BLOCKS until space is available
 */
void queue_enqueue(int client_socket)
{
    // Lock the mutex - ensure exclusive access to queue
    pthread_mutex_lock(&client_queue.mutex);

    // Wait while queue is full
    // pthread_cond_wait() atomically:
    //   1. Releases the mutex
    //   2. Waits for signal on condition variable
    //   3. Re-acquires mutex before returning
    // This prevents busy-waiting and race conditions
    while (client_queue.count == QUEUE_SIZE)
    {
        // Queue is full - wait for space
        // Main thread will block here until a worker dequeues a client
        printf("[Main Thread] Queue is full (%d clients), waiting for space...\n", client_queue.count);
        pthread_cond_wait(&client_queue.not_full, &client_queue.mutex);
    }

    // Add socket to the rear of the queue
    client_queue.sockets[client_queue.rear] = client_socket;

    // Move rear index forward (circular - wrap around if needed)
    client_queue.rear = (client_queue.rear + 1) % QUEUE_SIZE;

    // Increment count
    client_queue.count++;

    printf("[Main Thread] Client socket %d enqueued. Queue size: %d\n",
           client_socket, client_queue.count);

    // Signal ONE waiting worker that a client is available
    // pthread_cond_signal() wakes up one thread waiting on this condition
    // If no threads are waiting, signal is lost (that's OK)
    pthread_cond_signal(&client_queue.not_empty);

    // Unlock the mutex
    pthread_mutex_unlock(&client_queue.mutex);
}

/*
 * queue_dequeue() - Remove and return a client socket from the queue
 *
 * Parameters: None
 *
 * Returns: (int) Client socket file descriptor, or -1 if server is shutting down
 *
 * Purpose: Called by worker threads to get the next client to serve.
 *          Blocks if queue is empty until a client becomes available.
 *
 * How it works:
 * 1. Lock the queue mutex
 * 2. Wait if queue is empty (using condition variable)
 * 3. Remove socket from front of queue
 * 4. Update front index and count
 * 5. Signal main thread that queue is not full
 * 6. Unlock mutex
 * 7. Return the socket
 *
 * Thread Safety: Uses mutex and condition variables for synchronization
 *
 * Blocking Behavior: If queue is empty, this function BLOCKS until a client arrives
 */
int queue_dequeue()
{
    // Lock the mutex
    pthread_mutex_lock(&client_queue.mutex);

    // Wait while queue is empty AND server is still running
    // We check server_running to allow graceful shutdown
    while (client_queue.count == 0 && server_running)
    {
        // Queue is empty - wait for a client
        // Worker thread will block here until main thread enqueues a client
        pthread_cond_wait(&client_queue.not_empty, &client_queue.mutex);
    }

    // Check if server is shutting down
    if (!server_running && client_queue.count == 0)
    {
        // Server is stopping and queue is empty - exit
        pthread_mutex_unlock(&client_queue.mutex);
        return -1; // Signal to worker thread to exit
    }

    // Remove socket from front of queue
    int client_socket = client_queue.sockets[client_queue.front];

    // Move front index forward (circular - wrap around if needed)
    client_queue.front = (client_queue.front + 1) % QUEUE_SIZE;

    // Decrement count
    client_queue.count--;

    printf("[Worker Thread %lu] Dequeued client socket %d. Queue size: %d\n",
           pthread_self(), client_socket, client_queue.count);

    // Signal main thread that space is available
    // This is important if queue was full and main thread was waiting
    pthread_cond_signal(&client_queue.not_full);

    // Unlock the mutex
    pthread_mutex_unlock(&client_queue.mutex);

    return client_socket;
}

// ============================================================================
// KV STORE OPERATIONS (Same as previous version)
// ============================================================================

/*
 * init_kv_store() - Initialize the key-value store
 * Same implementation as before
 */
void init_kv_store()
{
    for (int i = 0; i < MAX_KV_PAIRS; i++)
    {
        kv_store[i].in_use = 0;
        kv_store[i].value = NULL;
    }
}

/*
 * find_key() - Find the index of a key in the kv_store
 * Same implementation as before
 * Thread Safety: Caller must hold kv_store_mutex
 */
int find_key(int key)
{
    for (int i = 0; i < MAX_KV_PAIRS; i++)
    {
        if (kv_store[i].in_use && kv_store[i].key == key)
        {
            return i;
        }
    }
    return -1;
}

/*
 * find_empty_slot() - Find an empty slot in the kv_store
 * Same implementation as before
 * Thread Safety: Caller must hold kv_store_mutex
 */
int find_empty_slot()
{
    for (int i = 0; i < MAX_KV_PAIRS; i++)
    {
        if (!kv_store[i].in_use)
        {
            return i;
        }
    }
    return -1;
}

// ============================================================================
// COMMAND HANDLERS (Thread-safe operations on KV store)
// Same implementations as before - all use kv_store_mutex
// ============================================================================

/*
 * handle_create() - Handle CREATE command
 * Same implementation as before with mutex protection
 */
void handle_create(int client_socket, int key, int value_size, const char *value)
{
    char response[BUFFER_SIZE];

    pthread_mutex_lock(&kv_store_mutex);

    if (find_key(key) != -1)
    {
        pthread_mutex_unlock(&kv_store_mutex);
        strcpy(response, "ERROR: Key already exists\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    int slot = find_empty_slot();
    if (slot == -1)
    {
        pthread_mutex_unlock(&kv_store_mutex);
        strcpy(response, "ERROR: KV store is full\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    kv_store[slot].value = (char *)malloc(value_size + 1);
    if (kv_store[slot].value == NULL)
    {
        pthread_mutex_unlock(&kv_store_mutex);
        strcpy(response, "ERROR: Memory allocation failed\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    kv_store[slot].key = key;
    strcpy(kv_store[slot].value, value);
    kv_store[slot].in_use = 1;

    pthread_mutex_unlock(&kv_store_mutex);

    strcpy(response, "OK\n");
    send(client_socket, response, strlen(response), 0);
}

/*
 * handle_read() - Handle READ command
 * Same implementation as before with mutex protection
 */
void handle_read(int client_socket, int key)
{
    char response[BUFFER_SIZE];

    pthread_mutex_lock(&kv_store_mutex);

    int slot = find_key(key);
    if (slot == -1)
    {
        pthread_mutex_unlock(&kv_store_mutex);
        strcpy(response, "ERROR: Key not found\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    snprintf(response, BUFFER_SIZE, "VALUE: %s\n", kv_store[slot].value);
    pthread_mutex_unlock(&kv_store_mutex);

    send(client_socket, response, strlen(response), 0);
}

/*
 * handle_update() - Handle UPDATE command
 * Same implementation as before with mutex protection
 */
void handle_update(int client_socket, int key, int value_size, const char *value)
{
    char response[BUFFER_SIZE];

    pthread_mutex_lock(&kv_store_mutex);

    int slot = find_key(key);
    if (slot == -1)
    {
        pthread_mutex_unlock(&kv_store_mutex);
        strcpy(response, "ERROR: Key not found\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    free(kv_store[slot].value);

    kv_store[slot].value = (char *)malloc(value_size + 1);
    if (kv_store[slot].value == NULL)
    {
        kv_store[slot].in_use = 0;
        pthread_mutex_unlock(&kv_store_mutex);
        strcpy(response, "ERROR: Memory allocation failed\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    strcpy(kv_store[slot].value, value);
    pthread_mutex_unlock(&kv_store_mutex);

    strcpy(response, "OK\n");
    send(client_socket, response, strlen(response), 0);
}

/*
 * handle_delete() - Handle DELETE command
 * Same implementation as before with mutex protection
 */
void handle_delete(int client_socket, int key)
{
    char response[BUFFER_SIZE];

    pthread_mutex_lock(&kv_store_mutex);

    int slot = find_key(key);
    if (slot == -1)
    {
        pthread_mutex_unlock(&kv_store_mutex);
        strcpy(response, "ERROR: Key not found\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    free(kv_store[slot].value);
    kv_store[slot].value = NULL;
    kv_store[slot].in_use = 0;

    pthread_mutex_unlock(&kv_store_mutex);

    strcpy(response, "OK\n");
    send(client_socket, response, strlen(response), 0);
}

/*
 * process_command() - Parse and route commands to appropriate handlers
 * Same implementation as before
 */
void process_command(int client_socket, char *buffer)
{
    char command[20];
    int key;
    int value_size;
    char value[BUFFER_SIZE];
    char response[BUFFER_SIZE];

    int parsed = sscanf(buffer, "%s %d", command, &key);

    if (parsed < 1)
    {
        strcpy(response, "ERROR: Invalid command format\n");
        send(client_socket, response, strlen(response), 0);
        return;
    }

    if (strcmp(command, "CREATE") == 0)
    {
        char *token = strtok(buffer, " ");
        token = strtok(NULL, " ");
        token = strtok(NULL, " ");

        if (token == NULL)
        {
            strcpy(response, "ERROR: Invalid CREATE format\n");
            send(client_socket, response, strlen(response), 0);
            return;
        }

        value_size = atoi(token);
        token = strtok(NULL, "");
        if (token == NULL)
        {
            strcpy(response, "ERROR: Invalid CREATE format\n");
            send(client_socket, response, strlen(response), 0);
            return;
        }

        strcpy(value, token);
        handle_create(client_socket, key, value_size, value);
    }
    else if (strcmp(command, "READ") == 0)
    {
        if (parsed < 2)
        {
            strcpy(response, "ERROR: Invalid READ format\n");
            send(client_socket, response, strlen(response), 0);
            return;
        }
        handle_read(client_socket, key);
    }
    else if (strcmp(command, "UPDATE") == 0)
    {
        char *token = strtok(buffer, " ");
        token = strtok(NULL, " ");
        token = strtok(NULL, " ");

        if (token == NULL)
        {
            strcpy(response, "ERROR: Invalid UPDATE format\n");
            send(client_socket, response, strlen(response), 0);
            return;
        }

        value_size = atoi(token);
        token = strtok(NULL, "");
        if (token == NULL)
        {
            strcpy(response, "ERROR: Invalid UPDATE format\n");
            send(client_socket, response, strlen(response), 0);
            return;
        }

        strcpy(value, token);
        handle_update(client_socket, key, value_size, value);
    }
    else if (strcmp(command, "DELETE") == 0)
    {
        if (parsed < 2)
        {
            strcpy(response, "ERROR: Invalid DELETE format\n");
            send(client_socket, response, strlen(response), 0);
            return;
        }
        handle_delete(client_socket, key);
    }
    else
    {
        strcpy(response, "ERROR: Unknown command\n");
        send(client_socket, response, strlen(response), 0);
    }
}

// ============================================================================
// CLIENT HANDLING (Same as before)
// ============================================================================

/*
 * handle_client() - Handle communication with a client
 *
 * Same implementation as before - receives and processes commands in a loop
 *
 * Thread Safety: Multiple worker threads can call this simultaneously with
 *               different client sockets. Each socket is unique, so no conflicts.
 */
void handle_client(int client_socket)
{
    char buffer[BUFFER_SIZE];
    int bytes_received;

    printf("[Worker Thread %lu] Now serving client socket %d\n",
           pthread_self(), client_socket);

    while (1)
    {
        bytes_received = recv(client_socket, buffer, BUFFER_SIZE - 1, 0);

        if (bytes_received <= 0)
        {
            printf("[Worker Thread %lu] Client socket %d disconnected\n",
                   pthread_self(), client_socket);
            break;
        }

        buffer[bytes_received] = '\0';

        if (buffer[bytes_received - 1] == '\n')
        {
            buffer[bytes_received - 1] = '\0';
        }

        printf("[Worker Thread %lu] Socket %d - Command: %s\n",
               pthread_self(), client_socket, buffer);

        process_command(client_socket, buffer);
    }

    close(client_socket);

    printf("[Worker Thread %lu] Finished serving socket %d. Ready for next client.\n",
           pthread_self(), client_socket);
}

// ============================================================================
// WORKER THREAD FUNCTION
// ============================================================================

/*
 * worker_thread() - Main function for worker threads
 *
 * Parameters:
 *   - arg (void*): Not used (can pass worker ID if needed)
 *
 * Returns: (void*) NULL
 *
 * Purpose: This is the main loop for each worker thread in the pool.
 *          Workers continuously fetch clients from the queue and serve them.
 *
 * How it works:
 * 1. Loop forever (while server is running)
 * 2. Dequeue a client socket (blocks if queue is empty)
 * 3. If valid socket, serve the client
 * 4. When client disconnects, go back to step 2
 * 5. Exit when server shuts down
 *
 * Key Difference from Thread-per-Client:
 * - Thread-per-Client: Thread created for each client, exits after serving
 * - Thread Pool: Thread is REUSED for multiple clients sequentially
 *
 * Benefits:
 * - No thread creation overhead for each client
 * - Fixed number of threads (predictable resource usage)
 * - Better scalability
 *
 * Thread Safety: Each worker operates independently. Queue access is
 *               synchronized by queue's internal mutex and condition variables.
 */
void *worker_thread(void *arg)
{
    // Cast argument (not used in this implementation, but could pass worker ID)
    (void)arg; // Suppress unused parameter warning

    printf("[Worker Thread %lu] Started and waiting for clients...\n", pthread_self());

    // Main worker loop - runs until server shuts down
    while (server_running)
    {
        // Fetch the next client from the queue
        // This blocks if queue is empty, waiting for main thread to enqueue a client
        int client_socket = queue_dequeue();

        // Check if server is shutting down
        if (client_socket == -1)
        {
            // Signal to exit (server shutting down)
            break;
        }

        // Serve this client
        // This blocks until the client disconnects
        handle_client(client_socket);

        // Client is done - loop back to get the next client
        // This is the KEY difference: we REUSE the thread!
    }

    printf("[Worker Thread %lu] Exiting...\n", pthread_self());
    return NULL;
}

// ============================================================================
// MAIN FUNCTION
// ============================================================================

/*
 * main() - Entry point of the thread pool server
 *
 * Purpose: Initialize everything, create worker thread pool, accept clients
 *
 * How it works:
 * 1. Initialize KV store and mutexes
 * 2. Initialize the client queue
 * 3. Create the thread pool (THREAD_POOL_SIZE workers)
 * 4. Create and bind server socket
 * 5. Listen for connections
 * 6. Loop forever:
 *    a. Accept a client connection
 *    b. Enqueue the client socket
 *    c. A worker thread will automatically pick it up
 *    d. Main thread immediately goes back to accept next client
 *
 * Key Difference from Thread-per-Client:
 * - Thread-per-Client: accept() → pthread_create() → detach → accept()
 * - Thread Pool: accept() → enqueue() → accept() (threads already exist!)
 *
 * Benefits:
 * - Much faster (no thread creation per client)
 * - More scalable (fixed thread count)
 * - Better resource management
 */
int main(int argc, char *argv[])
{
    // Check command line arguments
    if (argc != 3)
    {
        printf("Usage: %s <IP address> <port>\n", argv[0]);
        return 1;
    }

    // ========================================================================
    // STEP 1: Initialize KV store and mutex
    // ========================================================================
    init_kv_store();

    if (pthread_mutex_init(&kv_store_mutex, NULL) != 0)
    {
        printf("ERROR: KV store mutex initialization failed\n");
        return 1;
    }

    // ========================================================================
    // STEP 2: Initialize the client queue
    // ========================================================================
    queue_init();
    printf("Client queue initialized (size: %d)\n", QUEUE_SIZE);

    // ========================================================================
    // STEP 3: Create the worker thread pool
    // ========================================================================
    pthread_t thread_pool[THREAD_POOL_SIZE];

    printf("Creating worker thread pool (%d threads)...\n", THREAD_POOL_SIZE);

    for (int i = 0; i < THREAD_POOL_SIZE; i++)
    {
        if (pthread_create(&thread_pool[i], NULL, worker_thread, NULL) != 0)
        {
            printf("ERROR: Failed to create worker thread %d\n", i);
            return 1;
        }
    }

    printf("Worker thread pool created successfully!\n");

    // ========================================================================
    // STEP 4: Create server socket
    // ========================================================================
    int server_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket < 0)
    {
        printf("ERROR: Could not create socket\n");
        return 1;
    }

    // Allow socket reuse (helpful during development)
    int opt = 1;
    setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    // ========================================================================
    // STEP 5: Bind socket to address and port
    // ========================================================================
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = inet_addr(argv[1]);
    server_addr.sin_port = htons(atoi(argv[2]));

    if (bind(server_socket, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
    {
        printf("ERROR: Bind failed\n");
        close(server_socket);
        return 1;
    }

    // ========================================================================
    // STEP 6: Listen for connections
    // ========================================================================
    if (listen(server_socket, 10) < 0)
    {
        printf("ERROR: Listen failed\n");
        close(server_socket);
        return 1;
    }

    printf("\n");
    printf("=======================================================\n");
    printf("  Thread Pool KV Server started on %s:%s\n", argv[1], argv[2]);
    printf("  Worker threads: %d\n", THREAD_POOL_SIZE);
    printf("  Queue capacity: %d\n", QUEUE_SIZE);
    printf("  Waiting for connections...\n");
    printf("=======================================================\n");
    printf("\n");

    // ========================================================================
    // STEP 7: Main accept loop
    // ========================================================================
    while (1)
    {
        struct sockaddr_in client_addr;
        socklen_t client_addr_len = sizeof(client_addr);

        // Accept a new client connection
        // This blocks until a client connects
        int client_socket = accept(server_socket, (struct sockaddr *)&client_addr, &client_addr_len);

        if (client_socket < 0)
        {
            printf("ERROR: Accept failed\n");
            continue;
        }

        printf("[Main Thread] Accepted new client (socket %d)\n", client_socket);

        // Add client to the queue
        // A worker thread will automatically pick it up
        // This may block if queue is full (waiting for space)
        queue_enqueue(client_socket);

        // Main thread immediately goes back to accept() for next client
        // No need to create threads - they already exist!
    }

    // Cleanup (never reached in current implementation, but good practice)
    close(server_socket);
    pthread_mutex_destroy(&kv_store_mutex);
    pthread_mutex_destroy(&client_queue.mutex);
    pthread_cond_destroy(&client_queue.not_empty);
    pthread_cond_destroy(&client_queue.not_full);

    return 0;
}
