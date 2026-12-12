#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "script/scriptfmt.h"

/* Appending to a fixed buffer, cutting at its end. */
typedef struct Text {
    char *out;
    size_t size, len;
} Text;

static void add(Text *t, const char *s, size_t n)
{
    for (size_t i = 0; i < n && t->len + 1 < t->size; i++)
        t->out[t->len++] = s[i];
    t->out[t->len] = '\0';
}

static void add_str(Text *t, const char *s)
{
    add(t, s, strlen(s));
}

/* Misc::MessageFormatParser's flags */
enum { POSITIVE_SPACE = 1, POSITIVE_SIGN = 2, ALIGN_LEFT = 4, PREPEND_ZERO = 8, ALTERNATE = 16 };

/* OpenMW's parseNumber: digits as an int; past an int's range, the
 * fallback (std::from_chars fails), the digits still read. */
static int parse_number(const char *m, size_t *i, int fallback)
{
    if (!isdigit((unsigned char)m[*i]))
        return fallback;
    long long value = 0;
    bool overflow = false;
    while (isdigit((unsigned char)m[*i])) {
        value = value * 10 + (m[*i] - '0');
        if (value > 2147483647LL) {
            overflow = true;
            value = 0;
        }
        (*i)++;
    }
    return overflow ? fallback : (int)value;
}

/* Pads to width: fill before (or after, left-aligned), the padding cut to
 * the space left in the text, so a huge width can't run long. */
static size_t room(const Text *t)
{
    return t->size > t->len + 1 ? t->size - t->len - 1 : 0;
}

static void pad(Text *t, char fill, size_t count)
{
    if (count > room(t))
        count = room(t);
    for (size_t i = 0; i < count; i++)
        add(t, &fill, 1);
}

/* A string placeholder: std::format("{:[0][<>]{width}}", text cut to
 * precision): the fill is '0' with the zero flag, else a space. */
static void add_string(Text *t, const char *value, int flags, int width, int precision)
{
    size_t len = strlen(value);
    if (precision >= 0 && (size_t)precision < len)
        len = (size_t)precision;
    size_t fill = width > 0 && (size_t)width > len ? (size_t)width - len : 0;
    char c = (flags & PREPEND_ZERO) ? '0' : ' ';
    if (!(flags & ALIGN_LEFT))
        pad(t, c, fill);
    add(t, value, len);
    if (flags & ALIGN_LEFT)
        pad(t, c, fill);
}

/* A number placeholder, as std::format with the same flags: printf takes
 * the same ones, except that '#' does nothing to a decimal integer and
 * std::format's hexadecimal floats never have printf's "0x". The number is
 * formatted without its width, then padded: zeros go after the sign, and
 * not around inf or nan. */
static void add_number(Text *t, bool is_float, ScriptData value, int flags, int width,
                       int precision, char notation)
{
    char spec[16], *p = spec;
    *p++ = '%';
    if (flags & POSITIVE_SIGN)
        *p++ = '+';
    else if (flags & POSITIVE_SPACE)
        *p++ = ' ';
    if ((flags & ALTERNATE) && is_float)
        *p++ = '#';
    if (is_float && precision >= 0) {
        *p++ = '.';
        *p++ = '*';
    }
    *p++ = is_float ? notation : 'd';
    *p = '\0';
    if (precision > 400)
        precision = 400; /* a float has no more digits to show; cut, not slow */
    char buf[512];
    if (!is_float)
        snprintf(buf, sizeof buf, spec, (int)value.i);
    else if (precision >= 0)
        snprintf(buf, sizeof buf, spec, precision, (double)value.f);
    else
        snprintf(buf, sizeof buf, spec, (double)value.f);
    if (is_float && (notation == 'a' || notation == 'A')) {
        char *x = strstr(buf, notation == 'a' ? "0x" : "0X");
        if (x)
            memmove(x, x + 2, strlen(x + 2) + 1);
    }
    size_t len = strlen(buf);
    size_t fill = width > 0 && (size_t)width > len ? (size_t)width - len : 0;
    size_t sign = buf[0] == '-' || buf[0] == '+' || buf[0] == ' ';
    bool finite = !is_float || strpbrk(buf, "0123456789") != NULL;
    if (flags & ALIGN_LEFT) {
        add_str(t, buf);
        pad(t, ' ', fill);
    } else if ((flags & PREPEND_ZERO) && finite) {
        add(t, buf, sign);
        pad(t, '0', fill);
        add_str(t, buf + sign);
    } else {
        pad(t, ' ', fill);
        add_str(t, buf);
    }
}

