#define _POSIX_C_SOURCE 200809L

#include "file_processing.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static ssize_t read_encoding(int descriptor,
                             char* encoding,
                             size_t capacity) {
    size_t length = 0;
    while (length < capacity) {
        ssize_t count = read(descriptor, encoding + length, capacity - length);
        if (count < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (count == 0)
            break;
        length += (size_t)count;
    }
    return (ssize_t)length;
}

static enum file_kind classify_with_file(int input_fd,
                                         const char* name) {
    int output_pipe[2];
    if (pipe(output_pipe) == -1) {
        perror("Could not create a pipe for file");
        return FILE_KIND_ERROR;
    }

    pid_t child = fork();
    if (child == -1) {
        perror("Could not start file");
        close(output_pipe[0]);
        close(output_pipe[1]);
        return FILE_KIND_ERROR;
    }
    if (child == 0) {
        close(output_pipe[0]);
        if (dup2(input_fd, STDIN_FILENO) == -1 || dup2(output_pipe[1], STDOUT_FILENO) == -1)
            _exit(126);
        close(input_fd);
        close(output_pipe[1]);
        execlp("file", "file", "-E", "-b", "--mime-encoding", "-", (char*)NULL);
        _exit(127);
    }

    close(output_pipe[1]);
    char encoding[64];
    ssize_t length = read_encoding(output_pipe[0], encoding, sizeof(encoding) - 1);
    if (length < 0)
        perror("Could not read the encoding reported by file");
    close(output_pipe[0]);

    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        perror("Could not wait for file");
        return FILE_KIND_ERROR;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "Could not run file successfully for %s\n", name);
        return FILE_KIND_ERROR;
    }
    if (length < 0)
        return FILE_KIND_ERROR;

    encoding[length] = '\0';
    if (length < 2 || length == (ssize_t)sizeof(encoding) - 1 || strchr(encoding, '\n') != encoding + length - 1) {
        fprintf(stderr, "Unexpected encoding reported by file for %s\n", name);
        return FILE_KIND_ERROR;
    }
    encoding[length - 1] = '\0';
    return strcmp(encoding, "binary") == 0 ? FILE_KIND_BINARY : FILE_KIND_TEXT;
}

enum file_kind classify_file(int directory_fd,
                             const char* name) {
    int input_fd = openat(directory_fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (input_fd == -1) {
        perror(name);
        return FILE_KIND_ERROR;
    }

    struct stat info;
    if (fstat(input_fd, &info) == -1) {
        perror(name);
        close(input_fd);
        return FILE_KIND_ERROR;
    }
    if (!S_ISREG(info.st_mode)) {
        fprintf(stderr, "No longer a regular file: %s\n", name);
        close(input_fd);
        return FILE_KIND_ERROR;
    }

    enum file_kind kind = info.st_size == 0 ? FILE_KIND_TEXT : classify_with_file(input_fd, name);
    close(input_fd);
    return kind;
}
