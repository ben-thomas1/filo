#include "ui/tree.h"

#include "config.h"
#include "fs/path.h"
#include "ui/listview.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

Tree tree;

enum {
    ROW_H = 26,
    INDENT = 16,
    MARK_W = 16,
    PAD = 8,
    SCROLLBAR_W = 8,
};

enum {
    COL_TREE_BG = 0xff1e1e1eu,
    COL_TREE_TEXT = 0xffe7e0d0u,
    COL_TREE_DIM = 0xff9a9a9au,
    COL_TREE_HOVER = 0x22ffffffu,
    COL_TREE_DROP = 0x663f8cffu,
    COL_SCROLL_TRACK = 0xff141414u,
    COL_SCROLL_THUMB = 0xff5a5a5au,
};

static int cmp_node(const void *a, const void *b) {
    const TreeNode *x = a;
    const TreeNode *y = b;
    return strcmp(x->name, y->name);
}

static void load_children(TreeNode *n, bool show_hidden) {
    n->loaded = true;
    n->children = NULL;
    n->n_children = 0;

    DIR *d = opendir(n->path);
    if (!d) {
        return;
    }

    size_t cap = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        if (!show_hidden && e->d_name[0] == '.') {
            continue;
        }

        char child[PATH_MAX];
        path_join(child, n->path, e->d_name);

        struct stat st;
        if (lstat(child, &st) != 0 || !S_ISDIR(st.st_mode)) {
            continue;
        }

        if (n->n_children == cap) {
            cap = cap ? cap * 2 : 16;
            n->children = realloc(n->children, cap * sizeof(TreeNode));
        }
        TreeNode *c = &n->children[n->n_children++];
        memset(c, 0, sizeof *c);
        snprintf(c->name, sizeof c->name, "%s", e->d_name);
        snprintf(c->path, sizeof c->path, "%s", child);
    }

    closedir(d);
    qsort(n->children, n->n_children, sizeof(TreeNode), cmp_node);
}

void tree_init(Tree *t, const char *root_path) {
    t->root = calloc(1, sizeof(TreeNode));
    t->scroll = 0.0f;
    t->scroll_x = 0.0f;
    t->content_w = 0.0f;
    if (!t->root) {
        return;
    }
    snprintf(t->root->path, sizeof t->root->path, "%s", root_path);
    snprintf(t->root->name, sizeof t->root->name, "%s", root_path);
}

static void free_node(TreeNode *n) {
    for (size_t i = 0; i < n->n_children; i++) {
        free_node(&n->children[i]);
    }
    free(n->children);
}

void tree_free(Tree *t) {
    if (t && t->root) {
        free_node(t->root);
        free(t->root);
        t->root = NULL;
    }
}

void tree_toggle(Tree *t, TreeNode *n, bool show_hidden) {
    (void)t;
    if (!n) {
        return;
    }
    if (n->expanded) {
        n->expanded = false;
        return;
    }
    if (!n->loaded) {
        load_children(n, show_hidden);
    }
    n->expanded = true;
}

static TreeNode *find_node(TreeNode *n, const char *path) {
    if (strcmp(n->path, path) == 0) {
        return n;
    }
    for (size_t i = 0; i < n->n_children; i++) {
        TreeNode *r = find_node(&n->children[i], path);
        if (r) {
            return r;
        }
    }
    return NULL;
}

void tree_toggle_path(Tree *t, const char *path, bool show_hidden) {
    if (!t || !t->root || !path) {
        return;
    }
    TreeNode *n = find_node(t->root, path);
    tree_toggle(t, n, show_hidden);
}

typedef struct {
    char (*v)[PATH_MAX];
    size_t n, cap;
} PathList;

static void pl_push(PathList *p, const char *s) {
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 16;
        p->v = realloc(p->v, p->cap * PATH_MAX);
    }
    snprintf(p->v[p->n++], PATH_MAX, "%s", s);
}

static void collect_expanded(const TreeNode *n, PathList *p) {
    if (!n->expanded) {
        return;
    }
    pl_push(p, n->path);
    for (size_t i = 0; i < n->n_children; i++) {
        collect_expanded(&n->children[i], p);
    }
}

