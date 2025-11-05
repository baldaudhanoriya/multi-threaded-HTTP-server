/*
 * KV-CLIENT.C - Key-Value Client Implementation
 *
 * This program implements a TCP client that connects to a KV server.
 * It supports two modes of operation:
 *   1. Interactive mode: User types commands and sees results immediately
 *   2. Batch mode: Commands are read from a file and executed sequentially
 *
 * The client sends commands to manipulate key-value pairs on the server.
 */

// ============================================================================
// HEADER FILES (Libraries we need to include)
// ============================================================================

#include <stdio.h>      // Standard Input/Output - for printf, scanf, fgets, etc.
#include <stdlib.h>     // Standard library - for malloc, exit, atoi, etc.
#include <string.h>     // String manipulation - for strcmp, strlen, strcpy, strchr, etc.
#include <unistd.h>     // UNIX standard functions - for close(), read(), write()
#include <sys/socket.h> // Socket programming - for socket(), connect(), send(), recv()
#include <netinet/in.h> // Internet address structures - for sockaddr_in
#include <arpa/inet.h>  // Internet operations - for inet_addr(), htons()

// ============================================================================
// CONSTANTS (Fixed values used throughout the program)
// ============================================================================

// BUFFER_SIZE: Maximum size of buffers for commands and responses
// Data type: Integer constant
// Purpose: Defines how much data we can handle at once
#define BUFFER_SIZE 1024

// ============================================================================
// GLOBAL VARIABLES (Variables accessible throughout the program)
// ============================================================================

/*
 * server_socket - The socket connection to the server
 *
 * Data type: int (Linux socket file descriptor)
 * Initial value: -1 (indicating no valid socket connection)
 *
 * Purpose: Stores the socket file descriptor we use to communicate with the server.
 *          -1 means we're not connected.
 *
 * Why global: Many functions need to use this socket to communicate with the server.
 */
int server_socket = -1;

/*
 * connected - Flag indicating if we have an active connection
 *
 * Data type: Integer (used as a boolean: 0 = false, non-zero = true)
 * Initial value: 0 (not connected)
 *
 * Purpose: Tracks whether we currently have a connection to a server.
 *          Prevents connecting to multiple servers simultaneously.
 *
 * Why global: Many functions need to check if we're connected before executing.
 */
int connected = 0;

// ============================================================================
// FUNCTION IMPLEMENTATIONS - Command Handlers
// ============================================================================

/*
 * cmd_connect() - Connect to a KV server
 *
 * Parameters:
 *   - ip (char*): String containing the server's IP address (e.g., "127.0.0.1")
 *   - port (int): The port number where the server is listening
 *
 * Returns: void (nothing)
 *
 * Purpose: Establishes a TCP connection to the specified server.
 *          Only one connection can be active at a time.
 *
 * How it works:
 * 1. Check if already connected (error if yes)
 * 2. Create a new socket
 * 3. Prepare the server address structure with IP and port
 * 4. Connect to the server
 * 5. Update global variables to reflect connected state
 * 6. Print "OK" on success or error message on failure
 */
