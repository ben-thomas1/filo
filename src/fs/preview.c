#include "fs/preview.h"

#include <png.h>
#include <turbojpeg.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static void thumbnail(FilePreview *out, const unsigned char *pixels, unsigned w, unsigned h) {
    unsigned longest = w > h ? w : h;
    unsigned tw = longest > THUMB_SIZE ? w * THUMB_SIZE / longest : w;
    unsigned th = longest > THUMB_SIZE ? h * THUMB_SIZE / longest : h;
    if (!tw) { tw = 1; }
    if (!th) { th = 1; }
    out->rgba = malloc((size_t)tw * th * 4);
    if (!out->rgba) { return; }
    out->width = tw;
    out->height = th;
    for (unsigned y = 0; y < th; y++) {
        for (unsigned x = 0; x < tw; x++) {
            size_t i = (size_t)(y*h/th)*w + x*w/tw;
            memcpy(out->rgba + ((size_t)y*tw+x)*4, pixels + i*4, 4);
        }
    }
}

static void read_png(FilePreview *out, FILE *fp) {
    png_image image = { .version = PNG_IMAGE_VERSION };
    if (png_image_begin_read_from_stdio(&image, fp)) {
        image.format = PNG_FORMAT_RGBA;
        if (image.width <= 65535 && image.height <= 65535 &&
            (uint64_t)image.width * image.height <= 16000000) {
            unsigned char *pixels = malloc(PNG_IMAGE_SIZE(image));
            if (pixels && png_image_finish_read(&image, NULL, pixels, 0, NULL)) {
                thumbnail(out, pixels, image.width, image.height);
            }
            free(pixels);
        }
    }
    png_image_free(&image);
}

static void read_jpeg(FilePreview *out, int fd, size_t bytes) {
    unsigned char *data = malloc(bytes);
    if (!data) { return; }
    size_t off = 0;
    while (off < bytes) {
        ssize_t got = pread(fd, data + off, bytes - off, (off_t)off);
        if (got <= 0) { free(data); return; }
        off += (size_t)got;
    }
    tjhandle decoder = tjInitDecompress();
    int w, h, subsampling, colorspace;
    if (decoder && tjDecompressHeader3(decoder,data,bytes,&w,&h,&subsampling,&colorspace) == 0 &&
        w > 0 && h > 0) {
        int denominator = 1;
        while (denominator < 8 && (w > h ? w : h) / (denominator*2) >= THUMB_SIZE) { denominator *= 2; }
        w = (w+denominator-1)/denominator;
        h = (h+denominator-1)/denominator;
        unsigned char *pixels = (uint64_t)w*h <= 16000000 ? malloc((size_t)w*h*4) : NULL;
        if (pixels && tjDecompress2(decoder,data,bytes,pixels,w,0,h,TJPF_RGBA,TJFLAG_LIMITSCANS) == 0) {
            thumbnail(out, pixels, (unsigned)w, (unsigned)h);
        }
        free(pixels);
    }
    if (decoder) { tjDestroy(decoder); }
    free(data);
}

static bool looks_like_text(const unsigned char *s, size_t n, bool more) {
    for (size_t i = 0; i < n;) {
        unsigned ch = s[i++];
        if (ch < 128) {
            if ((ch < 32 && ch != '\n' && ch != '\t' && ch != '\r') || ch == 127) {
                return false;
            }
            continue;
        }
        if (ch < 0xc2 || ch > 0xf4) { return false; }
        unsigned tail = ch < 0xe0 ? 1 : ch < 0xf0 ? 2 : 3;
        for (unsigned j = 0; j < tail; j++) {
            if (i == n) { return more; }
            unsigned next = s[i++];
            if (next < 0x80 || next > 0xbf ||
                (j == 0 && ((ch == 0xe0 && next < 0xa0) || (ch == 0xed && next >= 0xa0) ||
                            (ch == 0xf0 && next < 0x90) || (ch == 0xf4 && next >= 0x90)))) {
                return false;
            }
        }
    }
    return true;
}

void preview_read(const char *path, FilePreview *out) {
    *out = (FilePreview){};
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) { return; }
    struct stat st;
    if (fstat(fd,&st) || !S_ISREG(st.st_mode)) { close(fd); return; }
    FILE *fp = fdopen(fd,"rb");
    if (!fp) { close(fd); return; }
    unsigned char head[4096];
    size_t n = fread(head,1,sizeof head,fp);
    out->size = (uint64_t)st.st_size;
    if (n >= 8 && !png_sig_cmp(head,0,8)) {
        rewind(fp);
        read_png(out,fp);
        out->binary = true;
    } else if (n >= 2 && head[0]==0xff && head[1]==0xd8) {
        if (st.st_size > 0 && st.st_size <= 64*1024*1024) { read_jpeg(out, fd, (size_t)st.st_size); }
        out->binary = true;
    } else {
        out->binary = !looks_like_text(head, n, out->size > n);
    }
    if (out->rgba) {
        fclose(fp);
    } else {
        rewind(fp);
        out->stream = fp;
    }
}

void preview_dispose(FilePreview *p) {
    if (p->stream) { fclose(p->stream); }
    free(p->text_offsets);
    free(p->rgba);
    *p = (FilePreview){};
}