static void expand_path(Tree *t, const char *path, bool show_hidden) {
    TreeNode *cur = t->root;
    size_t rlen = strlen(cur->path);
    if (strncmp(path, cur->path, rlen) != 0) {
        return;
    }
    if (!cur->loaded) {
        load_children(cur, show_hidden);
    }
    cur->expanded = true;

    char rest[PATH_MAX];
    snprintf(rest, sizeof rest, "%s", path + rlen);
    char *save = NULL;
    for (char *tok = strtok_r(rest, "/", &save); tok; tok = strtok_r(NULL, "/", &save)) {
        TreeNode *child = NULL;
        for (size_t i = 0; i < cur->n_children; i++) {
            if (strcmp(cur->children[i].name, tok) == 0) {
                child = &cur->children[i];
                break;
            }
        }
        if (!child) {
            return;
        }
        if (!child->loaded) {
            load_children(child, show_hidden);
        }
        child->expanded = true;
        cur = child;
    }
}

static bool reveal_index(const TreeNode *n, const char *path, int *cur, int *out) {
    if (strcmp(n->path, path) == 0) {
        *out = *cur;
        return true;
    }
    (*cur)++;
    if (n->expanded) {
        for (size_t i = 0; i < n->n_children; i++) {
            if (reveal_index(&n->children[i], path, cur, out)) {
                return true;
            }
        }
    }
    return false;
}

void tree_reveal(Tree *t, const char *path, bool show_hidden) {
    if (!t || !t->root || !path) {
        return;
    }
    expand_path(t, path, show_hidden);

    int cur = 0;
    int idx = -1;
    if (reveal_index(t->root, path, &cur, &idx) && idx >= 0) {
        float y = (float)idx * ROW_H - ROW_H * 2.0f;
        t->scroll = y > 0.0f ? y : 0.0f;
    }
}

void tree_refresh(Tree *t, bool show_hidden) {
    if (!t || !t->root) {
        return;
    }

    PathList p = { 0 };
    collect_expanded(t->root, &p);

    char rootp[PATH_MAX];
    snprintf(rootp, sizeof rootp, "%s", t->root->path);
    float sy = t->scroll;
    float sx = t->scroll_x;

    tree_free(t);
    tree_init(t, rootp);
    t->scroll = sy;
    t->scroll_x = sx;

    for (size_t i = 0; i < p.n; i++) {
        expand_path(t, p.v[i], show_hidden);
    }
    free(p.v);
}

static size_t count_node(const TreeNode *n) {
    size_t c = 1;
    if (n->expanded) {
        for (size_t i = 0; i < n->n_children; i++) {
            c += count_node(&n->children[i]);
        }
    }
    return c;
}

size_t tree_visible_count(const Tree *t) {
    return t && t->root ? count_node(t->root) : 0;
}

static void emit_node(Batch *b, const App *app, const Font *font, const TreeNode *n,
                      int depth, int *row, float top, float bottom, float scroll,
                      float scroll_x, float *content_w) {
    float y = top + (float)(*row) * ROW_H - scroll;
    (*row)++;

    float indent = PAD + (float)depth * INDENT;
    float extent = indent + MARK_W + text_measure(font, n->name) + PAD;
    if (extent > *content_w) {
        *content_w = extent;
    }

    if (y >= top && y + ROW_H <= bottom) {
        bool hover = app->mouse_x >= 0 && app->mouse_x < TREE_W &&
                     app->mouse_y >= y && app->mouse_y < y + ROW_H;
        if (hover) {
            r2d_draw_rect(b, 0.0f, y, (float)TREE_W, ROW_H,
                          app->drag.active ? COL_TREE_DROP : COL_TREE_HOVER);
        }
        float x = indent - scroll_x;
        float base = y + (ROW_H - font->px) * 0.5f + font->ascent;
        text_draw(b, font, x, base, n->expanded ? "v" : ">", COL_TREE_DIM);
        text_draw(b, font, x + MARK_W, base, n->name, COL_TREE_TEXT);
    }

    if (n->expanded) {
        for (size_t i = 0; i < n->n_children; i++) {
            emit_node(b, app, font, &n->children[i], depth + 1, row, top, bottom,
                      scroll, scroll_x, content_w);
        }
    }
}

