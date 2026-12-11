#ifndef SNAPSHOT_DIFF_H
#define SNAPSHOT_DIFF_H

enum snapshot_diff_result {
    SNAPSHOT_DIFF_EQUAL = 0,
    SNAPSHOT_DIFF_CHANGED = 1,
    SNAPSHOT_DIFF_ERROR = 2,
};

/* Writes a unified diff to standard output. */
enum snapshot_diff_result compare_snapshot_files(const char* old_path,
                                                 const char* new_path);

#endif
