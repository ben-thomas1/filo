#include "fuzzy.h"

#include <ctype.h>
#include <stddef.h>

static bool is_sep(char c) {
    return c == '-' || c == '_' || c == ' ' || c == '.' || c == '/';
}

int fuzzy_score(const char *text, const char *pattern) {
    if (!text || !pattern) {
        return -1;
    }
    if (pattern[0] == '\0') {
        return 0;
    }

    int score = 0;
    size_t ti = 0;
    ptrdiff_t last = -2;

    for (size_t pi = 0; pattern[pi]; pi++) {
        char pc = (char)tolower((unsigned char)pattern[pi]);
        bool found = false;
        while (text[ti]) {
            if ((char)tolower((unsigned char)text[ti]) == pc) {
                int bonus = 1;
                if (ti == 0) {
                    bonus += 5;  // start of name
                } else if (is_sep(text[ti - 1])) {
                    bonus += 4;  // after a separator
                }
                if ((ptrdiff_t)ti == last + 1) {
                    bonus += 3;  // consecutive run
                }
                score += bonus;
                last = (ptrdiff_t)ti;
                ti++;
                found = true;
                break;
            }
            ti++;
        }
        if (!found) {
            return -1;
        }
    }

    return score;
}
