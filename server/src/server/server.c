#define _POSIX_C_SOURCE 200809L

#include "server/server.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    MAX_CLIENTS = 64,
    MAX_COMMAND_SIZE = 4096,
};

struct client {
    int tx_fd;
    int rx_fd;
};

static int open_client_fifo(const char* path) {
    const int fd = open(path, O_RDWR);
    if (fd == -1) {
        perror(path);
        return -1;
    }

    struct stat status;
    if (fstat(fd, &status) == -1) {
        perror(path);
        close(fd);
        return -1;
    }
    if (!S_ISFIFO(status.st_mode)) {
        fprintf(stderr, "%s: expected a FIFO\n", path);
        close(fd);
        return -1;
    }
    return fd;
}

static bool register_client(char* line,
                            struct client* client) {
    const char* delimiters = " \t";
    char* next;
    const char* command = strtok_r(line, delimiters, &next);
    if (command == NULL || strcmp(command, "REGISTER") != 0)
        return false;

    const char* tx_path = strtok_r(NULL, delimiters, &next);
    const char* rx_path = strtok_r(NULL, delimiters, &next);
    if (tx_path == NULL || rx_path == NULL || strtok_r(NULL, delimiters, &next) != NULL) {
        fputs("Usage: REGISTER <tx> <rx>\n", stderr);
        return false;
    }

    const int tx_fd = open_client_fifo(tx_path);
    if (tx_fd == -1)
        return false;
    if (tx_fd >= FD_SETSIZE) {
        fputs("Client TX descriptor exceeds the range supported by fd_set\n", stderr);
        close(tx_fd);
        return false;
    }

    const int rx_fd = open_client_fifo(rx_path);
    if (rx_fd == -1) {
        close(tx_fd);
        return false;
    }

    const char ack[] = "ACK\n";
    ssize_t written;
    do {
        written = write(rx_fd, ack, sizeof(ack) - 1);
    } while (written == -1 && errno == EINTR);

    if (written != (ssize_t)(sizeof(ack) - 1)) {
        if (written == -1)
            perror("write ACK");
        else
            fputs("Incomplete ACK\n", stderr);
        close(rx_fd);
        close(tx_fd);
        return false;
    }

    client->tx_fd = tx_fd;
    client->rx_fd = rx_fd;
    return true;
}

static void read_commands(int command_fd) {
    struct client clients[MAX_CLIENTS];
    size_t client_count = 0;
    char line[MAX_COMMAND_SIZE + 1];
    size_t line_size = 0;
    bool line_too_long = false;

    while (true) {
        // Rebuild the set because select leaves only ready descriptors in it.
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(command_fd, &read_fds);

        if (select(command_fd + 1, &read_fds, NULL, NULL, NULL) == -1) {
            if (errno == EINTR)
                continue;
            perror("select");
            break;
        }
        if (!FD_ISSET(command_fd, &read_fds))
            continue;

        char buffer[4096];
        const ssize_t bytes_read = read(command_fd, buffer, sizeof(buffer));
        if (bytes_read == -1) {
            if (errno == EINTR)
                continue;
            perror("read");
            break;
        }
        for (ssize_t i = 0; i < bytes_read; ++i) {
            if (buffer[i] == '\n') {
                if (!line_too_long && memchr(line, '\0', line_size) == NULL) {
                    line[line_size] = '\0';
                    if (client_count == MAX_CLIENTS)
                        fputs("Client limit reached\n", stderr);
                    else if (register_client(line, &clients[client_count]))
                        ++client_count;
                }
                line_size = 0;
                line_too_long = false;
            } else if (line_size < MAX_COMMAND_SIZE) {
                line[line_size++] = buffer[i];
            } else {
                line_too_long = true;
            }
        }
    }

    for (size_t i = 0; i < client_count; ++i) {
        close(clients[i].rx_fd);
        close(clients[i].tx_fd);
    }
}

void run_server(const char* fifo_path) {
    if (mkfifo(fifo_path, S_IRUSR | S_IWUSR) == -1) {
        perror("mkfifo");
        return;
    }

    const int command_fd = open(fifo_path, O_RDWR);
    if (command_fd == -1) {
        perror("open");
    } else {
        if (command_fd >= FD_SETSIZE)
            fputs("FIFO descriptor exceeds the range supported by fd_set\n", stderr);
        else
            read_commands(command_fd);
        close(command_fd);
    }

    if (unlink(fifo_path) == -1)
        perror("unlink");
}
