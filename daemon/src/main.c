#include "file_processing.h"
#include "file_scan.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

static bool parse_pid(const char* argument,
                      long* pid) {
    char* end;
    errno = 0;
    long value = strtol(argument, &end, 10);
    if (argument[0] < '0' || argument[0] > '9' || *end != '\0' || errno == ERANGE || value <= 0 || value > INT_MAX)
        return false;

    *pid = value;
    return true;
}

static bool print_text_file_name(int directory_fd,
                                 const char* name) {
    enum file_kind kind = classify_file(directory_fd, name);
    if (kind == FILE_KIND_ERROR)
        return false;
    if (kind == FILE_KIND_BINARY)
        return true;

    if (printf("%s\n", name) < 0) {
        perror("Could not write a directory entry");
        return false;
    }
    return true;
}

int main(int argc,
         char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s PID\n", argv[0]);
        return EXIT_FAILURE;
    }

    long pid;
    if (!parse_pid(argv[1], &pid)) {
        fprintf(stderr, "Invalid PID: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    char* cwd = read_process_cwd(pid);
    if (cwd == NULL)
        return EXIT_FAILURE;

    if (puts(cwd) == EOF || fflush(stdout) == EOF) {
        perror("Could not write the working directory");
        free(cwd);
        return EXIT_FAILURE;
    }

    bool success = visit_regular_files(cwd, print_text_file_name);
    if (success && fflush(stdout) == EOF) {
        perror("Could not write the directory entries");
        success = false;
    }

    free(cwd);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
