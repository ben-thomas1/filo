#ifndef FILO_FUZZY_H
#define FILO_FUZZY_H

// Returns a non-negative score when `pattern` is a case-insensitive subsequence
// of `text`, or a negative value when it does not match. An empty pattern scores 0.
int fuzzy_score(const char *text, const char *pattern);

#endif
