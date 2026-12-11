#define _POSIX_C_SOURCE 200809L

#include "snapshot_diff.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum snapshot_diff_result compare_snapshot_files(const char* old_path,
                                                 const char* new_path) {
    /* diff treats a lone dash as standard input even after --. */
    const char* old_operand = strcmp(old_path, "-") == 0 ? "./-" : old_path;
    const char* new_operand = strcmp(new_path, "-") == 0 ? "./-" : new_path;

    pid_t child = fork();
    if (child == -1) {
        perror("Could not start diff");
        return SNAPSHOT_DIFF_ERROR;
    }
    if (child == 0) {
        execlp("diff", "diff", "-u", "--", old_operand, new_operand, (char*)NULL);
        _exit(127);
    }

    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        perror("Could not wait for diff");
        return SNAPSHOT_DIFF_ERROR;
    }
    if (WIFSIGNALED(status)) {
        fprintf(stderr, "diff terminated by signal %d\n", WTERMSIG(status));
        return SNAPSHOT_DIFF_ERROR;
    }
    if (!WIFEXITED(status))
        return SNAPSHOT_DIFF_ERROR;

    switch (WEXITSTATUS(status)) {
    case SNAPSHOT_DIFF_EQUAL:
        return SNAPSHOT_DIFF_EQUAL;
    case SNAPSHOT_DIFF_CHANGED:
        return SNAPSHOT_DIFF_CHANGED;
    case SNAPSHOT_DIFF_ERROR:
        return SNAPSHOT_DIFF_ERROR;
    case 127:
        fprintf(stderr, "Could not execute diff\n");
        return SNAPSHOT_DIFF_ERROR;
    default:
        fprintf(stderr, "diff exited with status %d\n", WEXITSTATUS(status));
        return SNAPSHOT_DIFF_ERROR;
    }
}
