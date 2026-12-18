// SexLab scenes (classic SexLab 1.6x and SexLab P+ 2.x) next to OStim's: which of a SexLab thread's events mean what,
// the scene ids kept for its threads, its stages' keys (each stage's profile file is named after its key, Profiles.h)
// and how a SexLab P+ stage is taken (it is asked for until the same answer comes back twice).
// No game types in here: it works on plain data only.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace SP
{
    // who runs a scene
    enum class Framework : std::uint8_t
    {
        kOStim,
        kSexLab,
        kTouch   // TKL: a touch session (Touch.cpp): the player and who he touches
    };

    // A SexLab thread sends each step of its scene as SendModEvent(<step>, <its thread number>) (sslThreadModel's
    // SetupThreadEvent - the same in classic SexLab and P+). What each step means here:
    enum class SexLabStep
    {
        kOther,       // not one of ours (every mod's SendModEvent comes by)
        kStart,       // the scene started: who stands where (AnimationStart)
        kNewStage,    // the scene moves to another stage or animation (StageStart, AnimationChange, LeadInEnd)
        kPlaces,      // someone moved, joined or left, or places were swapped (PositionChange, ActorChangeEnd, ActorsRelocated)
        kEnd          // the scene ends (AnimationEnding: its actors are let go of next; AnimationEnd: it is over)
    };

    namespace detail
    {
        // the game's strings ignore case: an event's name comes as it was first written anywhere in the game
        inline bool SameName(std::string_view a, std::string_view b)
        {
            if (a.size() != b.size()) return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                char x = a[i], y = b[i];
                if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
                if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
                if (x != y) return false;
            }
            return true;
        }
    }

    // exact names only: SetupThreadEvent also sends "<step>_<hook>" for every hook a mod set on the thread, and classic
    // SexLab "Player<step>" for a scene with the player in it - those are the same steps again
    inline SexLabStep ClassifySexLabStep(std::string_view a_name)
    {
        using detail::SameName;
        if (SameName(a_name, "AnimationStart")) return SexLabStep::kStart;
        if (SameName(a_name, "StageStart") || SameName(a_name, "AnimationChange") || SameName(a_name, "LeadInEnd")) return SexLabStep::kNewStage;
        if (SameName(a_name, "PositionChange") || SameName(a_name, "ActorChangeEnd") || SameName(a_name, "ActorsRelocated")) return SexLabStep::kPlaces;
        if (SameName(a_name, "AnimationEnding") || SameName(a_name, "AnimationEnd")) return SexLabStep::kEnd;
        return SexLabStep::kOther;
    }

    // the thread number the event carries (its text: "0" .. "14"); -1 = not a thread number
    inline int SexLabThreadNumber(std::string_view a_text)
    {
        if (a_text.empty() || a_text.size() > 3) return -1;
        int v = 0;
        for (char c : a_text) {
            if (c < '0' || c > '9') return -1;
            v = v * 10 + (c - '0');
        }
        return v <= 255 ? v : -1;
    }

    // the scene ids kept for SexLab's threads: OStim's own start at 0 and count up, SexLab numbers its threads 0 .. 14
    constexpr std::int32_t kSexLabScene = 0x40000000;
    inline std::int32_t    SexLabSceneId(int a_thread) { return kSexLabScene + a_thread; }
    inline bool            IsSexLabScene(std::int32_t a_scene) { return a_scene >= kSexLabScene; }

    // a stage's key (its profile file's name comes from it; OStim's are its scene node ids):
    //   classic SexLab   "sexlab.<the animation's registry id, lower case>.<stage number>"   (SexLab's ids ignore case)
    //   SexLab P+        "sexlabp.<scene id>.<stage id>"                                  (as P+ gives them: they keep case)
    // "" = not known
    inline std::string SexLabStageKey(std::string_view a_registry, int a_stage)
    {
        if (a_registry.empty() || a_stage < 1) return {};
        std::string k = "sexlab.";
        for (char c : a_registry) k += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
        return k + "." + std::to_string(a_stage);
    }
    inline std::string SexLabPlusStageKey(std::string_view a_scene, std::string_view a_stage)
    {
        if (a_scene.empty() || a_stage.empty()) return {};
        return "sexlabp." + std::string(a_scene) + "." + std::string(a_stage);
    }

    // SexLab P+ keeps its scene's stage in its own plugin and sets it only after its StageStart went out: the stage is
    // asked for (4 times a second for up to 10 s after each step, then every 2 s) and a new answer is taken once it comes back twice in a row -
    // an answer given in the middle of a change (the scene already new, its stage still the old one) is never taken
    struct StageConfirm
    {
        std::string current;     // the stage taken ("" = none yet)
        std::string candidate;   // a new answer, seen once so far

        // the scene moves on: whatever comes back next is new (also the same stage again)
        void Reset()
        {
            current.clear();
            candidate.clear();
        }
        // an answer ("" = no answer); true = the stage is now a_key
        bool Feed(const std::string& a_key)
        {
            if (a_key.empty() || a_key == current) {
                candidate.clear();
                return false;
            }
            if (a_key != candidate) {
                candidate = a_key;
                return false;
            }
            current = a_key;
            candidate.clear();
            return true;
        }
    };

    // When one SexLab P+ scene is asked for its stage (its native GetActiveScene and GetActiveStage, one round of two
    // calls), and what the answers make of it. P+'s StartStage sends its StageStart, runs its hooks (Papyrus: other
    // scripts get to run there - our calls too) and only then sets the stage (AdvanceScene, which also adds it to the
    // scene's stage history). So after a new stage's step, an answer naming the stage before - the last one in P+'s
    // stage history at the step, or the one taken last - doesn't count: P+ hasn't set the new one yet. For 2 s at most
    // (going to the stage it already was in shows nothing new). Then the same answer twice in a row (StageConfirm).
    // A round still out blocks the next (when Papyrus is slow its answers would never count otherwise) until it is
    // given up as lost after 3 s. Times in ms (GetTickCount64).
    struct PlusStagePoll
    {
        StageConfirm  confirm;
        std::uint32_t round = 0;      // the round out (0 = none)
        std::int64_t  askedAt = 0;    // when it went out
        int           answered = 0;   // bit 0 its scene id came back, bit 1 its stage id
        std::string   scene, stage;   // this round's answers
        std::int64_t  askAt = 0;      // the next round's time
        std::int64_t  fastUntil = 0;  // 4 times a second until then, every 2 s after it
        std::string   takenStage;     // the stage id of the stage taken last
        bool          stepPending = false;   // a new stage's step: answers naming the stage before don't count yet
        std::string   before1, before2;      // the stage before: the history's last at the step, the one taken last
        std::int64_t  stepAt = 0;

        // the scene starts (a_newStage false: P+'s AnimationStart goes out once its first stage plays) or moves to
        // another stage (a_last: P+'s stage history's last stage at the step): asked for 0.2 s later, 4 times a second
        // for up to 10 s; answers still out belong to the stage before
        void Step(std::int64_t a_now, bool a_newStage, std::string a_last)
        {
            confirm.Reset();
            round = 0;
            askAt = a_now + 200;
            fastUntil = a_now + 10000;
            stepPending = a_newStage;
            before1 = std::move(a_last), before2 = takenStage;
            stepAt = a_now;
        }
        bool Due(std::int64_t a_now) const
        {
            if (round != 0 && a_now - askedAt < 3000) return false;
            return a_now >= askAt;
        }
        // a round went out (its number, never 0)
        void Asked(std::int64_t a_now, std::uint32_t a_round)
        {
            round = a_round, askedAt = a_now, answered = 0;
            scene.clear(), stage.clear();
            askAt = a_now + (a_now < fastUntil ? 250 : 2000);
        }
        // an answer (a_what: 0 the scene id, 1 the stage id); true = a stage was taken, its key in a_key
        bool Answer(std::uint32_t a_round, int a_what, std::string a_value, std::int64_t a_now, std::string& a_key)
        {
            if (a_round == 0 || a_round != round || a_what < 0 || a_what > 1) return false;   // an old round's
            (a_what == 0 ? scene : stage) = std::move(a_value);
            answered |= 1 << a_what;
            if (answered != 3) return false;
            round = 0;
            const bool notYet = stepPending && !stage.empty() && (stage == before1 || stage == before2) && a_now - stepAt < 2000;
            if (!notYet && !stage.empty()) stepPending = false;   // P+ has moved on (or 2 s went by): its answers count
            if (!confirm.Feed(notYet ? std::string() : SexLabPlusStageKey(scene, stage))) return false;
            fastUntil = 0;   // taken: every 2 s from here (a safety net - every new stage sends its step)
            takenStage = stage;
            a_key = confirm.current;
            return true;
        }
    };
}
