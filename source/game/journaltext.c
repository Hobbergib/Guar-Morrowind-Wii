#include <string.h>

#include "core/mem2.h"
#include "game/journaltext.h"
#include "game/talkers.h"
#include "game/talking.h"
#include "world/gmst.h"

#define TEXT_BYTES 4096        /* the game's have up to 512, before names are filled in */
#define HELD_BYTES (96 * 1024) /* a topic's answers: "latest rumors" has 64 KB */

static char s_text[TEXT_BYTES], s_name[96];
static uint8_t *s_held; /* a part of the answers' file, of so many bytes */
static uint32_t s_held_from, s_held_size;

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

static const DialogueLine *heard_line(int topic, const JournalHeard *h, SpeakerFile *speaker)
{
    if (!talkers_open_half(h->who, speaker))
        memset(speaker, 0, sizeof *speaker);
    return find_line(talking_file(), speaker, topic, h->line);
}

void journaltext_init(void)
{
    s_held = mem2_take(HELD_BYTES, "a topic's answers in the journal");
}

void journaltext_read_ahead(const JournalBook *topic)
{
    uint32_t from = UINT32_MAX, end = 0;
    for (int i = 0; i < topic->count; i++) {
        SpeakerFile speaker;
        const JournalHeard h = journal_heard_at(topic->items[i]);
        const DialogueLine *line = heard_line(topic->about, &h, &speaker);
        if (!line)
            continue;
        from = line->answer < from ? line->answer : from;
        end = line->answer + line->answer_size > end ? line->answer + line->answer_size : end;
    }
    s_held_from = from;
    s_held_size = end <= from ? 0 : end - from < HELD_BYTES ? end - from : HELD_BYTES;
    if (!s_held || !s_held_size || !talking_read_answers(from, s_held, s_held_size))
        s_held_size = 0;
}

static const char *answer_text(const DialogueLine *line)
{
    const uint32_t at = line->answer - s_held_from;
    if (line->answer < s_held_from || at >= s_held_size || line->answer_size > s_held_size - at)
        return talking_answer_text(line);
    DialogueAnswer answer;
    return dialoguefile_answer(s_held + at, line->answer_size, 0, &answer) ? answer.text : NULL;
}

static bool heard(void *of, int topic, const JournalHeard *h, const char **who, const char **text)
{
    (void)of;
    SpeakerFile speaker;
    const DialogueLine *line = heard_line(topic, h, &speaker);
    const char *said = line ? answer_text(line) : NULL;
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
