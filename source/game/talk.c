#include <string.h>

#include "game/talk.h"
#include "game/topiclinks.h"

static bool has(const uint8_t *bits, int topic)
{
    return bits[topic / 8] & (1 << (topic % 8));
}

static int topic_count(const Talk *t)
{
    const int count = t->who.file->topic_count;
    return count < TALK_TOPICS ? count : TALK_TOPICS;
}

static void forget_choices(Talk *t)
{
    t->who.choice = -1;
    t->in_choice = false;
    t->choice_count = 0;
    t->choice_used = 0;
}

/* Filter::search over a topic, with things as they are now. */
static DialogueFound search(Talk *t, int topic, bool refusal)
{
    t->host->refresh(t->host->of);
    return dialoguefilter_search(&t->who, topic, refusal, false);
}

/* updateActorKnownTopics: what the speaker has an answer about, a refusal
 * too. What colours the topics by whether they've been asked about is left
 * out: OpenMW has it off ("color topic enable"). */
static void look_for_answers(Talk *t)
{
    t->host->refresh(t->host->of);
    DialogueTalk who = t->who;
    who.choice = -1;
    memset(t->answers, 0, sizeof t->answers);
    int refuses = -1; /* whether they've a refusal, once that's been asked */
    for (int i = 0; i < topic_count(t); i++) {
        if (who.file->topics[i].type != TOPIC_TOPIC)
            continue;
        bool refused = false;
        bool answer = dialoguefilter_find(&who, i, false, &refused) != NULL;
        if (!answer && refused) {
            if (refuses < 0)
                refuses = t->refusal >= 0 &&
                          dialoguefilter_find(&who, t->refusal, false, &refused) != NULL;
            answer = refuses > 0;
        }
        if (answer)
            t->answers[i / 8] |= (uint8_t)(1 << (i % 8));
    }
}

/* addTopicsFromText */
static void learn_from(Talk *t, const char *text)
{
    TopicLink links[TALK_LINKS];
    look_for_answers(t);
    const int n = topiclinks_find(t->who.file, NULL, text, links, TALK_LINKS);
    for (int i = 0; i < n; i++)
        if (links[i].topic >= 0 && links[i].topic < TALK_TOPICS && has(t->answers, links[i].topic))
            t->host->learn(t->host->of, links[i].topic);
}

bool talk_start(Talk *t, const TalkHost *host, const DialogueTalk *who)
{
    t->host = host;
    t->who = *who;
    t->last_topic = -1;
    t->goodbye = false;
    t->refusal = dialoguefile_topic(who->file, "Info Refusal");
    forget_choices(t);
    memset(t->answers, 0, sizeof t->answers);
    for (int i = 0; i < topic_count(t); i++) {
        if (t->who.file->topics[i].type != TOPIC_GREETING)
            continue;
        const DialogueFound found = search(t, i, false);
        DialogueAnswer answer;
        if (!found.line || !host->answer(host->of, found.line, &answer))
            continue;
        host->met(host->of);
        host->said(host->of, NULL, answer.text);
        host->run(host->of, &answer);
        t->last_topic = i;
        learn_from(t, answer.text);
        return true;
    }
    return false;
}

/* A persuasion's title: the setting named so ("Admire Success":
 * sAdmireSuccess). */
static const char *title_of(const Talk *t, int topic)
{
    const char *id = dialoguefile_title(t->who.file, topic);
    if (t->who.file->topics[topic].type != TOPIC_PERSUASION)
        return id;
    char name[64] = "s";
    size_t used = 1;
    for (const char *p = id; *p && used + 1 < sizeof name; p++)
        if (*p != ' ')
            name[used++] = *p;
    name[used] = '\0';
    return t->host->setting(t->host->of, name);
}

void talk_execute(Talk *t, int topic)
{
    const TalkHost *host = t->host;
    const DialogueFound found = search(t, topic, true);
    DialogueAnswer answer;
    if (!found.line || !host->answer(host->of, found.line, &answer))
        return;
    host->said(host->of, title_of(t, topic), answer.text);
    /* The refusal is of another topic: that isn't what they know about it. */
    if (t->who.file->topics[topic].type == TOPIC_TOPIC && found.topic == topic)
        host->heard(host->of, topic, found.line);
    t->last_topic = topic;
    host->run(host->of, &answer);
    learn_from(t, answer.text);
}

void talk_ask(Talk *t, int topic)
{
    if (!t->in_choice && topic >= 0 && topic < topic_count(t) &&
        t->who.file->topics[topic].type == TOPIC_TOPIC)
        talk_execute(t, topic);
}

void talk_choose(Talk *t, int value)
{
    const TalkHost *host = t->host;
    const int topic = t->last_topic;
    t->who.choice = value;
    const int type = topic >= 0 ? t->who.file->topics[topic].type : -1;
    if (type == TOPIC_TOPIC || type == TOPIC_GREETING) {
        const DialogueFound found = search(t, topic, true);
        DialogueAnswer answer;
        const bool said = found.line && host->answer(host->of, found.line, &answer);
        if (said)
            learn_from(t, answer.text);
        forget_choices(t);
        if (said) {
            host->said(host->of, NULL, answer.text);
            if (type == TOPIC_TOPIC && found.topic == topic)
                host->heard(host->of, topic, found.line);
            host->run(host->of, &answer);
        }
    }
    look_for_answers(t);
}

int talk_topics(Talk *t, uint8_t *out)
{
    int count = 0;
    look_for_answers(t);
    memset(out, 0, TALK_TOPICS / 8);
    for (int i = 0; i < topic_count(t); i++) {
        if (!has(t->answers, i) || !t->host->knows(t->host->of, i))
            continue;
        out[i / 8] |= (uint8_t)(1 << (i % 8));
        count++;
    }
    return count;
}

void talk_add_choice(Talk *t, const char *text, int value)
{
    t->in_choice = true;
    const size_t size = strlen(text) + 1;
    if (t->choice_count >= TALK_CHOICES || size > sizeof t->choice_text - t->choice_used)
        return;
    char *at = t->choice_text + t->choice_used;
    memcpy(at, text, size);
    t->choice_used += size;
    t->choices[t->choice_count++] = (TalkChoice){ value, at };
}

void talk_goodbye(Talk *t)
{
    t->in_choice = false;
    t->goodbye = true;
}
