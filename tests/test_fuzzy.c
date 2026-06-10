#include "fuzzy.h"

#include <assert.h>

int main(void) {
    /* empty pattern matches everything */
    assert(fuzzy_score("anything", "") == 0);

    /* subsequence matches, non-subsequence does not */
    assert(fuzzy_score("alpha.txt", "al") >= 0);
    assert(fuzzy_score("align.md", "al") >= 0);
    assert(fuzzy_score("beta.txt", "al") < 0);
    assert(fuzzy_score("alpha", "alpha") >= 0);
    assert(fuzzy_score("alp", "alpha") < 0);  /* pattern longer than match */

    /* case-insensitive */
    assert(fuzzy_score("README", "read") >= 0);

    /* consecutive / prefix matches outscore scattered ones */
    assert(fuzzy_score("abc", "ab") > fuzzy_score("axbxc", "ab"));
    assert(fuzzy_score("file", "fi") > fuzzy_score("profile", "fi"));

    /* match after a separator scores better than mid-word */
    assert(fuzzy_score("my-name", "name") > fuzzy_score("xxnamexx", "name"));

    return 0;
}
