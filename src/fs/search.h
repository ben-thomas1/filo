#pragma once
#include <limits.h>
#include <stddef.h>

typedef struct FileSearch FileSearch;
FileSearch *search_start(const char *root, const char *query, bool hidden);
void search_release(FileSearch *search);
size_t search_count(FileSearch *search);
bool search_running(FileSearch *search);
bool search_path(FileSearch *search, size_t index, char path[PATH_MAX]);
int search_error(FileSearch *search);
