#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

enum { THUMB_SIZE = 192, PREVIEW_LINE = 100 };
typedef struct {
    unsigned width, height;
    uint8_t *rgba;
    FILE *stream;
    uint64_t size;
    bool binary;
    uint64_t *text_offsets;
    size_t n_offsets, capacity;
} FilePreview;

typedef struct PreviewWorker PreviewWorker;
PreviewWorker *preview_start(void);
void preview_request(PreviewWorker *worker, const char *path);
bool preview_take(PreviewWorker *worker, FilePreview *out);
void preview_free(PreviewWorker *worker);
void preview_read(const char *path, FilePreview *out);
void preview_dispose(FilePreview *preview);
bool preview_row(FilePreview *preview, uint64_t row, char out[PREVIEW_LINE]);
