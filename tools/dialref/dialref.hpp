// What dialref's parts share: the game as OpenMW's loaders read it and as Guar's
// files have it, and one made-up moment of it.
#ifndef GUAR_DIALREF_H
#define GUAR_DIALREF_H

#include <map>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "core/pack.h"
#include "game/dialoguefile.h"
#include "game/dialoguefilter.h"
#include "game/topiclinks.h"
}

// One made-up moment: who talks to whom, and how things are.
struct State
{
    MWWorld::Thing player, speaker, target, worn;
    MWWorld::CellStore playerCell, speakerCell;
    MWMechanics::NpcStats playerStats, speakerStats;
    ESM::NPC playerRecord;
    bool exterior = false, quasi = false, aware = false, aggressive = false, talkedTo = false;
    int weather = 0, disposition = 0, choice = -1;
    uint64_t salt = 0;
    std::map<std::pair<ESM::RefId, ESM::RefId>, int> reactions; // changed since the start
    std::map<std::string, float> settings;
    // For a whole talk (talks.cpp), where scripts change things: its global
    // variables, and what came up on the screen.
    bool talk = false;
    std::map<std::string, float> globals;
    std::vector<std::string> shown;
};

namespace dialref
{
    struct Game
    {
        std::map<ESM::RefId, ESM::Dialogue> dialogues;
        std::unordered_map<const ESM::DialInfo*, int> order; // in its topic
        std::vector<ESM::NPC> speakers; // creatures have no race
        std::vector<bool> isNpc;
        std::map<ESM::RefId, ESM::Faction> factions;
        std::map<std::string, char> globals;
        std::map<std::string, Compiler::Locals> scripts;
        std::vector<ESM::RefId> races, cells;
        // What the lines compare each thing with, by function and name.
        std::map<std::pair<int, std::string>, std::vector<int>> asked;
        std::map<std::string, size_t> lines; // that name a speaker
    };
    extern Game game;

    struct Guar
    {
        std::vector<uint64_t> common, speaker; // aligned
        std::vector<uint8_t> speakers, answers;
        std::string quests; // the quests file's path
        DialogueFile file;
        SpeakerFile of;
    };
    extern Guar guar;

    extern State* now;
    extern std::mt19937 rng;
    int roll(int low, int high);
    bool chance(int percent);
    std::string lower(std::string s);
    int name(const ESM::RefId& id); // in Guar's file, or -1

    // The value something the lines ask about has now, by OpenMW's name for
    // the question (ESM::DialogueCondition::Function) and what it's about.
    int valueOf(int function, const std::string& name);
    bool openSpeaker(const std::string& id);
    void makeUp(State& s, size_t who);
    void toGuar(const State& s, DialoguePlayer& p, DialogueSpeaker& d);
    int askItems(void*, const char* id);
    int askDead(void*, const char* id);
    int askReaction(void*, int faction, int towards);

    // talks.cpp: whole talks, OpenMW's own code beside Guar's.
    int compareTalks(int talks);
}

#endif