void tree_emit(Batch *b, Tree *t, const App *app, const Font *font) {
    if (!b || !t || !t->root || !app || !font) {
        return;
    }

    ListLayout lay = listview_layout();
    float top = lay.top;
    float h = lay.viewport_h;
    r2d_draw_rect(b, 0.0f, top, (float)TREE_W, h, COL_TREE_BG);

    t->content_w = 0.0f;
    int row = 0;
    emit_node(b, app, font, t->root, 0, &row, top, top + h, t->scroll, t->scroll_x,
              &t->content_w);

    float max_x = t->content_w > TREE_W ? t->content_w - (float)TREE_W : 0.0f;
    if (t->scroll_x > max_x) {
        t->scroll_x = max_x;
    }

    float content = (float)tree_visible_count(t) * ROW_H;
    if (content > h) {
        float track_x = (float)TREE_W - SCROLLBAR_W - 2.0f;
        r2d_draw_rect(b, track_x, top, SCROLLBAR_W, h, COL_SCROLL_TRACK);
        float thumb_h = h * (h / content);
        if (thumb_h < 16.0f) {
            thumb_h = 16.0f;
        }
        float thumb_y = top + (t->scroll / (content - h)) * (h - thumb_h);
        r2d_draw_rect(b, track_x, thumb_y, SCROLLBAR_W, thumb_h, COL_SCROLL_THUMB);
    }
    if (max_x > 0.0f) {
        float track_y = top + h - SCROLLBAR_W - 2.0f;
        r2d_draw_rect(b, 0.0f, track_y, (float)TREE_W, SCROLLBAR_W, COL_SCROLL_TRACK);
        float thumb_w = (float)TREE_W * ((float)TREE_W / t->content_w);
        if (thumb_w < 16.0f) {
            thumb_w = 16.0f;
        }
        float thumb_x = (t->scroll_x / max_x) * ((float)TREE_W - thumb_w);
        r2d_draw_rect(b, thumb_x, track_y, thumb_w, SCROLLBAR_W, COL_SCROLL_THUMB);
    }
}

static const TreeNode *node_at(const TreeNode *n, int target, int *cur) {
    if (*cur == target) {
        return n;
    }
    (*cur)++;
    if (n->expanded) {
        for (size_t i = 0; i < n->n_children; i++) {
            const TreeNode *r = node_at(&n->children[i], target, cur);
            if (r) {
                return r;
            }
        }
    }
    return NULL;
}

bool tree_target_path(const Tree *t, double mx, double my, char out[PATH_MAX]) {
    if (!t || !t->root || mx < 0.0 || mx >= TREE_W) {
        return false;
    }

    ListLayout lay = listview_layout();
    if (my < lay.top || my >= lay.top + lay.viewport_h) {
        return false;
    }

    int target = (int)((my - lay.top + t->scroll) / ROW_H);
    int cur = 0;
    const TreeNode *n = node_at(t->root, target, &cur);
    if (!n) {
        return false;
    }
    snprintf(out, PATH_MAX, "%s", n->path);
    return true;
}

void tree_scroll(Tree *t, double dy) {
    if (!t) {
        return;
    }

    ListLayout lay = listview_layout();
    float content = (float)tree_visible_count(t) * ROW_H;
    float max_scroll = content > lay.viewport_h ? content - lay.viewport_h : 0.0f;
    float next = t->scroll - (float)dy;
    if (next < 0.0f) {
        next = 0.0f;
    }
    if (next > max_scroll) {
        next = max_scroll;
    }
    t->scroll = next;
}

void tree_scroll_x(Tree *t, double dx) {
    if (!t) {
        return;
    }

    float max_x = t->content_w > TREE_W ? t->content_w - (float)TREE_W : 0.0f;
    float next = t->scroll_x - (float)dx;
    if (next < 0.0f) {
        next = 0.0f;
    }
    if (next > max_x) {
        next = max_x;
    }
    t->scroll_x = next;
}
