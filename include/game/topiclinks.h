/*
 * topiclinks.h - the topics a text names: what can be asked about next.
 * OpenMW's MWDialogue::KeywordSearch (apps/openmw/mwdialogue/
 * keywordsearch.cpp), which finds the same with a tree: here the topics are
 * sorted, and a word is looked up letter by letter among them.
 *
 * A topic is named where a word begins with its whole name, whatever the
 * case ("guards" names "guard"); of names that overlap the longest counts.
 * A translated game's texts can also mark them ("@word#").
 *
 * Plain C, compared with OpenMW's on a PC (tools/dialref). Memory: the
 * stack's, a few KB.
 */
#ifndef GUAR_GAME_TOPICLINKS_H
#define GUAR_GAME_TOPICLINKS_H

#include "game/dialoguefile.h"

typedef struct TopicLink {
    uint16_t start, end;             /* in the text, its marks too */
    uint16_t shown_start, shown_end; /* without them */
    int16_t topic;                   /* -1: marked, but there's no such topic */
} TopicLink;

/* Takes the marks out of a text, for showing it: the topics it names are
 * found in it all the same, but for those a translation marks in another
 * form. */
void topiclinks_unmark(char *text);

/* The links in a text, in order; at most max. only: a bit per topic (topic /
 * 8, 1 << topic % 8) of those looked for, or NULL for all of them. */
int topiclinks_find(const DialogueFile *file, const uint8_t *only, const char *text, TopicLink *out,
                    int max);

#endif
