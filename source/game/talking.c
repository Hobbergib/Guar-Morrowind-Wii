#include <stdio.h>
#include <string.h>

#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "game/journal.h"
#include "game/talking.h"
#include "game/topiclinks.h"
#include "scene/cellview.h"
#include "script/farrefs.h"
#include "script/localscripts.h"
#include "script/scriptmembers.h"
#include "script/scriptrun.h"
#include "script/scriptstore.h"
#include "world/globals.h"
#include "world/gmst.h"
#include "world/gametime.h"
#include "world/relations.h"

#define COMMON_NAME   "dialogue/common.gdl"
#define SPEAKERS_NAME "dialogue/speakers.bin"
#define ANSWERS_NAME  "dialogue/answers.bin"
#define QUESTS_NAME   "dialogue/quests.bin"

#define ANSWER_BYTES  0x10000 /* the longest a line can give the size of */
#define STRINGS_BYTES 4096    /* a result's table of strings */
#define SAID_BYTES    2048    /* a text with its names filled in: the game's have up to 512 */

/* What a talk needs besides the files, in MEM2. */
typedef struct Room {
    _Alignas(32) uint8_t answer[ANSWER_BYTES];
    _Alignas(32) uint8_t strings[STRINGS_BYTES];
    TalkLog log;
    Talk talk;
    uint8_t topics[TALK_TOPICS / 8];
    char said[SAID_BYTES];
} Room;

static DialogueFile s_file;
static bool s_ready;
static Room *s_room;
static Arena s_strings;

static bool s_open;
static ScriptTarget s_who; /* whom the player talks to; their cell and variables: this frame's */
static const LoadedScript *s_script;
static SpeakerFile s_speaker;
static bool s_talked_to; /* before this talk */
static int s_topic_count;
static uint32_t s_changes = 1, s_number;

static SpeakerFile s_quoted; /* talking_quote's, whose stand-in is this */
static ScriptTarget s_quote;

static bool s_asked; /* a talk with s_next begins */
static ScriptTarget s_next;

/* ---- the talk's host ----------------------------------------------------- */

/* Where they are, and their variables, as they are now: in the active cells
 * or, called on from afar or sent off by what they said, elsewhere. */
static void find_speaker(void)
{
    ScriptTarget now;
    if (localscripts_find_own(s_who.ref, &now, &s_script)) {
        s_who = now;
        return;
    }
    if (farrefs_find(s_who.object, &now) && now.ref.number == s_who.ref.number &&
        now.ref.file == s_who.ref.file)
        s_who = now;
    else
        s_who.cell = NULL; /* its name was the cell's that's gone */
    s_script = scriptmembers_own(&s_who);
}

static void refresh(void *of)
{
    (void)of;
    find_speaker();
    talkers_update_globals();
    talkers_meet(&s_room->talk.who, &s_who, s_script, s_talked_to);
}

static bool read_answer(void *of, const DialogueLine *line, DialogueAnswer *out)
{
    (void)of;
    return gamedata_read(ANSWERS_NAME, line->answer, s_room->answer, line->answer_size) &&
           dialoguefile_answer(s_room->answer, line->answer_size,
                               s_script ? scriptlocals_hash(s_script->name) : 0, out);
}

static void said(void *of, const char *title, const char *text)
{
    (void)of;
    TalkLog *log = &s_room->log;
    scriptrun_fill_in(&s_who, text, s_room->said, sizeof s_room->said);
    topiclinks_unmark(s_room->said);
    talklog_add(log, title || log->count ? TALKLOG_ANSWER : TALKLOG_GREETING, title, s_room->said);
    log_info("talk", "%s%s%s: %s", talking_name(), title ? " on " : "", title ? title : "",
             s_room->said);
}

static void run_result(void *of, const DialogueAnswer *answer)
{
    (void)of;
    if (!answer->program)
        return;
    LoadedScript result;
    char name[80], error[192];
    snprintf(name, sizeof name, "what %s says", talking_name());
    arena_reset(&s_strings);
    scriptmembers_make_room();
    if (!scriptstore_parse(answer->program, answer->program_size, &s_strings, &result))
        log_warn("talk", "%s: its result isn't one this version reads", name);
    else if (!scriptrun_result(&result.program, name, &s_who, error, sizeof error))
        log_warn("talk", "%s", error);
}

static void met(void *of)
{
    (void)of;
    relations_talked(s_who.ref);
}

static uint64_t topic_hash(int topic)
{
    return pack_hash(dialoguefile_title(&s_file, topic));
}

static bool knows(void *of, int topic)
{
    (void)of;
    return journal_knows(topic_hash(topic));
}

static void learn(void *of, int topic)
{
    (void)of;
    const uint64_t hash = topic_hash(topic);
    if (!journal_knows(hash) && !journal_learn(hash))
        log_warn("talk", "no room to remember the topic %s", dialoguefile_title(&s_file, topic));
}

