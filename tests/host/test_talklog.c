/* game/talklog.c: what's been said, and what goes when there's no room. */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "game/talklog.h"

static const char *text(const TalkLog *log, int i)
{
    return log->text + log->entries[i].text;
}

static const char *title(const TalkLog *log, int i)
{
    return log->text + log->entries[i].title;
}

int main(void)
{
    TalkLog *log = malloc(sizeof *log);
    memset(log, 0, sizeof *log);
    talklog_clear(log);
    talklog_add(log, TALKLOG_GREETING, NULL, "Hello.");
    talklog_add(log, TALKLOG_ANSWER, "rumors", "None.");
    talklog_add(log, TALKLOG_MESSAGE, "", "Your journal has been updated.");
    CHECK(log->count == 3 && log->entries[0].title == 0 && log->entries[2].title == 0);
    CHECK(!strcmp(text(log, 0), "Hello.") && !strcmp(title(log, 0), ""));
    CHECK(!strcmp(text(log, 1), "None.") && !strcmp(title(log, 1), "rumors"));
    CHECK(log->entries[2].kind == TALKLOG_MESSAGE);

    printf("full, what was said first goes, and the rest stays whole\n");
    static char said[2000], name[16];
    const uint32_t before = log->changes;
    for (int i = 0; i < 1000; i++) {
        const int size = 1 + i * 37 % 1900;
        memset(said, 'a' + i % 26, (size_t)size);
        said[size] = '\0';
        snprintf(name, sizeof name, "t%d", i);
        talklog_add(log, TALKLOG_ANSWER, i % 3 ? name : NULL, said);
        CHECK(log->used <= TALKLOG_BYTES && log->count <= TALKLOG_ENTRIES);
        CHECK(!strcmp(text(log, log->count - 1), said));
        for (int k = 0; k < log->count && i >= 300; k++) {
            const int which = i - (log->count - 1 - k), length = 1 + which * 37 % 1900;
            snprintf(name, sizeof name, "t%d", which);
            CHECK((int)strlen(text(log, k)) == length && text(log, k)[0] == 'a' + which % 26);
            CHECK(!strcmp(title(log, k), which % 3 ? name : ""));
        }
    }
    CHECK(log->changes == before + 1000);
    printf("many short ones\n");
    for (int i = 0; i < 3 * TALKLOG_ENTRIES; i++)
        talklog_add(log, TALKLOG_ANSWER, NULL, "x");
    CHECK(log->count == TALKLOG_ENTRIES && !strcmp(text(log, 0), "x"));
    printf("one too long is cut\n");
    char *big = malloc(TALKLOG_BYTES);
    memset(big, 'b', TALKLOG_BYTES - 1);
    big[TALKLOG_BYTES - 1] = '\0';
    talklog_add(log, TALKLOG_ANSWER, big, big);
    CHECK(strlen(text(log, log->count - 1)) == TALKLOG_BYTES / 4);
    talklog_clear(log);
    CHECK(log->count == 0);
    free(big);
    free(log);
    return check_done("talklog");
}
