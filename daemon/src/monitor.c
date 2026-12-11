#define _GNU_SOURCE

#include "monitor.h"
#include "file_processing.h"
#include "file_scan.h"
#include "monitor_timer.h"
#include "snapshot_diff.h"
#include "snapshot_restore.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct monitor_history {
    const char* directory;
    const char* workspace;
    char* latest_snapshot;
    uintmax_t latest_number;
    uintmax_t base_number;
    uintmax_t max_snapshots;
};

enum sample_result {
    SAMPLE_SAVED,
    SAMPLE_RETRY,
    SAMPLE_STOP,
};

enum timer_event {
    TIMER_TICK,
    TIMER_STOP,
    TIMER_ERROR,
};

static char* join_path(const char* directory,
                       const char* name) {
    char* path;
    if (asprintf(&path, "%s/%s", directory, name) < 0) {
        perror("Could not allocate a monitor path");
        return NULL;
    }
    return path;
}

static char* numbered_path(const char* directory,
                           const char* prefix,
                           uintmax_t number) {
    char* path;
    if (asprintf(&path, "%s/%s-%ju", directory, prefix, number) < 0) {
        perror("Could not allocate a numbered monitor path");
        return NULL;
    }
    return path;
}

static char* base_path(const struct monitor_history* history,
                       uintmax_t number) {
    if (number == 0)
        return join_path(history->directory, "base");
    return numbered_path(history->directory, "base", number);
}

static bool remove_tree(int parent_fd,
                        const char* name) {
    struct stat info;
    if (fstatat(parent_fd, name, &info, AT_SYMLINK_NOFOLLOW) == -1) {
        if (errno == ENOENT)
            return true;
        perror(name);
        return false;
    }
    if (!S_ISDIR(info.st_mode)) {
        if (unlinkat(parent_fd, name, 0) == 0)
            return true;
        perror(name);
        return false;
    }

    int fd = openat(parent_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd == -1) {
        perror(name);
        return false;
    }
    DIR* directory = fdopendir(fd);
    if (directory == NULL) {
        perror(name);
        close(fd);
        return false;
    }

    bool success = true;
    while (true) {
        errno = 0;
        struct dirent* entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0) {
                perror(name);
                success = false;
            }
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        if (!remove_tree(fd, entry->d_name))
            success = false;
    }
    if (closedir(directory) == -1) {
        perror(name);
        success = false;
    }
    if (success && unlinkat(parent_fd, name, AT_REMOVEDIR) == -1) {
        perror(name);
        success = false;
    }
    return success;
}

static bool copy_text_entry(int directory_fd,
                            const char* name,
                            void* context) {
    enum file_kind kind = classify_file(directory_fd, name);
    if (kind != FILE_KIND_TEXT)
        return kind == FILE_KIND_BINARY;

    const int* snapshot_fd = context;
    return copy_regular_file(directory_fd, *snapshot_fd, name);
}

static bool take_snapshot(long pid,
                          const char* path) {
    char* cwd = read_process_cwd(pid);
    if (cwd == NULL)
        return false;

    bool success = false;
    if (mkdir(path, 0700) == -1) {
        perror(path);
    } else {
        int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd == -1) {
            perror(path);
        } else {
            success = visit_regular_files(cwd, copy_text_entry, &fd);
            if (close(fd) == -1) {
                perror(path);
                success = false;
            }
        }
    }

    free(cwd);
    return success;
}

static bool publish_index(const struct monitor_history* history,
                          const char* base,
                          uintmax_t first,
                          uintmax_t last) {
    char* temporary = join_path(history->workspace, "index.tmp");
    char* destination = join_path(history->directory, "index");
    bool success = false;

    if (temporary == NULL || destination == NULL)
        goto done;

    FILE* stream = fopen(temporary, "wx");
    if (stream == NULL) {
        perror(temporary);
        goto done;
    }
    success = fprintf(stream, "base %s\nfirst_sample %ju\nlast_sample %ju\n", strrchr(base, '/') + 1, first, last) >= 0;
    if (!success)
        perror(temporary);
    if (fclose(stream) == EOF) {
        perror(temporary);
        success = false;
    }
    if (success && rename(temporary, destination) == -1) {
        perror(destination);
        success = false;
    }
    if (!success)
        remove_tree(AT_FDCWD, temporary);

done:
    free(destination);
    free(temporary);
    return success;
}

static enum sample_result publish_sample(struct monitor_history* history,
                                         char* pending,
                                         uintmax_t number) {
    bool trim = number - history->base_number >= history->max_snapshots;
    uintmax_t next_base_number = history->base_number + (trim ? 1 : 0);
    char* old_base = base_path(history, history->base_number);
    char* new_base = trim ? base_path(history, next_base_number) : NULL;
    char* retired_sample =
        trim && next_base_number != number ? numbered_path(history->directory, "sample", next_base_number) : NULL;
    char* destination = next_base_number < number ? numbered_path(history->directory, "sample", number) : NULL;
    bool base_created = false;
    bool sample_published = false;
    enum sample_result result = SAMPLE_RETRY;

    if (old_base == NULL || (trim && new_base == NULL) || (trim && next_base_number != number && retired_sample == NULL) ||
        (next_base_number < number && destination == NULL))
        goto done;

    if (trim) {
        char* oldest = retired_sample == NULL ? pending : retired_sample;
        if (!restore_snapshot(old_base, new_base, 1, &oldest))
            goto done;
        base_created = true;
    }

    if (destination != NULL) {
        if (renameat2(AT_FDCWD, pending, AT_FDCWD, destination, RENAME_NOREPLACE) == -1) {
            perror(destination);
            goto done;
        }
        sample_published = true;
    }

    uintmax_t first_sample = next_base_number < number ? next_base_number + 1 : 0;
    if (!publish_index(history, trim ? new_base : old_base, first_sample, number))
        goto done;

    history->base_number = next_base_number;
    history->latest_number = number;
    result = SAMPLE_SAVED;

done:
    if (result == SAMPLE_RETRY) {
        if (sample_published && !remove_tree(AT_FDCWD, destination))
            result = SAMPLE_STOP;
        if (base_created && !remove_tree(AT_FDCWD, new_base))
            result = SAMPLE_STOP;
    } else if (trim) {
        if (retired_sample != NULL && !remove_tree(AT_FDCWD, retired_sample))
            result = SAMPLE_STOP;
        if (!remove_tree(AT_FDCWD, old_base))
            result = SAMPLE_STOP;
    }
    free(destination);
    free(retired_sample);
    free(new_base);
    free(old_base);
    return result;
}