static void heard(void *of, int topic, const DialogueLine *line)
{
    (void)of;
    if (!journal_heard(topic_hash(topic), line->id, pack_hash(s_who.object), talking_name()))
        log_warn("talk", "no room to remember what was said");
}

static const char *setting(void *of, const char *name)
{
    (void)of;
    return gmst_string(name, "");
}

static const TalkHost k_host = {
    .refresh = refresh,
    .answer = read_answer,
    .said = said,
    .run = run_result,
    .met = met,
    .knows = knows,
    .learn = learn,
    .heard = heard,
    .setting = setting,
};

/* ---- talks --------------------------------------------------------------- */

bool talking_is_open(void)
{
    return s_open;
}

void talking_end(void)
{
    if (s_open)
        log_info("talk", "the talk with %s is over", talking_name());
    s_open = false;
    talklog_clear(&s_room->log);
    s_changes++;
}

static void look_at_topics(void)
{
    s_topic_count = talk_topics(&s_room->talk, s_room->topics);
    s_changes++;
}

/* DialogueWindow::setPtr: what was said before stays when a script has
 * someone else speak up in the middle of a talk. */
static void begin(const ScriptTarget *who)
{
    const u64 start = gettime();
    s_who = *who;
    s_script = NULL;
    s_open = false;
    find_speaker();
    if (!s_ready || !talkers_open(who->object, &s_speaker)) {
        log_info("talk", "%s has nothing to say", who->object);
    } else if (s_speaker.record->flags & SPEAKER_DEAD) { /* DialogueManager::startDialogue */
        log_info("talk", "%s is dead", s_who.object);
    } else {
        const DialogueTalk talk = { .file = &s_file, .speaker = &s_speaker, .choice = -1 };
        s_talked_to = relations_have_talked(s_who.ref);
        s_open = true; /* messages that come up belong to it */
        s_number++;
        if (talk_start(&s_room->talk, &k_host, &talk)) {
            /* A message from just before (a script's Journal, then its
             * ForceGreeting) would be hidden by the window: it's in it. */
            const char *before = cellview_take_message();
            if (before)
                talking_message(before);
            look_at_topics();
            log_info("talk", "talking to %s (%s): %d topics, ready in %u ms", talking_name(),
                     s_who.object, s_topic_count, (unsigned)ticks_to_millisecs(gettime() - start));
            return;
        }
        log_info("talk", "%s has no greeting", s_who.object);
        s_open = false;
    }
    talking_end();
}

void talking_to(const ScriptTarget *who)
{
    if (!s_room || !who->actor || who->is_player)
        return;
    s_next = *who;
    s_next.cell = NULL; /* this frame's */
    memset(&s_next.locals, 0, sizeof s_next.locals);
    s_asked = true;
}

void talking_update(void)
{
    if (s_asked) {
        s_asked = false;
        begin(&s_next);
    }
    if (!s_open)
        return;
    /* As OpenMW's window, it's there till goodbye, wherever what was said
     * sends the two; not when the one who speaks is no more
     * (ReferenceInterface::checkReferenceAvailable). */
    const WorldChange *change = worldstate_find(s_who.ref);
    if (change && (change->flags & WS_DELETED))
        talking_end();
}

const Talk *talking_talk(void)
{
    return &s_room->talk;
}

const TalkLog *talking_log(void)
{
    return &s_room->log;
}

const char *talking_name(void)
{
    return s_speaker.record ? talkers_word(&s_speaker, WORD_NAME) : s_who.object;
}

int talking_disposition(void)
{
    if (!s_open || !(s_speaker.record->flags & SPEAKER_NPC))
        return -1;
    return talkers_disposition(&s_who);
}

const uint8_t *talking_topics(int *count)
{
    *count = s_topic_count;
    return s_room->topics;
}

uint32_t talking_changes(void)
{
    return s_changes + (s_room ? s_room->log.changes : 0);
}

uint32_t talking_number(void)
{
    return s_number;
}

void talking_ask(int topic)
{
    if (!s_open || s_room->talk.goodbye)
        return;
    talk_ask(&s_room->talk, topic);
    look_at_topics();
}

void talking_choose(int choice)
{
    if (!s_open || choice < 0 || choice >= s_room->talk.choice_count)
        return;
    talk_choose(&s_room->talk, s_room->talk.choices[choice].value);
    look_at_topics();
}

const char *talking_word(const ScriptTarget *target, TalkersWord word)
{
    if (target == &s_quote)
        return talkers_word(s_quoted.record ? &s_quoted : NULL, word);
    const bool speaks = s_open && target && target->has_ref && !target->is_player &&
                        target->ref.number == s_who.ref.number &&
                        target->ref.file == s_who.ref.file;
    return talkers_word(speaks ? &s_speaker : NULL, word);
}

/* ---- what was said before ------------------------------------------------ */

const DialogueFile *talking_file(void)
{
    return s_ready ? &s_file : NULL;
}