void cmd_connect(char *ip, int port)
{
    // Check if we're already connected to a server
    // We only allow one active connection at a time
    if (connected)
    {
        printf("ERROR: Already connected to a server\n");
        return; // Exit function early
    }

    // sockaddr_in: Structure to hold server address information
    struct sockaddr_in server_addr;

    // Create a socket for TCP communication
    // AF_INET = IPv4, SOCK_STREAM = TCP (reliable, connection-oriented)
    server_socket = socket(AF_INET, SOCK_STREAM, 0);

    // Check if socket creation failed
    if (server_socket < 0)
    {
        printf("ERROR: Could not create socket\n");
        return;
    }

    // Prepare the server address structure
    // This tells the socket where to connect

    server_addr.sin_family = AF_INET; // IPv4 address family

    // inet_addr() converts string IP (e.g., "127.0.0.1") to binary format
    server_addr.sin_addr.s_addr = inet_addr(ip);

    // htons() converts port number to network byte order (big-endian)
    server_addr.sin_port = htons(port);

    // connect() establishes a connection to the server
    // Parameters: socket, server address, address size
    // Returns: 0 on success, negative on failure
    if (connect(server_socket, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
    {
        printf("ERROR: Connection failed\n");
        close(server_socket); // Close the socket we created
        server_socket = -1;   // Reset to invalid
        return;
    }

    // Connection successful! Update our state
    connected = 1;  // Set connected flag to true
    printf("OK\n"); // Print success message
}

/*
 * cmd_disconnect() - Disconnect from the server
 *
 * Parameters: None
 * Returns: void (nothing)
 *
 * Purpose: Closes the active connection to the server.
 *
 * How it works:
 * 1. Check if we're connected (error if not)
 * 2. Close the socket
 * 3. Reset global variables to indicate disconnected state
 * 4. Print "OK" on success
 */
void cmd_disconnect()
{
    // Check if we're actually connected
    if (!connected)
    {
        printf("ERROR: Not connected to any server\n");
        return;
    }

    // Close the socket connection
    close(server_socket);

    // Reset our global variables to indicate we're disconnected
    server_socket = -1; // Mark socket as invalid
    connected = 0;      // Set connected flag to false

    printf("OK\n"); // Print success message
}

/*
 * cmd_create() - Send a CREATE command to the server
 *
 * Parameters:
 *   - key (int): The key for the new key-value pair
 *   - value_size (int): The size of the value in bytes
 *   - value (char*): Pointer to the value string
 *
 * Returns: void (nothing)
 *
 * Purpose: Creates a new key-value pair on the server.
 *          The server will reject this if the key already exists.
 *
 * Communication protocol:
 * 1. Client sends: "CREATE <key> <value_size>\n"
 * 2. Client sends: <value_size> bytes of the value data
 * 3. Server responds: "OK\n" or "ERROR: <message>\n"
 *
 * How it works:
 * 1. Check if connected
 * 2. Format and send the CREATE command
 * 3. Send the value data (may take multiple sends)
 * 4. Receive and display the server's response
 */
void cmd_create(int key, int value_size, char *value)
{
    // Check if we're connected to a server
    if (!connected)
    {
        printf("ERROR: Not connected to any server\n");
        return;
    }

    // Prepare the command string
    // Format: "CREATE <key> <value_size>\n"
    char command[BUFFER_SIZE];
    snprintf(command, BUFFER_SIZE, "CREATE %d %d\n", key, value_size);

    // Send the command to the server
    // send() returns number of bytes sent, or negative on error
    if (send(server_socket, command, strlen(command), 0) < 0)
    {
        printf("ERROR: Failed to send command\n");
        return;
    }

    // Send the value data
    // We may need multiple send() calls if the value is large
    // total_sent tracks how many bytes we've sent so far
    int total_sent = 0;

    while (total_sent < value_size)
    {
        // send() sends data over the socket
        // Parameters: socket, data buffer, number of bytes to send, flags
        // We send starting from (value + total_sent) to continue where we left off
        int sent = send(server_socket, value + total_sent, value_size - total_sent, 0);

        // Check if send failed
        if (sent < 0)
        {
            printf("ERROR: Failed to send value\n");
            return;
        }

        // Add to our running total
        total_sent += sent;
    }

    // Receive the server's response
    char response[BUFFER_SIZE];

    // recv() receives data from the server
    // Parameters: socket, buffer to store data, max bytes to receive, flags
    // Returns: number of bytes received, or <= 0 on error
    int bytes_received = recv(server_socket, response, BUFFER_SIZE - 1, 0);

    if (bytes_received > 0)
    {
        // Add null terminator to make it a proper C string
        response[bytes_received] = '\0';

        // Print the server's response (either "OK\n" or "ERROR: ...\n")
        printf("%s", response);
    }
}

/*
 * cmd_read() - Send a READ command to the server
 *
 * Parameters:
 *   - key (int): The key to look up
 *
 * Returns: void (nothing)
 *
 * Purpose: Retrieves the value associated with a key from the server.
 *
 * Communication protocol:
 * 1. Client sends: "READ <key>\n"
 * 2. Server responds: "VALUE: <value>\n" or "ERROR: <message>\n"
 *
 * How it works:
 * 1. Check if connected
 * 2. Format and send the READ command
 * 3. Receive and display the server's response
 */
void cmd_read(int key)
{
    // Check if we're connected to a server
    if (!connected)
    {
        printf("ERROR: Not connected to any server\n");
        return;
    }

    // Prepare the command string
    // Format: "READ <key>\n"
    char command[BUFFER_SIZE];
    snprintf(command, BUFFER_SIZE, "READ %d\n", key);

    // Send the command to the server
    if (send(server_socket, command, strlen(command), 0) < 0)
    {
        printf("ERROR: Failed to send command\n");
        return;
    }

    // Receive the server's response
    char response[BUFFER_SIZE];
    int bytes_received = recv(server_socket, response, BUFFER_SIZE - 1, 0);

    if (bytes_received > 0)
    {
        // Add null terminator
        response[bytes_received] = '\0';

        // Print the response (either "VALUE: ...\n" or "ERROR: ...\n")
        printf("%s", response);
    }
}

/*
 * cmd_update() - Send an UPDATE command to the server
 *
 * Parameters:
 *   - key (int): The key to update
 *   - value_size (int): The size of the new value in bytes
 *   - value (char*): Pointer to the new value string
 *
 * Returns: void (nothing)
 *
 * Purpose: Updates the value of an existing key on the server.
 *          The key must already exist (server returns error if it doesn't).
 *
 * Communication protocol:
 * 1. Client sends: "UPDATE <key> <value_size>\n"
 * 2. Client sends: <value_size> bytes of the new value data
 * 3. Server responds: "OK\n" or "ERROR: <message>\n"
 *
 * How it works:
 * 1. Check if connected
 * 2. Format and send the UPDATE command
 * 3. Send the new value data (may take multiple sends)
 * 4. Receive and display the server's response
 */
void cmd_update(int key, int value_size, char *value)
{
    // Check if we're connected to a server
    if (!connected)
    {
        printf("ERROR: Not connected to any server\n");
        return;
    }

    // Prepare the command string
    // Format: "UPDATE <key> <value_size>\n"
    char command[BUFFER_SIZE];
    snprintf(command, BUFFER_SIZE, "UPDATE %d %d\n", key, value_size);

    // Send the command to the server
    if (send(server_socket, command, strlen(command), 0) < 0)
    {
        printf("ERROR: Failed to send command\n");
        return;
    }

    // Send the new value data
    // Same pattern as cmd_create() - may need multiple sends
    int total_sent = 0;

    while (total_sent < value_size)
    {
        int sent = send(server_socket, value + total_sent, value_size - total_sent, 0);
        if (sent < 0)
        {
            printf("ERROR: Failed to send value\n");
            return;
        }
        total_sent += sent;
    }

    // Receive the server's response
    char response[BUFFER_SIZE];
    int bytes_received = recv(server_socket, response, BUFFER_SIZE - 1, 0);

    if (bytes_received > 0)
    {
        response[bytes_received] = '\0';
        printf("%s", response);
    }
}

/*
 * cmd_delete() - Send a DELETE command to the server
 *
 * Parameters:
 *   - key (int): The key to delete
 *
 * Returns: void (nothing)
 *
 * Purpose: Deletes a key-value pair from the server.
 *
 * Communication protocol:
 * 1. Client sends: "DELETE <key>\n"
 * 2. Server responds: "OK\n" or "ERROR: <message>\n"
 *
 * How it works:
 * 1. Check if connected
 * 2. Format and send the DELETE command
 * 3. Receive and display the server's response
 */
void cmd_delete(int key)
{
    // Check if we're connected to a server
    if (!connected)
    {
        printf("ERROR: Not connected to any server\n");
        return;
    }

    // Prepare the command string
    // Format: "DELETE <key>\n"
    char command[BUFFER_SIZE];
    snprintf(command, BUFFER_SIZE, "DELETE %d\n", key);

    // Send the command to the server
    if (send(server_socket, command, strlen(command), 0) < 0)
    {
        printf("ERROR: Failed to send command\n");
        return;
    }

    // Receive the server's response
    char response[BUFFER_SIZE];
    int bytes_received = recv(server_socket, response, BUFFER_SIZE - 1, 0);

    if (bytes_received > 0)
    {
        response[bytes_received] = '\0';
        printf("%s", response);
    }
}

// ============================================================================
// COMMAND PARSING AND ROUTING
// ============================================================================

/*
 * process_command() - Parse and execute a user command
 *
 * Parameters:
 *   - line (char*): A string containing the user's command
 *                   Format examples:
 *                     "connect 127.0.0.1 8080"
 *                     "create 1 5 hello"
 *                     "read 1"
 *
 * Returns: void (nothing)
 *
 * Purpose: This function acts as the command interpreter/router.
 *          It parses the user's command string and calls the appropriate
 *          cmd_*() function to execute it.
 *
 * Supported commands:
 *   - connect <ip> <port>
 *   - disconnect
 *   - create <key> <value-size> <value>
 *   - read <key>
 *   - update <key> <value-size> <value>
 *   - delete <key>
 *   - exit / quit
 *
 * How it works:
 * 1. Parse the first word to determine the command type
 * 2. For each command type, parse the remaining arguments
 * 3. Call the appropriate cmd_*() function with the parsed arguments
 * 4. Handle any parsing errors
 */
void process_command(char *line)
{
    // Variables to store parsed command parts
    char cmd[20];              // The command name (connect, create, etc.)
    char ip[50];               // IP address (for connect command)
    int port, key, value_size; // Numeric arguments
    char value[BUFFER_SIZE];   // Value data (for create/update commands)

    // Parse the first word (the command name)
    sscanf(line, "%s", cmd);

    // Check which command it is and parse accordingly
    // strcmp() returns 0 if strings are equal

    if (strcmp(cmd, "connect") == 0)
    {
        // Parse: "connect <ip> <port>"
        // sscanf returns the number of successfully parsed items
        if (sscanf(line, "%s %s %d", cmd, ip, &port) == 3)
        {
            cmd_connect(ip, port);
        }
        else
        {
            printf("ERROR: Invalid connect command\n");
        }
    }
    else if (strcmp(cmd, "disconnect") == 0)
    {
        // No arguments needed for disconnect
        cmd_disconnect();
    }
    else if (strcmp(cmd, "create") == 0)
    {
        // Parse: "create <key> <value-size> <value>"
        // This is complex because the value might contain spaces
        // We need to manually parse it

        char *ptr = line; // Pointer to traverse the command string

        // Skip the word "create"
        ptr = strchr(ptr, ' '); // strchr finds the first space character
        if (!ptr)
        {
            printf("ERROR: Invalid create command\n");
            return;
        }
        ptr++; // Move past the space to the next part

        // Parse the key (an integer)
        key = atoi(ptr); // atoi converts string to integer

        // Find the next space
        ptr = strchr(ptr, ' ');
        if (!ptr)
        {
            printf("ERROR: Invalid create command\n");
            return;
        }
        ptr++;

        // Parse the value_size (an integer)
        value_size = atoi(ptr);

        // Find the next space
        ptr = strchr(ptr, ' ');
        if (!ptr)
        {
            printf("ERROR: Invalid create command\n");
            return;
        }
        ptr++;

        // The rest of the line is the value
        // Use strncpy to copy exactly value_size characters
        strncpy(value, ptr, value_size);
        value[value_size] = '\0'; // Add null terminator

        cmd_create(key, value_size, value);
    }
    else if (strcmp(cmd, "read") == 0)
    {
        // Parse: "read <key>"
        if (sscanf(line, "%s %d", cmd, &key) == 2)
        {
            cmd_read(key);
        }
        else
        {
            printf("ERROR: Invalid read command\n");
        }
    }
    else if (strcmp(cmd, "update") == 0)
    {
        // Parse: "update <key> <value-size> <value>"
        // Similar to create command parsing

        char *ptr = line;

        // Skip "update"
        ptr = strchr(ptr, ' ');
        if (!ptr)
        {
            printf("ERROR: Invalid update command\n");
            return;
        }
        ptr++;

        // Get key
        key = atoi(ptr);
        ptr = strchr(ptr, ' ');
        if (!ptr)
        {
            printf("ERROR: Invalid update command\n");
            return;
        }
        ptr++;

        // Get value_size
        value_size = atoi(ptr);
        ptr = strchr(ptr, ' ');
        if (!ptr)
        {
            printf("ERROR: Invalid update command\n");
            return;
        }
        ptr++;

        // Rest is the value
        strncpy(value, ptr, value_size);
        value[value_size] = '\0';

        cmd_update(key, value_size, value);
    }
    else if (strcmp(cmd, "delete") == 0)
    {
        // Parse: "delete <key>"
        if (sscanf(line, "%s %d", cmd, &key) == 2)
        {
            cmd_delete(key);
        }
        else
        {
            printf("ERROR: Invalid delete command\n");
        }
    }
    else if (strcmp(cmd, "exit") == 0 || strcmp(cmd, "quit") == 0)
    {
        // Exit the program
        // First disconnect if we're connected
        if (connected)
        {
            cmd_disconnect();
        }
        exit(0); // Terminate the program with success code
    }
    else
    {
        // Unknown command
        printf("ERROR: Unknown command\n");
    }
}

// ============================================================================
// MODE FUNCTIONS (Interactive and Batch)
// ============================================================================

/*
 * interactive_mode() - Run the client in interactive mode
 *
 * Parameters: None
 * Returns: void (nothing)
 *
 * Purpose: Provides an interactive command-line interface where the user
 *          can type commands and see results immediately.
 *
 * How it works:
 * 1. Print welcome message and list of available commands
 * 2. Enter infinite loop:
 *    a. Display prompt (">")
 *    b. Read a line of input from the user
 *    c. Remove trailing newline character
 *    d. Skip empty lines
 *    e. Process the command
 * 3. Loop continues until user types "exit" or closes input (Ctrl+C)
 */
void interactive_mode()
{
    // Buffer to store the user's input line
    char line[BUFFER_SIZE];

    // Print welcome message and instructions
    printf("KV Client (Interactive Mode)\n");
    printf("Commands: connect, disconnect, create, read, update, delete, exit\n\n");

    // Infinite loop - keeps prompting for commands
    while (1)
    {
        // Display prompt
        printf("> ");

        // fgets() reads a line of input from stdin (keyboard)
        // Parameters: buffer to store input, max size, input stream
        // Returns: pointer to buffer on success, NULL on error or EOF
        if (fgets(line, BUFFER_SIZE, stdin) == NULL)
        {
            break; // Exit loop if input ends (Ctrl+D or error)
        }

        // Remove trailing newline character that fgets() includes
        // strcspn() finds the position of the newline character
        // We replace it with null terminator
        line[strcspn(line, "\n")] = '\0';

        // Skip empty lines (user just pressed Enter)
        if (strlen(line) == 0)
        {
            continue; // Go to next iteration of loop
        }

        // Process the command
        process_command(line);
    }
}

/*
 * batch_mode() - Run the client in batch mode
 *
 * Parameters:
 *   - filename (char*): The name of the file containing commands
 *
 * Returns: void (nothing)
 *
 * Purpose: Reads commands from a file and executes them sequentially.
 *          Useful for testing or automation.
 *
 * File format: One command per line, same format as interactive mode.
 *
 * How it works:
 * 1. Open the file
 * 2. Read each line from the file
 * 3. Remove trailing newline
 * 4. Skip empty lines
 * 5. Print and execute the command
 * 6. Continue until end of file
 * 7. Close the file
 */
void batch_mode(char *filename)
{
    // Open the file for reading
    // fopen() opens a file
    // Parameters: filename, mode ("r" = read mode)
    // Returns: FILE pointer on success, NULL on error
    FILE *file = fopen(filename, "r");

    // Check if file opening failed
    if (!file)
    {
        printf("ERROR: Could not open file %s\n", filename);
        return;
    }

    // Buffer to store each line from the file
    char line[BUFFER_SIZE];

    // Print header message
    printf("KV Client (Batch Mode) - Reading from %s\n\n", filename);

    // Read and process each line from the file
    // fgets() returns NULL when it reaches end of file
    while (fgets(line, BUFFER_SIZE, file) != NULL)
    {
        // Remove trailing newline character
        line[strcspn(line, "\n")] = '\0';

        // Skip empty lines
        if (strlen(line) == 0)
        {
            continue;
        }

        // Print the command we're about to execute (for user to see)
        printf("Executing: %s\n", line);

        // Process the command
        process_command(line);
    }

    // Close the file
    // fclose() closes an open file and frees resources
    fclose(file);
}

// ============================================================================
// MAIN FUNCTION (Program entry point)
// ============================================================================

/*
 * main() - The entry point of the client program
 *
 * Parameters:
 *   - argc (int): Argument count - number of command line arguments
 *   - argv (char*[]): Argument vector - array of strings containing the arguments
 *                     argv[0] = program name
 *                     argv[1] = mode ("interactive" or "batch")
 *                     argv[2] = batch filename (only if mode is "batch")
 *
 * Returns: (int)
 *   - 0 if program exits successfully
 *   - 1 if there was an error
 *
 * Purpose: This is the main client function that:
 *          1. Validates command line arguments
 *          2. Initializes Windows Sockets (Winsock)
 *          3. Determines the mode (interactive or batch)
 *          4. Runs the appropriate mode function
 *          5. Cleans up before exiting
 *
 * Usage:
 *   Interactive: kv-client.exe interactive
 *   Batch:       kv-client.exe batch <filename>
 */
int main(int argc, char *argv[])
{
    // Check if user provided enough command line arguments
    // We need at least 2: program name and mode
    if (argc < 2)
    {
        // Print usage message and exit
        printf("Usage: %s <interactive|batch> [batch-file]\n", argv[0]);
        return 1; // Return 1 to indicate error
    }

    // ========================================================================
    // STEP 1: Determine and run the appropriate mode
    // ========================================================================
    // Note: Linux doesn't require socket initialization like Windows (no WSAStartup)

    // Check the first argument to determine which mode to run
    // strcmp() compares strings, returns 0 if equal

    if (strcmp(argv[1], "interactive") == 0)
    {
        // Run in interactive mode
        // User types commands and gets immediate responses
        interactive_mode();
    }
    else if (strcmp(argv[1], "batch") == 0)
    {
        // Run in batch mode
        // Commands are read from a file

        // Check if user provided the filename
        if (argc < 3)
        {
            printf("ERROR: Batch mode requires a filename\n");
            return 1;
        }

        // Run batch mode with the specified file
        // argv[2] contains the filename
        batch_mode(argv[2]);
    }
    else
    {
        // Invalid mode specified
        printf("ERROR: Invalid mode. Use 'interactive' or 'batch'\n");
        return 1;
    }

    // ========================================================================
    // STEP 2: Clean up before exiting
    // ========================================================================

    // If we're still connected to a server, disconnect
    if (connected)
    {
        cmd_disconnect();
    }

    return 0; // Exit successfully
}
