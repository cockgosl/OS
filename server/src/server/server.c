#include "server/server.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>

static void read_commands(int command_fd) {
    while (true) {
        // Rebuild the set because select leaves only ready descriptors in it.
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(command_fd, &read_fds);

        if (select(command_fd + 1, &read_fds, NULL, NULL, NULL) == -1) {
            if (errno == EINTR)
                continue;
            perror("select");
            return;
        }
        if (!FD_ISSET(command_fd, &read_fds))
            continue;

        char buffer[4096];
        const ssize_t bytes_read = read(command_fd, buffer, sizeof(buffer));
        if (bytes_read == -1) {
            if (errno == EINTR)
                continue;
            perror("read");
            return;
        }
        const size_t size = (size_t)bytes_read;
        if (fwrite(buffer, 1, size, stdout) != size || fflush(stdout) == EOF) {
            perror("stdout");
            return;
        }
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
