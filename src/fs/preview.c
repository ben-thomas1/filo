#include "fs/preview.h"

#include <png.h>
#include <turbojpeg.h>
#include <fcntl.h>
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

void preview_read(const char *path, FilePreview *out) {
    *out = (FilePreview){};
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) { return; }
    struct stat st;
    if (fstat(fd,&st) || !S_ISREG(st.st_mode)) { close(fd); return; }
    FILE *fp = fdopen(fd,"rb");
    if (!fp) { close(fd); return; }
    unsigned char head[PREVIEW_TEXT];
    size_t n = fread(head,1,sizeof head-1,fp);
    if (n >= 8 && !png_sig_cmp(head,0,8)) {
        rewind(fp);
        read_png(out,fp);
    } else if (n >= 2 && head[0]==0xff && head[1]==0xd8) {
        if (st.st_size > 0 && st.st_size <= 64*1024*1024) { read_jpeg(out, fd, (size_t)st.st_size); }
    } else {
        bool text = n > 0;
        for (size_t i = 0; i < n; i++) {
            if (head[i] < 32 && head[i] != '\n' && head[i] != '\t' && head[i] != '\r') { text = false; break; }
        }
        if (text) { memcpy(out->text,head,n); out->text[n] = 0; }
    }
    fclose(fp);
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
        } else { free(result.rgba); }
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
    free(w->result.rgba);
    w->result = (FilePreview){};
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
    free(w->result.rgba);
    free(w);
}
