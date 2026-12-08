#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>

int main(int argc,
         char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s PID\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char* arg = argv[1];
    char* end;
    errno = 0;
    long pid = strtol(arg, &end, 10);
    if (arg[0] < '0' || arg[0] > '9' || *end != '\0' || errno == ERANGE || pid <= 0 || pid > INT_MAX) {
        fprintf(stderr, "Invalid PID: %s\n", arg);
        return EXIT_FAILURE;
    }

    char path[100];
    int path_length = snprintf(path, sizeof(path), "/proc/%ld/cwd", pid);
    if (path_length < 0 || (size_t)path_length >= sizeof(path)) {
        fprintf(stderr, "Could not format the procfs path for PID %ld\n", pid);
        return EXIT_FAILURE;
    }

    const size_t initial_cwd_capacity = 100;
    size_t capacity = initial_cwd_capacity;
    char* cwd = NULL;
    ssize_t length;
    while (true) {
        char* buffer = realloc(cwd, capacity);
        if (buffer == NULL) {
            perror("Could not allocate a path buffer");
            free(cwd);
            return EXIT_FAILURE;
        }
        cwd = buffer;

        /* Leave room for the string terminator. */
        length = readlink(path, cwd, capacity - 1);
        if (length < 0) {
            perror(path);
            free(cwd);
            return EXIT_FAILURE;
        }
        if ((size_t)length < capacity - 1)
            break;
        if (capacity > (size_t)SSIZE_MAX / 2) {
            fprintf(stderr, "Working directory path is too long: %s\n", path);
            free(cwd);
            return EXIT_FAILURE;
        }
        capacity *= 2;
    }

    cwd[length] = '\0';
    if (puts(cwd) == EOF || fflush(stdout) == EOF) {
        perror("Could not write the working directory");
        free(cwd);
        return EXIT_FAILURE;
    }

    DIR* directory = opendir(cwd);
    if (directory == NULL) {
        perror("Could not open the working directory");
        free(cwd);
        return EXIT_FAILURE;
    }

    int status = EXIT_SUCCESS;
    while (true) {
        errno = 0;
        struct dirent* entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0) {
                perror("Could not read the working directory");
                status = EXIT_FAILURE;
            }
            break;
        }
        if (printf("%s\n", entry->d_name) < 0) {
            perror("Could not write a directory entry");
            status = EXIT_FAILURE;
            break;
        }
    }

    if (closedir(directory) == -1) {
        perror("Could not close the working directory");
        status = EXIT_FAILURE;
    }
    if (status == EXIT_SUCCESS && fflush(stdout) == EOF) {
        perror("Could not write the directory entries");
        status = EXIT_FAILURE;
    }

    free(cwd);
    return status;
}
