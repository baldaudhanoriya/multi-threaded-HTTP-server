# Makefile for Thread Pool KV Server and Client

CC = gcc
CFLAGS = -Wall -Wextra -g
PTHREAD_FLAG = -lpthread

SERVER = kv-server-threadpool
CLIENT = kv-client

SERVER_SRC = kv-server-threadpool.c
CLIENT_SRC = kv-client.c

DEFAULT_IP = 127.0.0.1
DEFAULT_PORT = 8080

# Default target
all: $(SERVER) $(CLIENT)
	@echo ""
	@echo "✅ Compilation complete!"
	@echo ""
	@echo "Thread Pool KV Server - Efficient concurrent server design"
	@echo ""
	@echo "To run the server:"
	@echo "  ./$(SERVER) $(DEFAULT_IP) $(DEFAULT_PORT)"
	@echo ""
	@echo "To run a client:"
	@echo "  ./$(CLIENT) interactive"
	@echo ""

# Compile thread pool server
$(SERVER): $(SERVER_SRC)
	@echo "🔨 Compiling thread pool server..."
	$(CC) $(CFLAGS) -o $(SERVER) $(SERVER_SRC) $(PTHREAD_FLAG)
	@echo "✅ Server compiled successfully!"

# Compile client
$(CLIENT): $(CLIENT_SRC)
	@echo "🔨 Compiling client..."
	$(CC) $(CFLAGS) -o $(CLIENT) $(CLIENT_SRC)
	@echo "✅ Client compiled successfully!"

# Compile only server
server: $(SERVER)

# Compile only client
client: $(CLIENT)

# Clean
clean:
	@echo "🧹 Cleaning up..."
	rm -f $(SERVER) $(CLIENT)
	@echo "✅ Clean complete!"

# Run server
run-server: $(SERVER)
	@echo "🚀 Starting thread pool KV server..."
	@echo "   Workers: 10 threads"
	@echo "   Queue capacity: 50"
	@echo "   Press Ctrl+C to stop"
	@echo ""
	./$(SERVER) $(DEFAULT_IP) $(DEFAULT_PORT)

# Run interactive client
run-client: $(CLIENT)
	@echo "🚀 Starting interactive client..."
	@echo ""
	./$(CLIENT) interactive

# Run batch client
run-batch: $(CLIENT)
	@echo "🚀 Running batch client..."
	@echo ""
	./$(CLIENT) batch test_commands.txt

# Help
help:
	@echo "Thread Pool KV Server - Makefile"
	@echo ""
	@echo "Available targets:"
	@echo "  make              - Compile server and client"
	@echo "  make server       - Compile only the server"
	@echo "  make client       - Compile only the client"
	@echo "  make clean        - Remove executables"
	@echo "  make run-server   - Compile and run server"
	@echo "  make run-client   - Compile and run interactive client"
	@echo "  make run-batch    - Compile and run batch client"
	@echo "  make test         - Run basic functionality test"
	@echo "  make stress       - Run stress test"
	@echo "  make help         - Show this help"
	@echo ""

# Basic test
test: $(SERVER) $(CLIENT)
	@echo "🧪 Running basic functionality test..."
	@echo "   This will start the server and run a batch client"
	@echo ""
	@echo "Starting server in background..."
	./$(SERVER) $(DEFAULT_IP) $(DEFAULT_PORT) &
	@SERVER_PID=$$!; \
	sleep 2; \
	echo "Running batch client..."; \
	./$(CLIENT) batch test_commands.txt; \
	echo "Stopping server..."; \
	kill $$SERVER_PID; \
	echo "✅ Test complete!"

# Stress test helper
stress: $(CLIENT)
	@echo "🔥 Stress test - 20 concurrent batch clients"
	@echo "   Make sure server is running first!"
	@echo "   Press Ctrl+C to stop"
	@echo ""
	@for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do \
		./$(CLIENT) batch test_commands.txt & \
		echo "Started client $$i"; \
	done; \
	wait; \
	echo "✅ All 20 clients completed!"

.PHONY: all server client clean run-server run-client run-batch help test stress