const char *talking_answer_text(const DialogueLine *line)
{
    DialogueAnswer answer;
    return s_ready &&
                   gamedata_read(ANSWERS_NAME, line->answer, s_room->answer, line->answer_size) &&
                   dialoguefile_answer(s_room->answer, line->answer_size, 0, &answer)
               ? answer.text
               : NULL;
}

bool talking_read_answers(uint32_t from, void *to, uint32_t size)
{
    return s_ready && gamedata_read(ANSWERS_NAME, from, to, size);
}

void talking_quote(const SpeakerFile *who, const char *text, char *out, size_t size)
{
    s_quoted = who ? *who : (SpeakerFile){ .record = NULL };
    memset(&s_quote, 0, sizeof s_quote);
    scriptrun_fill_in(&s_quote, text, out, size);
    topiclinks_unmark(out);
}

/* ---- what scripts do ----------------------------------------------------- */

bool talking_add_topic(const char *id)
{
    const int topic = s_ready ? dialoguefile_topic(&s_file, id) : -1;
    if (topic < 0)
        return false;
    learn(NULL, topic);
    if (s_open)
        s_changes++;
    return true;
}

bool talking_journal(const char *quest, int index, const ScriptTarget *who)
{
    const int q = journal_quest(quest);
    const GameTime *now = globals_time();
    if (q < 0)
        return false;
    const JournalDay when = { now ? now->days_passed : 0, now ? now->month : 0,
                              now ? now->day : 0 };
    if (!journal_add(q, index, when, pack_hash(who && who->has_ref ? who->object : "player")))
        return true;
    log_info("journal", "%s is at %d", quest, journal_index(q));
    const char *text = gmst_string("sJournalEntry", "Your journal has been updated.");
    if (!talking_message(text))
        cellview_show_message(text, (float)strlen(text) * gmst_float("fMessageTimePerChar", 0.1f));
    return true;
}

void talking_add_choice(const char *text, int value)
{
    if (!s_open)
        return;
    talk_add_choice(&s_room->talk, text, value);
    s_changes++;
}

void talking_say_goodbye(void)
{
    if (!s_open)
        return;
    talk_goodbye(&s_room->talk);
    s_changes++;
}

/* DialogueManager::clearInfoActor: only of the one talked to last. */
void talking_clear_info(const ScriptTarget *who)
{
    const int topic = s_room ? s_room->talk.last_topic : -1;
    if (topic >= 0 && s_speaker.record && who->ref.number == s_who.ref.number &&
        who->ref.file == s_who.ref.file)
        journal_unheard(topic_hash(topic), talking_name());
}

bool talking_message(const char *text)
{
    if (!s_open)
        return false;
    talklog_add(&s_room->log, TALKLOG_MESSAGE, NULL, text);
    return true;
}

/* ---- start-up ------------------------------------------------------------ */

static void open_journal(void)
{
    size_t size = 0;
    const void *quests = gamedata_load_kept(QUESTS_NAME, "quests", &size);
    const size_t need = quests ? journal_memory_size(quests, size) : 0;
    void *memory = need ? mem2_take((u32)need, "journal") : NULL;
    if (!memory || !journal_init(memory, need, quests, size))
        log_warn("talk", "no journal: the pack has no quests this version reads");
    else
        log_info("talk", "%d quests, a journal of %u KB", journal_quest_count(),
                 (unsigned)(need / 1024));
}

static void cmd_talk(int argc, char **argv)
{
    ScriptTarget who;
    if (argc < 2) {
        console_printf("%d quests; %d entries in the journal, %d topics known, %d answers heard",
                       journal_quest_count(), journal_written(), journal_known(),
                       journal_heard_count());
        return;
    }
    if (!strcmp(argv[1], "end")) { /* whatever's been asked */
        if (s_open)
            talking_end();
        return;
    }
    if (!scriptrun_find(argv[1], &who) || !who.actor || who.is_player)
        console_printf("no %s here to talk to", argv[1]);
    else
        talking_to(&who);
}

void talking_init(void)
{
    console_add_command(
        "talk", "talk [id|end]     talk to someone, or stop; or what's known so far", cmd_talk);
    size_t size = 0;
    void *common = gamedata_load_kept(COMMON_NAME, "dialogue", &size);
    if (!common || !dialoguefile_open(common, size, &s_file)) {
        log_warn("talk", "nobody can talk: the pack has no dialogue this version reads (build it "
                         "again with guarconv pack build)");
        return;
    }
    size_t people_size = 0;
    void *people = gamedata_load_kept(SPEAKERS_NAME, "who talks", &people_size);
    s_room = mem2_take(sizeof *s_room, "a talk");
    s_ready = people && s_room;
    if (!s_ready) {
        s_room = NULL;
        return;
    }
    memset(s_room, 0, sizeof *s_room);
    talklog_clear(&s_room->log);
    arena_init(&s_strings, "result", s_room->strings, sizeof s_room->strings);
    talkers_init(&s_file, people, people_size);
    open_journal();
    log_info("talk", "%d topics, %d people who talk (%u KB)", s_file.topic_count,
             s_file.speaker_count, (unsigned)(size / 1024));
}
