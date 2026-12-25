#include <string.h>

#include "game/topiclinks.h"

#define MATCHES     128 /* in a piece of text: more than any of the game's has */
#define LONGEST     128 /* a marked topic's name */
#define PSEUDO_STAR 0x7F

static int lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static bool wanted(const uint8_t *only, int topic)
{
    return !only || (only[topic / 8] >> topic % 8 & 1);
}

/* Adds every topic whose whole name the text has at from. The topics are
 * sorted, so those that begin alike are together: low to high, fewer with
 * each letter, the one that ends here first. */
static int add_matches(const DialogueFile *file, const uint8_t *only, const char *text, int from,
                       int end, TopicLink *out, int count)
{
    int low = 0, high = file->topic_count;
    for (int depth = 0; low < high; depth++) {
        if (dialoguefile_title(file, low)[depth] == '\0') {
            if (depth > 0 && wanted(only, low) && count < MATCHES) {
                const uint16_t start = (uint16_t)from, stop = (uint16_t)(from + depth);
                out[count++] = (TopicLink){ start, stop, start, stop, (int16_t)low };
            }
            low++;
        }
        if (from + depth >= end)
            break;
        const int letter = lower((unsigned char)text[from + depth]);
        int first = low, last = high;
        while (first < last) { /* the first whose next letter is this or a later one */
            const int middle = (first + last) / 2;
            if (lower((unsigned char)dialoguefile_title(file, middle)[depth]) < letter)
                first = middle + 1;
            else
                last = middle;
        }
        low = first;
        last = high;
        while (first < last) { /* the first after this letter */
            const int middle = (first + last) / 2;
            if (lower((unsigned char)dialoguefile_title(file, middle)[depth]) <= letter)
                first = middle + 1;
            else
                last = middle;
        }
        high = first;
    }
    return count;
}

/* KeywordSearch::highlightKeywords, for the text from start to end. */
static int highlight(const DialogueFile *file, const uint8_t *only, const char *text, int start,
                     int end, TopicLink *out, int count, int max)
{
    TopicLink matches[MATCHES];
    int n = 0;
    for (int i = start; i < end; i++)
        if (i == start || strchr("\n\r \t'\"([", text[i - 1]))
            n = add_matches(file, only, text, i, end, matches, n);

    const int before = count;
    while (n > 0) {
        /* The longest of the first ones that overlap, one after another. */
        int longest = 0, size = 0;
        for (int i = 0; i < n; i++) {
            if (matches[i].end - matches[i].start > size) {
                size = matches[i].end - matches[i].start;
                longest = i;
            }
            if (i + 1 == n || matches[i].end <= matches[i + 1].start)
                break;
        }
        const TopicLink kept = matches[longest];
        if (count < max)
            out[count++] = kept;
        int left = 0;
        for (int i = 0; i < n; i++)
            if (i != longest && !(matches[i].start < kept.end && matches[i].end > kept.start))
                matches[left++] = matches[i];
        n = left;
    }
    /* In the text's order: OpenMW sorts all it has so far. */
    for (int i = before + 1; i < count; i++)
        for (int j = i; j > before && out[j - 1].start > out[j].start; j--) {
            const TopicLink swapped = out[j];
            out[j] = out[j - 1];
            out[j - 1] = swapped;
        }
    return count;
}

/* A marked topic: its name without the stand-ins for "*" at its end, which
 * count as "*" in the topic's name (Translation: "@word\x7F#"). */
static TopicLink marked(const DialogueFile *file, const uint8_t *only, const char *text, int start,
                        int end)
{
    int shown = end - 1;
    while (shown > start + 1 && (unsigned char)text[shown - 1] == PSEUDO_STAR)
        shown--;
    char name[LONGEST];
    const int size = end - start - 2;
    int topic = -1;
    if (size > 0 && size < LONGEST) {
        memcpy(name, text + start + 1, (size_t)size);
        memset(name + (shown - start - 1), '*', (size_t)(end - 1 - shown));
        name[size] = '\0';
        topic = dialoguefile_topic(file, name);
        if (topic >= 0 && !wanted(only, topic))
            topic = -1;
    }
    return (TopicLink){ (uint16_t)start, (uint16_t)end, (uint16_t)(start + 1), (uint16_t)shown,
                        (int16_t)topic };
}

void topiclinks_unmark(char *text)
{
    char *to = text;
    const char *end = NULL; /* of the mark it's in */
    for (const char *from = text; *from; from++) {
        if (!end && *from == '@' && (end = strchr(from, '#')) != NULL)
            continue;
        if (from == end) {
            end = NULL;
            continue;
        }
        if (!end || (unsigned char)*from != PSEUDO_STAR)
            *to++ = *from;
    }
    *to = '\0';
}

int topiclinks_find(const DialogueFile *file, const uint8_t *only, const char *text, TopicLink *out,
                    int max)
{
    const int length = (int)strlen(text);
    int count = 0, at = 0;
    while (at < length) {
        const char *begin = strchr(text + at, '@');
        const char *end = begin ? strchr(begin, '#') : NULL;
        if (!end)
            return highlight(file, only, text, at, length, out, count, max);
        const int start = (int)(begin - text), stop = (int)(end - text) + 1;
        if (start > at)
            count = highlight(file, only, text, at, start, out, count, max);
        if (count < max)
            out[count++] = marked(file, only, text, start, stop);
        at = stop;
    }
    return count;
}
