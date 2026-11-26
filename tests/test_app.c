#include "config.h"
#include "fs/ops.h"
#include "ui/app.h"
#include "ui/favourites.h"
#include "ui/listview.h"
#include "ui/overlay.h"

#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void make_file(const char *path) {
    int fd = open(path, O_CREAT | O_WRONLY, 0600);
    assert(fd >= 0);
    assert(write(fd, "x", 1) == 1);
    assert(close(fd) == 0);
}

static bool has_name(const App *a, const char *name) {
    for (size_t i = 0; i < a->view->n_entries; i++) {
        if (strcmp(view_entry(a->view, i)->name, name) == 0) {
            return true;
        }
    }
    return false;
}

static void set_cursor(App *a, const char *name) {
    for (size_t i = 0; i < a->view->n_entries; i++) {
        if (strcmp(view_entry(a->view, i)->name, name) == 0) {
            a->view->cursor = (int)i;
        }
    }
}

static void wait_paste(App *a) {
    for (int i = 0; i < 5000 && app_paste_active(a); i++) {
        app_paste_tick(a);
        usleep(1000);
    }
    app_paste_tick(a);  // finalize: refresh + clear job
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-app-XXXXXX";
    assert(mkdtemp(tmpl));

    char root[PATH_MAX];
    assert(realpath(tmpl, root));

    char trashdir[PATH_MAX];
    snprintf(trashdir, sizeof trashdir, "%s/trash", root);
    assert(setenv("FILO_TRASH_DIR", trashdir, 1) == 0);

    char cfgdir[PATH_MAX];
    snprintf(cfgdir, sizeof cfgdir, "%s/config", root);
    assert(setenv("FILO_CONFIG_DIR", cfgdir, 1) == 0);

    char sub[PATH_MAX];
    snprintf(sub, sizeof sub, "%s/sub", root);
    assert(mkdir(sub, 0700) == 0);

    char visible[PATH_MAX];
    snprintf(visible, sizeof visible, "%s/visible.txt", root);
    make_file(visible);

    char hidden[PATH_MAX];
    snprintf(hidden, sizeof hidden, "%s/.hidden", root);
    make_file(hidden);

    Arena arena = arena_create(PER_DIR_BYTES);
    App a;

    assert(app_init(&a, &arena, root) == 0);
    assert(strcmp(a.view->cwd, root) == 0);
    assert(strcmp(a.typed, root) == 0);
    assert(a.typed_len == strlen(root));
    view_entry(a.view, 0)->selected = true;
    app_new_tab(&a);
    assert(a.n_tabs == 2 && !view_entry(a.view, 0)->selected);
    app_enter_dir(&a, "sub");
    app_select_tab(&a, 0);
    assert(view_entry(a.view, 0)->selected && strcmp(a.view->cwd, root) == 0);
    view_entry(a.view, 0)->selected = false;
    app_select_tab(&a, 1);
    assert(strcmp(a.view->cwd, sub) == 0);
    app_close_tab(&a);
    assert(a.n_tabs == 1);
    app_toggle_split(&a);
    assert(a.other && a.other != a.view);
    app_focus_other(&a);
    app_enter_dir(&a, "sub");
    assert(strcmp(a.other->cwd, root) == 0);
    app_close_tab(&a);
    assert(!a.other && strcmp(a.view->cwd, root) == 0);
    assert(a.view->history_len == 1);
    assert(a.view->history_pos == 0);
    assert(a.view->cursor == 0);
    assert(a.dirty);
    assert(has_name(&a, "sub"));
    assert(has_name(&a, "visible.txt"));
    assert(!has_name(&a, ".hidden"));

    app_begin_typed(&a, visible);
    app_go_typed(&a);
    assert(strcmp(a.view->cwd, root) == 0);
    assert(has_name(&a, "visible.txt"));
    app_cancel_typed(&a);

    app_enter_dir(&a, "sub");
    assert(strcmp(a.view->cwd, sub) == 0);
    assert(a.view->history_len == 2);
    assert(a.view->history_pos == 1);

    app_back(&a);
    assert(strcmp(a.view->cwd, root) == 0);
    assert(a.view->history_pos == 0);

    app_forward(&a);
    assert(strcmp(a.view->cwd, sub) == 0);
    assert(a.view->history_pos == 1);

    app_go_up(&a);
    assert(strcmp(a.view->cwd, root) == 0);
    assert(a.view->history_pos == 2);

    snprintf(a.typed, sizeof a.typed, "sub");
    a.typed_len = strlen(a.typed);
    a.typing = true;
    app_go_typed(&a);
    assert(strcmp(a.view->cwd, sub) == 0);
    assert(!a.typing);

    app_begin_typed(&a, "/no/such/path");
    app_go_typed(&a);
    assert(strcmp(a.view->cwd, sub) == 0);
    assert(a.status[0] != '\0');
    app_cancel_typed(&a);
    assert(!a.typing);
    assert(strcmp(a.typed, a.view->cwd) == 0);

    app_begin_typed(&a, "");
    app_typed_codepoint(&a, 'a');
    app_typed_codepoint(&a, '/');
    app_typed_codepoint(&a, 'b');
    assert(strcmp(a.typed, "a/b") == 0);
    app_typed_backspace(&a);
    assert(strcmp(a.typed, "a/") == 0);

    app_typed_move(&a, -1);
    app_typed_codepoint(&a, 'X');
    assert(strcmp(a.typed, "aX/") == 0);
    assert(a.typed_caret == 2);
    app_typed_home(&a);
    app_typed_delete(&a);
    assert(strcmp(a.typed, "X/") == 0);
    assert(a.typed_caret == 0);
    app_typed_move(&a, -5);
    assert(a.typed_caret == 0);
    app_typed_end(&a);
    app_typed_codepoint(&a, 'y');
    assert(strcmp(a.typed, "X/y") == 0);
    app_cancel_typed(&a);
    assert(!a.typing);

    app_back(&a);
    app_toggle_hidden(&a);
    assert(a.view->show_hidden);
    assert(has_name(&a, ".hidden"));

    app_set_sort(&a, SORT_SIZE);
    assert(a.view->sort == SORT_SIZE);

    app_refresh(&a);
    assert(strcmp(a.view->cwd, root) == 0);
    assert(a.status[0] == '\0');

    app_begin_mkdir(&a);
    assert(a.typing);
    assert(a.input_mode == INPUT_MKDIR);
    app_typed_codepoint(&a, 'n');
    app_typed_codepoint(&a, 'e');
    app_typed_codepoint(&a, 'w');
    app_go_typed(&a);
    assert(!a.typing);
    assert(a.input_mode == INPUT_NONE);
    assert(has_name(&a, "new"));

    app_begin_mkdir(&a);
    app_typed_codepoint(&a, 'a');
    app_typed_codepoint(&a, '/');
    app_go_typed(&a);
    assert(a.typing);
    assert(a.status[0] != '\0');
    app_cancel_typed(&a);
    assert(!a.typing);

    for (size_t i = 0; i < a.view->n_entries; i++) {
        if (strcmp(view_entry(a.view, i)->name, "new") == 0) {
            a.view->cursor = (int)i;
        }
    }
    app_begin_rename(&a);
    assert(a.input_mode == INPUT_RENAME);
    assert(strcmp(a.typed, "new") == 0);
    while (a.typed_len > 0) {
        app_typed_backspace(&a);
    }
    app_typed_codepoint(&a, 'r');
    app_typed_codepoint(&a, 'n');
    app_typed_codepoint(&a, 'd');
    app_go_typed(&a);
    assert(has_name(&a, "rnd"));
    assert(!has_name(&a, "new"));

    app_begin_newfile(&a);
    assert(a.input_mode == INPUT_NEWFILE);
    app_typed_codepoint(&a, 'f');
    app_typed_codepoint(&a, '.');
    app_typed_codepoint(&a, 't');
    app_go_typed(&a);
    assert(!a.typing);
    assert(has_name(&a, "f.t"));

    for (size_t i = 0; i < a.view->n_entries; i++) {
        if (strcmp(view_entry(a.view, i)->name, "rnd") == 0) {
            a.menu.target = (ptrdiff_t)i;
        }
    }
    app_delete_targets(&a);
    assert(!has_name(&a, "rnd"));

    for (size_t i = 0; i < a.view->n_entries; i++) {
        if (strcmp(view_entry(a.view, i)->name, "f.t") == 0) {
            a.menu.target = (ptrdiff_t)i;
        }
        view_entry(a.view, i)->selected = false;
    }
    app_delete_targets(&a);
    assert(!has_name(&a, "f.t"));

    for (size_t i = 0; i < a.view->n_entries; i++) {
        if (strcmp(view_entry(a.view, i)->name, "visible.txt") == 0) {
            a.menu.target = (ptrdiff_t)i;
        }
    }
    app_show_properties(&a);
    assert(a.props.open);
    assert(a.props.n_lines > 0);
    assert(!a.preview.open);
    app_show_preview(&a, visible);
    for (int i = 0; i < 5000 && a.preview.pending; i++) { app_preview_tick(&a); usleep(1000); }
    char line[PREVIEW_LINE];
    assert(preview_row(&a.preview.file, 0, line) && !strcmp(line,"x"));
    assert(strcmp(a.props.lines[0],"x"));
    assert(!overlay_active(&a));
    assert(!overlay_consume_click(&a, 0, 0));
    overlay_open_menu(&a, 0, 0);
    overlay_close(&a);
    assert(a.props.open);
    app_close_properties(&a);
    assert(!a.props.open && a.preview.open);
    char binary[PATH_MAX];
    snprintf(binary, sizeof binary, "%s/data.bin", root);
    int fd = open(binary, O_CREAT | O_EXCL | O_WRONLY, 0600);
    assert(fd >= 0 && pwrite(fd, "AB\0Z", 4, 2048) == 4 && close(fd) == 0);
    app_follow_path(&a, binary);
    for (int i = 0; i < 5000 && a.preview.pending; i++) { app_preview_tick(&a); usleep(1000); }
    assert(!a.props.open && a.preview.file.binary);
    assert(preview_row(&a.preview.file, 128, line));
    assert(!strcmp(line, "00000800: 4142 005a                                AB.Z"));
    ListLayout layout = listview_layout();
    listview_set_layout((ListLayout){ .row_h = 40, .top = 148, .viewport_w = 1024,
        .viewport_h = 480, .dock_w = 450, .preview_h = 480 });
    assert(!overlay_scroll(&a, 500, 300, 0, -72));
    assert(overlay_scroll(&a, 650, 300, 0, -72) && a.preview.first_row == 3);
    assert(overlay_scroll(&a, 650, 300, -72, 0) && a.preview.scroll_x > 0);
    assert(overlay_consume_click(&a, 950, 170) && !a.preview.open);
    listview_set_layout(layout);
    assert(unlink(binary) == 0);

    char inner[PATH_MAX];
    snprintf(inner, sizeof inner, "%s/inner.txt", sub);
    make_file(inner);
    app_refresh(&a);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        if (strcmp(view_entry(a.view, i)->name, "sub") == 0) {
            a.menu.target = (ptrdiff_t)i;
        }
    }
    app_show_properties(&a);
    assert(a.props.open);
    for (int i = 0; i < 5000 && !a.props.info.u.dir.scanned; i++) {
        app_props_tick(&a);
        usleep(1000);
    }
    assert(a.props.info.u.dir.scanned);
    assert(a.props.info.u.dir.file_count == 1);
    assert(a.props.info.u.dir.dir_count == 0);
    assert(a.props.info.u.dir.total_bytes == 1);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        view_entry(a.view, i)->selected = !strcmp(view_entry(a.view, i)->name,"sub") ||
                                     !strcmp(view_entry(a.view, i)->name,"visible.txt");
    }
    app_update_selection_properties(&a);
    for (int i = 0; i < 5000 && a.props.selection_scan; i++) {
        app_props_tick(&a);
        usleep(1000);
    }
    assert(a.props.selection_count == 2 && a.props.selection_bytes == 2);
    for (size_t i = 0; i < a.view->n_entries; i++) { view_entry(a.view, i)->selected = false; }
    app_show_path_properties(&a, sub);
    app_show_path_properties(&a, visible);
    app_props_tick(&a);
    assert(a.props.open && a.props.scan == NULL);
    assert(a.props.info.kind == FI_FILE && strcmp(a.props.info.path, visible) == 0);
    app_close_properties(&a);
    app_begin_search(&a);
    snprintf(a.typed,sizeof a.typed,"inner.txt");
    app_run_search(&a);
    for (int i=0; i<5000 && search_running(a.search); i++) { usleep(1000); }
    assert(search_count(a.search)==1);
    app_reveal_match(&a,0);
    assert(!a.search && strcmp(a.view->cwd,sub)==0);
    assert(view_entry(a.view, a.view->cursor)->selected);
    app_open_path(&a,root);
    assert(unlink(inner) == 0);

    /* clipboard: copy + paste auto-renames in the same dir */
    app_refresh(&a);
    set_cursor(&a, "visible.txt");
    app_clipboard_set(&a, CLIP_COPY);
    app_paste(&a);
    wait_paste(&a);
    assert(has_name(&a, "visible copy.txt"));

    app_paste(&a);
    wait_paste(&a);
    assert(has_name(&a, "visible copy 2.txt"));

    /* cut + paste into sub moves and clears the clipboard */
    set_cursor(&a, "visible copy.txt");
    app_clipboard_set(&a, CLIP_CUT);
    app_enter_dir(&a, "sub");
    app_paste(&a);
    wait_paste(&a);
    assert(has_name(&a, "visible copy.txt"));
    assert(a.clip.mode == CLIP_NONE);

    char subcopy[PATH_MAX];
    snprintf(subcopy, sizeof subcopy, "%s/sub/visible copy.txt", root);
    assert(unlink(subcopy) == 0);
    char rootcopy2[PATH_MAX];
    snprintf(rootcopy2, sizeof rootcopy2, "%s/visible copy 2.txt", root);
    assert(unlink(rootcopy2) == 0);
    app_go_up(&a);
    assert(strcmp(a.view->cwd, root) == 0);

    /* drag-move: capture + drop into sub; clipboard left untouched */
    set_cursor(&a, "visible.txt");
    app_clipboard_set(&a, CLIP_COPY);
    char dragme[PATH_MAX];
    snprintf(dragme, sizeof dragme, "%s/dragme.txt", root);
    make_file(dragme);
    app_refresh(&a);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        view_entry(a.view, i)->selected = false;
    }
    set_cursor(&a, "dragme.txt");
    assert(app_drag_capture(&a, a.view->cursor) == 1);
    char dst[PATH_MAX];
    snprintf(dst, sizeof dst, "%s/sub", root);
    app_drop_move(&a, dst);
    wait_paste(&a);
    char moved[PATH_MAX];
    snprintf(moved, sizeof moved, "%s/sub/dragme.txt", root);
    assert(access(moved, F_OK) == 0);
    assert(access(dragme, F_OK) != 0);
    assert(a.clip.mode == CLIP_COPY);
    assert(unlink(moved) == 0);

    /* self-into-subtree guard: dropping a dir onto itself leaves it intact */
    char selfd[PATH_MAX];
    snprintf(selfd, sizeof selfd, "%s/selfd", root);
    assert(mkdir(selfd, 0700) == 0);
    char selffile[PATH_MAX];
    snprintf(selffile, sizeof selffile, "%s/x.txt", selfd);
    make_file(selffile);
    app_refresh(&a);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        view_entry(a.view, i)->selected = false;
    }
    set_cursor(&a, "selfd");
    assert(app_drag_capture(&a, a.view->cursor) == 1);
    app_drop_move(&a, selfd);
    wait_paste(&a);
    assert(access(selffile, F_OK) == 0);
    assert(unlink(selffile) == 0);
    assert(rmdir(selfd) == 0);
    app_refresh(&a);
    assert(strcmp(a.view->cwd, root) == 0);

    app_open_path(&a, sub);
    assert(strcmp(a.view->cwd, sub) == 0);
    app_open_path(&a, root);
    assert(strcmp(a.view->cwd, root) == 0);

    /* drag capture from an absolute path (tree-originated), then drop-move */
    char srcdir[PATH_MAX];
    snprintf(srcdir, sizeof srcdir, "%s/src", root);
    assert(mkdir(srcdir, 0700) == 0);
    char srcfile[PATH_MAX];
    snprintf(srcfile, sizeof srcfile, "%s/inner.txt", srcdir);
    make_file(srcfile);
    char dstdir[PATH_MAX];
    snprintf(dstdir, sizeof dstdir, "%s/dst", root);
    assert(mkdir(dstdir, 0700) == 0);

    assert(app_drag_capture_path(&a, srcfile) == 1);
    assert(strcmp(a.drag.source_dir, srcdir) == 0);
    assert(strcmp(a.drag.names[0], "inner.txt") == 0);
    app_drop_move(&a, dstdir);
    wait_paste(&a);
    char movedf[PATH_MAX];
    snprintf(movedf, sizeof movedf, "%s/dst/inner.txt", root);
    assert(access(movedf, F_OK) == 0);
    assert(access(srcfile, F_OK) != 0);
    assert(unlink(movedf) == 0);
    assert(rmdir(dstdir) == 0);
    assert(rmdir(srcdir) == 0);

    /* search/filter narrows + ranks the current directory */
    app_set_sort(&a, SORT_NAME);
    char alpha[PATH_MAX];
    snprintf(alpha, sizeof alpha, "%s/alpha.txt", root);
    make_file(alpha);
    char align[PATH_MAX];
    snprintf(align, sizeof align, "%s/align.md", root);
    make_file(align);
    app_refresh(&a);
    size_t full = a.view->n_entries;

    app_filter_begin(&a);
    app_filter_char(&a, 'a');
    app_filter_char(&a, 'l');
    assert(a.view->n_entries == 2);
    assert(strcmp(view_entry(a.view, 0)->name, "align.md") == 0);
    assert(strcmp(view_entry(a.view, 1)->name, "alpha.txt") == 0);

    view_entry(a.view, 1)->selected = true;
    app_new_tab(&a);
    assert(a.view->n_entries == full);
    app_select_tab(&a, 0);
    assert(view_entry(a.view, 1)->selected);
    app_filter_char(&a, 'z');
    assert(a.view->n_entries == 0);
    app_filter_backspace(&a);
    assert(a.view->n_entries == 2 && !view_entry(a.view, 1)->selected);
    app_set_sort(&a, SORT_SIZE);
    assert(has_name(&a, "align.md") && has_name(&a, "alpha.txt"));
    char added[PATH_MAX];
    snprintf(added, sizeof added, "%s/alpine", root);
    make_file(added);
    app_filter_char(&a, 'p');
    assert(!has_name(&a, "alpine"));
    app_auto_refresh(&a);
    assert(has_name(&a, "alpine"));
    assert(unlink(added) == 0);
    app_refresh(&a);
    app_select_tab(&a, 1);
    app_close_tab(&a);
    app_filter_clear(&a);
    assert(!a.view->filtering);
    assert(a.view->n_entries == full);

    a.view->filtering = true;
    snprintf(a.view->filter, sizeof a.view->filter, "al");
    a.view->filter_len = 2;
    app_refresh(&a);
    assert(a.view->n_entries == 2);
    app_enter_dir(&a, "sub");
    assert(!a.view->filtering);
    app_go_up(&a);
    assert(strcmp(a.view->cwd, root) == 0);
    assert(unlink(alpha) == 0);
    assert(unlink(align) == 0);

    /* trash + undo: delete moves to trash and is restorable */
    char todel[PATH_MAX];
    snprintf(todel, sizeof todel, "%s/todel.txt", root);
    make_file(todel);
    app_refresh(&a);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        view_entry(a.view, i)->selected = false;
        if (strcmp(view_entry(a.view, i)->name, "todel.txt") == 0) {
            a.menu.target = (ptrdiff_t)i;
        }
    }
    a.view->cursor = (int)a.menu.target;
    overlay_confirm_delete(&a);
    char earlier[PATH_MAX];
    snprintf(earlier, sizeof earlier, "%s/aaa", root);
    make_file(earlier);
    app_auto_refresh(&a);
    overlay_confirm(&a);
    assert(unlink(earlier) == 0);
    assert(!has_name(&a, "todel.txt"));
    assert(access(todel, F_OK) != 0);
    char trashed[PATH_MAX];
    snprintf(trashed, sizeof trashed, "%s/trash/todel.txt", root);
    assert(access(trashed, F_OK) == 0);
    assert(app_can_undo(&a));
    app_undo(&a);
    assert(access(todel, F_OK) == 0);
    assert(has_name(&a, "todel.txt"));
    assert(unlink(todel) == 0);

    /* rename undo */
    char ren[PATH_MAX];
    snprintf(ren, sizeof ren, "%s/ren.txt", root);
    make_file(ren);
    app_refresh(&a);
    set_cursor(&a, "ren.txt");
    app_begin_rename(&a);
    snprintf(a.typed, sizeof a.typed, "renamed.txt");
    a.typed_len = strlen(a.typed);
    a.typed_caret = a.typed_len;
    app_go_typed(&a);
    assert(has_name(&a, "renamed.txt"));
    assert(!has_name(&a, "ren.txt"));
    app_undo(&a);
    assert(has_name(&a, "ren.txt"));
    assert(!has_name(&a, "renamed.txt"));
    assert(unlink(ren) == 0);

    /* move undo (drag/cut) */
    char mvdst[PATH_MAX];
    snprintf(mvdst, sizeof mvdst, "%s/mvdst", root);
    assert(mkdir(mvdst, 0700) == 0);
    char mvfile[PATH_MAX];
    snprintf(mvfile, sizeof mvfile, "%s/mv.txt", root);
    make_file(mvfile);
    app_refresh(&a);
    assert(app_drag_capture_path(&a, mvfile) == 1);
    app_drop_move(&a, mvdst);
    wait_paste(&a);
    char mvmoved[PATH_MAX];
    snprintf(mvmoved, sizeof mvmoved, "%s/mvdst/mv.txt", root);
    assert(access(mvmoved, F_OK) == 0);
    assert(access(mvfile, F_OK) != 0);
    app_undo(&a);
    assert(access(mvfile, F_OK) == 0);
    assert(access(mvmoved, F_OK) != 0);
    assert(unlink(mvfile) == 0);
    assert(rmdir(mvdst) == 0);

    app_refresh(&a);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        view_entry(a.view, i)->selected = strcmp(view_entry(a.view, i)->name,"visible.txt") == 0 ||
                                     strcmp(view_entry(a.view, i)->name,"sub") == 0;
    }
    app_begin_rename(&a);
    assert(a.input_mode == INPUT_BATCH);
    snprintf(a.typed,sizeof a.typed,"sub/visible.txt");
    app_go_typed(&a);
    assert(!a.batch_valid && has_name(&a,"sub"));
    snprintf(a.typed,sizeof a.typed,"item-##");
    app_go_typed(&a);
    assert(has_name(&a,"item-01") && has_name(&a,"item-02.txt"));
    app_undo(&a);
    assert(has_name(&a,"visible.txt") && has_name(&a,"sub"));

    /* multi-level undo restores ops newest-first */
    char m1[PATH_MAX];
    char m2[PATH_MAX];
    snprintf(m1, sizeof m1, "%s/m1.txt", root);
    snprintf(m2, sizeof m2, "%s/m2.txt", root);
    make_file(m1);
    make_file(m2);
    app_refresh(&a);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        view_entry(a.view, i)->selected = false;
        if (strcmp(view_entry(a.view, i)->name, "m1.txt") == 0) {
            a.menu.target = (ptrdiff_t)i;
        }
    }
    app_delete_targets(&a);
    for (size_t i = 0; i < a.view->n_entries; i++) {
        view_entry(a.view, i)->selected = false;
        if (strcmp(view_entry(a.view, i)->name, "m2.txt") == 0) {
            a.menu.target = (ptrdiff_t)i;
        }
    }
    app_delete_targets(&a);
    assert(!has_name(&a, "m1.txt") && !has_name(&a, "m2.txt"));
    app_undo(&a);
    assert(has_name(&a, "m2.txt") && !has_name(&a, "m1.txt"));
    app_undo(&a);
    assert(has_name(&a, "m1.txt") && has_name(&a, "m2.txt"));
    assert(unlink(m1) == 0);
    assert(unlink(m2) == 0);
    make_file(m1);
    app_refresh(&a);
    set_cursor(&a, "m1.txt");
    a.menu.target = a.view->cursor;
    app_delete_targets(&a);
    make_file(m1);
    app_open_path(&a, trashdir);
    set_cursor(&a, "m1.txt");
    app_restore_trash(&a, a.view->cursor);
    char alternate[PATH_MAX];
    snprintf(alternate, sizeof alternate, "%s/m1 copy.txt", root);
    assert(unlink(alternate) == 0 && unlink(m1) == 0);
    app_open_path(&a, root);
    assert(fs_remove_recursive(trashdir) == 0);
    char metadata[PATH_MAX];
    snprintf(metadata, sizeof metadata, "%s.info", trashdir);
    assert(fs_remove_recursive(metadata) == 0);

    /* auto-refresh picks up external changes and keeps the cursor by name */
    char ar[PATH_MAX];
    snprintf(ar, sizeof ar, "%s/keepme.txt", root);
    make_file(ar);
    app_refresh(&a);
    set_cursor(&a, "keepme.txt");
    char extern_new[PATH_MAX];
    snprintf(extern_new, sizeof extern_new, "%s/znewfile.txt", root);
    make_file(extern_new);
    app_auto_refresh(&a);
    assert(has_name(&a, "znewfile.txt"));
    assert(a.view->cursor >= 0 && strcmp(view_entry(a.view, a.view->cursor)->name, "keepme.txt") == 0);
    assert(unlink(ar) == 0);
    assert(unlink(extern_new) == 0);

    /* favourites: trash accessor + drag-to-favourites (dirs only) */
    char tdir[PATH_MAX];
    app_trash_dir(tdir);
    assert(strcmp(tdir, trashdir) == 0);

    favourites.n = 0;
    snprintf(a.drag.source_dir, sizeof a.drag.source_dir, "%s", root);
    snprintf(a.drag.names[0], 256, "sub");          /* a directory */
    snprintf(a.drag.names[1], 256, "visible.txt");  /* a file */
    a.drag.n = 2;
    app_add_drag_to_favourites(&a);
    assert(favourites.n == 1);
    assert(strcmp(favourites.items[0].name, "sub") == 0);
    a.drag.n = 0;
    assert(fs_remove_recursive(cfgdir) == 0);

    app_free_tabs(&a);
    arena_destroy(&arena);

    assert(unlink(hidden) == 0);
    assert(unlink(visible) == 0);
    assert(rmdir(sub) == 0);
    assert(rmdir(root) == 0);

    return 0;
}