static enum sample_result record_sample(struct monitor_history* history,
                                        long pid) {
    if (history->latest_number == UINTMAX_MAX) {
        fprintf(stderr, "The monitor exhausted its sample numbers\n");
        return SAMPLE_STOP;
    }

    uintmax_t number = history->latest_number + 1;
    char* candidate = numbered_path(history->workspace, "snapshot", number);
    char* pending = join_path(history->workspace, "pending");
    char* initial = history->latest_snapshot == NULL ? base_path(history, history->base_number) : NULL;
    const char* previous = history->latest_snapshot == NULL ? initial : history->latest_snapshot;
    enum sample_result result = SAMPLE_RETRY;

    if (candidate == NULL || pending == NULL || previous == NULL)
        goto done;
    if (take_snapshot(pid, candidate) && save_snapshot_sample(previous, candidate, pending))
        result = publish_sample(history, pending, number);

    if (history->latest_number == number) {
        if (history->latest_snapshot != NULL && !remove_tree(AT_FDCWD, history->latest_snapshot))
            result = SAMPLE_STOP;
        free(history->latest_snapshot);
        history->latest_snapshot = candidate;
        candidate = NULL;
    }

done:
    if (candidate != NULL && !remove_tree(AT_FDCWD, candidate))
        result = SAMPLE_STOP;
    if (pending != NULL && !remove_tree(AT_FDCWD, pending))
        result = SAMPLE_STOP;
    free(initial);
    free(pending);
    free(candidate);
    return result;
}

static bool time_before(struct timespec left,
                        struct timespec right) {
    return left.tv_sec < right.tv_sec || (left.tv_sec == right.tv_sec && left.tv_nsec < right.tv_nsec);
}

static enum timer_event wait_for_tick(const sigset_t* signals,
                                      struct timespec deadline) {
    while (true) {
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("Could not read the monitor clock");
            return TIMER_ERROR;
        }

        struct timespec timeout = {0};
        if (time_before(now, deadline)) {
            timeout.tv_sec = deadline.tv_sec - now.tv_sec;
            timeout.tv_nsec = deadline.tv_nsec - now.tv_nsec;
            if (timeout.tv_nsec < 0) {
                --timeout.tv_sec;
                timeout.tv_nsec += 1000000000L;
            }
        }

        int signal_number = sigtimedwait(signals, NULL, &timeout);
        if (signal_number >= 0)
            return TIMER_STOP;
        if (errno == EAGAIN)
            return TIMER_TICK;
        if (errno != EINTR) {
            perror("Could not wait for the next monitor sample");
            return TIMER_ERROR;
        }
    }
}

static bool monitor_loop(struct monitor_history* history,
                         long pid,
                         long period_ms,
                         const sigset_t* signals) {
    struct timespec deadline;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) == -1) {
        perror("Could not read the monitor clock");
        return false;
    }
    deadline = add_timer_period(deadline, period_ms);

    while (true) {
        enum timer_event event = wait_for_tick(signals, deadline);
        if (event != TIMER_TICK)
            return event == TIMER_STOP;
        if (record_sample(history, pid) == SAMPLE_STOP)
            return false;

        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("Could not read the monitor clock");
            return false;
        }
        do {
            deadline = add_timer_period(deadline, period_ms);
        } while (time_before(deadline, now));
    }
}

static bool monitor_directory(long pid,
                              const char* directory,
                              long period_ms,
                              long max_snapshots,
                              const sigset_t* signals) {
    if (mkdir(directory, 0700) == -1) {
        perror(directory);
        return false;
    }

    char* workspace = join_path(directory, ".work");
    struct monitor_history history = {
        .directory = directory,
        .workspace = workspace,
        .max_snapshots = (uintmax_t)max_snapshots,
    };
    char* base = base_path(&history, 0);
    bool initialized = false;
    bool success = false;

    if (workspace != NULL && base != NULL) {
        if (mkdir(workspace, 0700) == -1) {
            perror(workspace);
        } else {
            initialized = take_snapshot(pid, base) && publish_index(&history, base, 0, 0);
            if (initialized)
                success = monitor_loop(&history, pid, period_ms, signals);
        }
    }

    if (!initialized)
        remove_tree(AT_FDCWD, directory);
    else if (!remove_tree(AT_FDCWD, workspace))
        success = false;
    free(history.latest_snapshot);
    free(base);
    free(workspace);
    return success;
}

bool run_monitor(long pid,
                 const char* history_directory,
                 long period_ms,
                 long max_snapshots) {
    sigset_t signals;
    sigset_t previous_signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &signals, &previous_signals) == -1) {
        perror("Could not block monitor stop signals");
        return false;
    }

    bool success = monitor_directory(pid, history_directory, period_ms, max_snapshots, &signals);
    if (sigprocmask(SIG_SETMASK, &previous_signals, NULL) == -1) {
        perror("Could not restore the signal mask");
        return false;
    }
    return success;
}
