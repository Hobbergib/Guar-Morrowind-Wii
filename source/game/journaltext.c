#include <string.h>

#include "game/journaltext.h"
#include "game/talkers.h"
#include "game/talking.h"
#include "world/gmst.h"

#define TEXT_BYTES 4096 /* the game's have up to 512, before names are filled in */

static char s_text[TEXT_BYTES], s_name[96];

static const char *setting(void *of, const char *name, const char *otherwise)
{
    (void)of;
    return gmst_string(name, otherwise);
}

static const char *entry(void *of, const JournalEntry *e)
{
    (void)of;
    if (!strpbrk(e->text, "%@")) /* all but three of the game's 4,036 */
        return e->text;
    SpeakerFile who;
    talking_quote(talkers_open_half(e->who, &who) ? &who : NULL, e->text, s_text, sizeof s_text);
    return s_text;
}

/* The line, of those anyone can say about it or the speaker's own. */
static const DialogueLine *find_line(const DialogueFile *file, const SpeakerFile *who, int topic,
                                     uint32_t id)
{
    const DialogueTopic *t = &file->topics[topic];
    for (int i = 0; i < t->count; i++)
        if (file->lines[t->first + i].id == id)
            return &file->lines[t->first + i];
    for (int i = 0; who->record && i < who->record->lines; i++)
        if (who->lines[i].topic == topic && who->lines[i].id == id)
            return &who->lines[i];
    return NULL;
}

static bool heard(void *of, int topic, const JournalHeard *h, const char **who, const char **text)
{
    (void)of;
    SpeakerFile speaker;
    if (!talkers_open_half(h->who, &speaker))
        memset(&speaker, 0, sizeof speaker);
    const DialogueLine *line = find_line(talking_file(), &speaker, topic, h->line);
    const char *said = line ? talking_answer_text(line) : NULL;
    if (!said)
        return false;
    talking_quote(speaker.record ? &speaker : NULL, said, s_text, sizeof s_text);
    strncpy(s_name, speaker.record ? talkers_word(&speaker, WORD_NAME) : "", sizeof s_name - 1);
    *who = s_name;
    *text = s_text;
    return true;
}

const JournalBookHost *journaltext_host(void)
{
    static JournalBookHost s_host = { .setting = setting, .entry = entry, .heard = heard };
    s_host.file = talking_file();
    return s_host.file ? &s_host : NULL;
}