static bool text_row(FilePreview *p, uint64_t row, char out[PREVIEW_LINE]) {
    if (!p->size) { return false; }
    size_t index = row < p->n_offsets ? (size_t)row : p->n_offsets;
    uint64_t offset = index ? p->text_offsets[index - 1] : 0;
    if (offset >= p->size || fseeko(p->stream, (off_t)offset, SEEK_SET)) { return false; }
    for (;;) {
        size_t n = 0;
        while (n < PREVIEW_LINE - 1 && offset < p->size) {
            int c = fgetc(p->stream);
            if (c == EOF) { p->size = offset; break; }
            offset++;
            if (c == '\n' || c == '\r') {
                if (c == '\r') {
                    int next = fgetc(p->stream);
                    if (next == '\n') { offset++; }
                    else if (next != EOF) { ungetc(next, p->stream); }
                }
                break;
            }
            out[n++] = c == '\t' ? ' ' : (char)c;
        }
        out[n] = 0;
        if (index == p->n_offsets) {
            if (index == p->capacity) {
                size_t cap = p->capacity ? 2 * p->capacity : 64;
                uint64_t *offsets = realloc(p->text_offsets, cap * sizeof *offsets);
                if (!offsets) { return false; }
                p->text_offsets = offsets;
                p->capacity = cap;
            }
            p->text_offsets[p->n_offsets++] = offset;
        }
        if (index == row) { return true; }
        if (offset >= p->size) { return false; }
        index++;
    }
}

bool preview_row(FilePreview *p, uint64_t row, char out[PREVIEW_LINE]) {
    if (!p->stream) { return false; }
    if (!p->binary) { return text_row(p, row, out); }
    if (!p->size || row > (p->size - 1) / 16) { return false; }
    uint64_t offset = row * 16;
    if (ftello(p->stream) != (off_t)offset && fseeko(p->stream, (off_t)offset, SEEK_SET)) { return false; }
    unsigned char bytes[16];
    size_t n = fread(bytes, 1, sizeof bytes, p->stream);
    if (!n) { return false; }
    static const char hex[] = "0123456789abcdef";
    char *hex_col = out + snprintf(out, PREVIEW_LINE, "%08" PRIx64 ": ", offset);
    memset(hex_col, ' ', 41);
    char *ascii = hex_col + 41;
    for (size_t i = 0; i < n; i++) {
        size_t j = 2 * i + i / 2;
        hex_col[j] = hex[bytes[i] >> 4];
        hex_col[j + 1] = hex[bytes[i] & 15];
        ascii[i] = bytes[i] >= 32 && bytes[i] <= 126 ? (char)bytes[i] : '.';
    }
    ascii[n] = 0;
    return true;
}

struct PreviewWorker {
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    bool stop, pending, ready;
    uint64_t version;
    char path[PATH_MAX];
    FilePreview result;
};

static void *worker_run(void *arg) {
    PreviewWorker *w = arg;
    pthread_mutex_lock(&w->lock);
    while (!w->stop) {
        if (!w->pending) { pthread_cond_wait(&w->changed,&w->lock); continue; }
        char path[PATH_MAX];
        strcpy(path,w->path);
        uint64_t version = w->version;
        w->pending = false;
        pthread_mutex_unlock(&w->lock);
        FilePreview result;
        preview_read(path,&result);
        pthread_mutex_lock(&w->lock);
        if (w->version == version && !w->stop) {
            w->result = result;
            w->ready = true;
        } else { preview_dispose(&result); }
    }
    pthread_mutex_unlock(&w->lock);
    return NULL;
}

PreviewWorker *preview_start(void) {
    PreviewWorker *w = calloc(1,sizeof *w);
    if (!w) { return NULL; }
    if (pthread_mutex_init(&w->lock,NULL)) { free(w); return NULL; }
    if (pthread_cond_init(&w->changed,NULL)) { pthread_mutex_destroy(&w->lock); free(w); return NULL; }
    if (pthread_create(&w->thread,NULL,worker_run,w)) {
        pthread_cond_destroy(&w->changed);
        pthread_mutex_destroy(&w->lock);
        free(w);
        return NULL;
    }
    return w;
}

void preview_request(PreviewWorker *w, const char *path) {
    if (!w) { return; }
    pthread_mutex_lock(&w->lock);
    preview_dispose(&w->result);
    w->version++;
    w->ready = false;
    w->pending = path != NULL;
    if (path) { snprintf(w->path,sizeof w->path,"%s",path); }
    pthread_cond_signal(&w->changed);
    pthread_mutex_unlock(&w->lock);
}

bool preview_take(PreviewWorker *w, FilePreview *out) {
    if (!w) { return false; }
    pthread_mutex_lock(&w->lock);
    bool ready = w->ready;
    if (ready) {
        *out = w->result;
        w->result = (FilePreview){};
        w->ready = false;
    }
    pthread_mutex_unlock(&w->lock);
    return ready;
}

void preview_free(PreviewWorker *w) {
    if (!w) { return; }
    pthread_mutex_lock(&w->lock);
    w->stop = true;
    pthread_cond_signal(&w->changed);
    pthread_mutex_unlock(&w->lock);
    pthread_join(w->thread,NULL);
    pthread_cond_destroy(&w->changed);
    pthread_mutex_destroy(&w->lock);
    preview_dispose(&w->result);
    free(w);
}
