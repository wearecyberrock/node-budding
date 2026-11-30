/* Drive a race from plain C through the C API. Build with CMake (target c_demo). */
#include <stdio.h>
#include <string.h>

#include "nodebud.h"

int main(void) {
    int race = nb_race_new("{\"task\":\"lights\",\"seed\":3,\"cap\":29}");
    if (!race) {
        fprintf(stderr, "could not start a race: %s\n", nb_last_error());
        return 1;
    }
    printf("node budding %s\n", nb_version());
    for (int round = 0; round < 6; round++) {
        nb_race_step(race, 1000);
        char* state = nb_race_state(race, "summary");
        /* print just the lesson counter and the two "reach" numbers */
        const char* lesson = strstr(state, "\"lesson\":");
        const char* eden = strstr(state, "\"eden\":{");
        const char* std_ai = strstr(state, "\"std\":{");
        const char* er = eden ? strstr(eden, "\"reach\":") : NULL;
        const char* sr = std_ai ? strstr(std_ai, "\"reach\":") : NULL;
        int l = 0, e = -1, s = -1;
        if (lesson) sscanf(lesson, "\"lesson\":%d", &l);
        if (er) sscanf(er, "\"reach\":%d", &e);
        if (sr) sscanf(sr, "\"reach\":%d", &s);
        printf("lesson %5d   Eden counts to %2d   standard AI counts to %2d\n", l, e, s);
        nb_free(state);
    }
    char* result = nb_race_instruct(race, "SET calm on\nGROW class=5");
    printf("instructions: %s\n", result ? result : nb_last_error());
    nb_free(result);
    nb_race_free(race);
    return 0;
}
