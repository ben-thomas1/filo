#include "fs/search.h"
#include "fuzzy.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

struct FileSearch {
    pthread_mutex_t lock;
    atomic_uint refs;
    atomic_bool cancel, done;
    atomic_int error;
    char root[PATH_MAX], query[PATH_MAX];
    bool hidden;
    char **paths;
    size_t count, capacity;
};

static void unref(FileSearch *s) {
    if (atomic_fetch_sub(&s->refs,1) != 1) { return; }
    for (size_t i = 0; i < s->count; i++) { free(s->paths[i]); }
    free(s->paths);
    pthread_mutex_destroy(&s->lock);
    free(s);
}

static void walk(FileSearch *s, char path[PATH_MAX], size_t len) {
    DIR *d = opendir(path);
    if (!d) {
        if (!atomic_load(&s->error)) { atomic_store(&s->error,errno); }
        return;
    }
    size_t offset = len;
    if (offset && path[offset-1] != '/') {
        if (offset+1 >= PATH_MAX) { closedir(d); return; }
        path[offset++] = '/';
    }
    struct dirent *e;
    while (!atomic_load(&s->cancel) && (e = readdir(d))) {
        if (!strcmp(e->d_name,".") || !strcmp(e->d_name,"..") ||
            (!s->hidden && e->d_name[0]=='.')) { continue; }
        size_t n = strlen(e->d_name);
        if (offset + n >= PATH_MAX) { continue; }
        memcpy(path+offset,e->d_name,n+1);
        if (fuzzy_score(e->d_name,s->query) >= 0) {
            char *copy = strdup(path);
            pthread_mutex_lock(&s->lock);
            if (s->count == s->capacity) {
                size_t cap = s->capacity ? s->capacity*2 : 64;
                char **p = realloc(s->paths,cap*sizeof *p);
                if (p) { s->paths=p; s->capacity=cap; }
            }
            if (copy && s->count < s->capacity) { s->paths[s->count++] = copy; }
            else {
                free(copy);
                atomic_store(&s->error,ENOMEM);
                atomic_store(&s->cancel,true);
            }
            pthread_mutex_unlock(&s->lock);
        }
        bool directory = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN) {
            struct stat st;
            directory = lstat(path,&st)==0 && S_ISDIR(st.st_mode);
        }
        if (directory && !atomic_load(&s->cancel)) { walk(s,path,offset+n); }
    }
    closedir(d);
    path[len]=0;
}

static void *search_thread(void *arg) {
    FileSearch *s = arg;
    char path[PATH_MAX];
    strcpy(path,s->root);
    walk(s,path,strlen(path));
    atomic_store(&s->done,true);
    unref(s);
    return NULL;
}

FileSearch *search_start(const char *root, const char *query, bool hidden) {
    if (!query[0] || strlen(root)>=PATH_MAX || strlen(query)>=PATH_MAX) { errno=EINVAL; return NULL; }
    FileSearch *s = calloc(1,sizeof *s);
    if (!s) { return NULL; }
    strcpy(s->root,root);
    strcpy(s->query,query);
    s->hidden=hidden;
    atomic_init(&s->refs,2);
    atomic_init(&s->cancel,false);
    atomic_init(&s->done,false);
    atomic_init(&s->error,0);
    int rc = pthread_mutex_init(&s->lock,NULL);
    if (rc) { free(s); errno=rc; return NULL; }
    pthread_t thread;
    rc = pthread_create(&thread,NULL,search_thread,s);
    if (rc) { pthread_mutex_destroy(&s->lock); free(s); errno=rc; return NULL; }
    pthread_detach(thread);
    return s;
}

void search_release(FileSearch *s) {
    if (s) { atomic_store(&s->cancel,true); unref(s); }
}

size_t search_count(FileSearch *s) {
    if (!s) { return 0; }
    pthread_mutex_lock(&s->lock);
    size_t count = s->count;
    pthread_mutex_unlock(&s->lock);
    return count;
}

bool search_running(FileSearch *s) { return s && !atomic_load(&s->done); }
int search_error(FileSearch *s) { return s ? atomic_load(&s->error) : 0; }

bool search_path(FileSearch *s, size_t index, char path[PATH_MAX]) {
    if (!s) { return false; }
    pthread_mutex_lock(&s->lock);
    bool found = index < s->count;
    if (found) { strcpy(path,s->paths[index]); }
    pthread_mutex_unlock(&s->lock);
    return found;
}
