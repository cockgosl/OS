#ifndef FILE_PROCESSING_H
#define FILE_PROCESSING_H

enum file_kind {
    FILE_KIND_TEXT,
    FILE_KIND_BINARY,
    FILE_KIND_ERROR,
};

enum file_kind classify_file(int directory_fd,
                             const char* name);

#endif
