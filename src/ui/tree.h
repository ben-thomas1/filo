#ifndef FILO_UI_TREE_H
#define FILO_UI_TREE_H

#include "gfx/renderer2d.h"
#include "gfx/text.h"
#include "ui/app.h"

#include <limits.h>
#include <stddef.h>

typedef struct TreeNode {
    char name[256];
    char path[PATH_MAX];
    bool expanded;
    bool loaded;
    struct TreeNode *children;
    size_t n_children;
} TreeNode;

typedef struct {
    TreeNode *root;
    float scroll;
    float scroll_x;
    float content_w;
} Tree;

extern Tree tree;

void tree_init(Tree *t, const char *root_path);
void tree_free(Tree *t);
void tree_toggle(Tree *t, TreeNode *n, bool show_hidden);
void tree_toggle_path(Tree *t, const char *path, bool show_hidden);
void tree_reveal(Tree *t, const char *path, bool show_hidden);
void tree_refresh(Tree *t, bool show_hidden);
size_t tree_visible_count(const Tree *t);
bool tree_target_path(const Tree *t, double mx, double my, char out[PATH_MAX]);
void tree_emit(Batch *b, Tree *t, const App *app, const Font *font);
void tree_scroll(Tree *t, double dy);
void tree_scroll_x(Tree *t, double dx);
void tree_set_viewport(float top, float height);

#endif