/* MessageFormatParser::process with RuntimeMessageFormatter. */
static void format(ScriptRuntime *rt, const char *m, Text *t)
{
    for (size_t i = 0; m[i]; ++i) {
        if (m[i] != '%') {
            add(t, &m[i], 1);
            continue;
        }
        if (!m[++i])
            break;
        if (m[i] == '%') {
            add(t, "%", 1);
            continue;
        }
        int flags = 0;
        for (;; ++i) {
            if (m[i] == '-')
                flags |= ALIGN_LEFT;
            else if (m[i] == '+')
                flags |= POSITIVE_SIGN;
            else if (m[i] == ' ')
                flags |= POSITIVE_SPACE;
            else if (m[i] == '0')
                flags |= PREPEND_ZERO;
            else if (m[i] == '#')
                flags |= ALTERNATE;
            else
                break;
        }
        int width = parse_number(m, &i, -1);
        if (!m[i])
            break;
        int precision = -1;
        if (m[i] == '.') {
            ++i;
            precision = parse_number(m, &i, 0);
        }
        if (!m[i])
            break;
        char c = m[i];
        if (c == 's' || c == 'S') {
            if (!scriptvm_need(rt, 1))
                return;
            int index = scriptvm_at(rt, 0)->i;
            scriptvm_pop(rt);
            const char *value = scriptvm_string_literal(rt, index);
            if (rt->failed)
                return;
            add_string(t, value, flags, width, precision);
        } else if (c == 'd' || c == 'i' || strchr("fFeEgGaA", c)) {
            if (!scriptvm_need(rt, 1))
                return;
            ScriptData value = *scriptvm_at(rt, 0);
            scriptvm_pop(rt);
            bool is_float = !(c == 'd' || c == 'i');
            add_number(t, is_float, value, flags, width, precision, c == 'F' ? 'f' : c);
        } else {
            add(t, &c, 1);
        }
    }
}

/* ---- defines (OpenMW's components/interpreter/defines.cpp) ------------ */

typedef const char *(*TextGetter)(void *user);

typedef struct Define {
    const char *name;
    size_t in_dialogue, outside; /* offsets of ScriptContext getters; 0: none */
} Define;

#define GETTER(field) offsetof(ScriptContext, field)

/* sContextMethods, in OpenMW's order: the first that matches wins. */
static const Define k_defines[] = {
    { "nextpcrank", GETTER(get_pc_next_rank), 0 },
    { "pcnextrank", GETTER(get_pc_next_rank), 0 },
    { "faction", GETTER(get_npc_faction), 0 },
    { "pcclass", GETTER(get_pc_class), GETTER(get_pc_class) },
    { "pcname", GETTER(get_pc_name), GETTER(get_pc_name) },
    { "pcrace", GETTER(get_pc_race), GETTER(get_pc_race) },
    { "pcrank", GETTER(get_pc_rank), 0 },
    { "class", GETTER(get_npc_class), GETTER(get_pc_class) },
    { "cell", GETTER(get_current_cell_name), GETTER(get_current_cell_name) },
    { "race", GETTER(get_npc_race), GETTER(get_pc_race) },
    { "rank", GETTER(get_npc_rank), 0 },
    { "name", GETTER(get_actor_name), GETTER(get_pc_name) },
};

