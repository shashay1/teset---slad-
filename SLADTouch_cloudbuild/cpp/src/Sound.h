#pragma once
// SexLab Alpha Touching: what the session sounds like.
//   PPA's own impact / wet sounds (its .wav files, as PPA plays them: Recoiling Buns recognises them and ripples her),
//   SexLab's sound effects (SexLab.esm), and her voice - IVDT's voice pack for her (the same slot IVDT picks for her in
//   a SexLab scene), or SexLab's own female voices when IVDT is not there.
#include <string_view>

namespace Touch::Sfx
{
    void Load();   // once after the data load

    enum class Hole
    {
        kVagina,
        kAnus,
        kMouth
    };
    // one of PPA's sounds of that hole: an impact (clap) or a wet one, at a place in the world
    void Ppa(Hole a_hole, bool a_clap, const RE::NiPoint3& a_at, float a_volume);

    enum class SL
    {
        kSquish,
        kSuck,
        kMixed,
        kOrgasm
    };
    void SexLab(SL a_which, const RE::NiPoint3& a_at, float a_volume);
    // a sound form (a SNDR: a piece of gear's own pickup sound, say) at a place in the world
    void Descriptor(RE::BGSSoundDescriptorForm* a_desc, const RE::NiPoint3& a_at, float a_volume);

    // her voice: an IVDT topic by its name ("BreathySoft", "Orgasm", ...), following her head. a_interrupt cuts what she
    // is saying. False: nothing to play.
    bool Voice(RE::Actor* a_her, std::string_view a_topic, float a_volume, bool a_interrupt);
    bool VoicePlaying();
    void VoiceStop();
    void VoiceReset();   // a new session: her slot is looked up again (and her SexLab voice forgotten)
    // her own SexLab voice, for when IVDT has none for her (any may be null)
    void SetSexLabVoice(RE::TESSound* a_mild, RE::TESSound* a_medium, RE::TESSound* a_hot, RE::TESSound* a_orgasm, RE::TESSound* a_muffled);
}
