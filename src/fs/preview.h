#pragma once
#include <stdint.h>
#include <stddef.h>

enum { THUMB_SIZE = 192, PREVIEW_TEXT = 2048 };
typedef struct {
    unsigned width, height;
    uint8_t *rgba;
    char text[PREVIEW_TEXT];
} FilePreview;

typedef struct PreviewWorker PreviewWorker;
PreviewWorker *preview_start(void);
void preview_request(PreviewWorker *worker, const char *path);
bool preview_take(PreviewWorker *worker, FilePreview *out);
void preview_free(PreviewWorker *worker);
void preview_read(const char *path, FilePreview *out);