/* sActionBindings */
static const char *const k_actions[][2] = {
    { "actionslideright", "#{sRight}" },
    { "actionreadymagic", "#{sReady_Magic}" },
    { "actionprevweapon", "#{sPrevWeapon}" },
    { "actionnextweapon", "#{sNextWeapon}" },
    { "actiontogglerun", "#{sAuto_Run}" },
    { "actionslideleft", "#{sLeft}" },
    { "actionreadyitem", "#{sReady_Weapon}" },
    { "actionprevspell", "#{sPrevSpell}" },
    { "actionnextspell", "#{sNextSpell}" },
    { "actionrestmenu", "#{sRestKey}" },
    { "actionmenumode", "#{sInventory}" },
    { "actionactivate", "#{sActivate}" },
    { "actionjournal", "#{sJournal}" },
    { "actionforward", "#{sForward}" },
    { "actioncrouch", "#{sCrouch_Sneak}" },
    { "actionjump", "#{sJump}" },
    { "actionback", "#{sBack}" },
    { "actionuse", "#{sUse}" },
    { "actionrun", "#{sRun}" },
};

static bool starts_with(const char *text, const char *word)
{
    return strncasecmp(text, word, strlen(word)) == 0;
}

/* What follows an escape at text: the replacement, and how many characters
 * of text it used; 0 if none (left as it is). */
static size_t replace(ScriptContext *c, const char *text, bool dialogue, Text *t)
{
    char buf[64];
    for (size_t i = 0; i < sizeof k_actions / sizeof k_actions[0]; i++) {
        if (starts_with(text, k_actions[i][0])) {
            buf[0] = '\0';
            c->get_action_binding(c->user, k_actions[i][1], buf, sizeof buf);
            add_str(t, buf);
            return strlen(k_actions[i][0]);
        }
    }
    if (starts_with(text, "pccrimelevel")) {
        snprintf(buf, sizeof buf, "%d", c->get_pc_bounty(c->user));
        add_str(t, buf);
        return strlen("pccrimelevel");
    }
    for (size_t i = 0; i < sizeof k_defines / sizeof k_defines[0]; i++) {
        const Define *d = &k_defines[i];
        if (starts_with(text, d->name)) {
            size_t getter = dialogue ? d->in_dialogue : d->outside;
            if (getter) /* not every one is there outside dialogue */
                add_str(t, (*(TextGetter *)((char *)c + getter))(c->user));
            return strlen(d->name);
        }
    }
    /* A global variable: the longest name that matches (OpenMW sorts them
     * longest first). */
    const char *best = NULL;
    size_t best_len = 0;
    for (int i = 0; i < c->global_count(c->user); i++) {
        const char *name = c->global_name(c->user, i);
        size_t len = strlen(name);
        if (len > best_len && starts_with(text, name)) {
            best = name;
            best_len = len;
        }
    }
    if (!best)
        return 0;
    switch (c->get_global_type(c->user, best)) {
    case 's': snprintf(buf, sizeof buf, "%d", c->get_global_short(c->user, best)); break;
    case 'l': snprintf(buf, sizeof buf, "%d", c->get_global_long(c->user, best)); break;
    case 'f': snprintf(buf, sizeof buf, "%g", (double)c->get_global_float(c->user, best)); break;
    default: buf[0] = '\0'; break;
    }
    add_str(t, buf);
    return best_len;
}

void scriptfmt_defines(ScriptContext *c, const char *text, bool dialogue, char *out, size_t size)
{
    Text t = { out, size, 0 };
    if (size)
        out[0] = '\0';
    for (size_t i = 0; text[i];) {
        if (text[i] == '%' || text[i] == '^') {
            size_t used = replace(c, text + i + 1, dialogue, &t);
            if (used) {
                i += 1 + used; /* on after the name */
                continue;
            }
            /* Not one: OpenMW keeps the escape and steps past the next
             * character without looking at it ("%%PCName" stays). */
            add(&t, &text[i], 1);
            i++;
            if (text[i]) {
                add(&t, &text[i], 1);
                i++;
            }
            continue;
        }
        add(&t, &text[i], 1);
        i++;
    }
}

void scriptfmt_message(ScriptRuntime *rt, const char *text, char *out, size_t size)
{
    char formatted[SCRIPTVM_TEXT];
    Text t = { formatted, sizeof formatted, 0 };
    formatted[0] = '\0';
    format(rt, text, &t);
    if (rt->failed) {
        if (size)
            out[0] = '\0';
        return;
    }
    scriptfmt_defines(rt->context, formatted, false, out, size);
}
