// SexLab Alpha Touching: sounds (Sound.h)
#include "PCH.h"

#include "Sound.h"

namespace logger = SKSE::log;

#include <filesystem>
#include <fstream>
#include <random>

namespace Touch::Sfx
{
    namespace
    {
        std::mt19937& Rng()
        {
            static std::mt19937 r{ std::random_device{}() };
            return r;
        }
        template <class T>
        const T& Pick(const std::vector<T>& a_list)
        {
            std::uniform_int_distribution<std::size_t> d(0, a_list.size() - 1);
            return a_list[d(Rng())];
        }

        // ---------------------------------------------------------------- PPA's sounds
        struct HoleFiles
        {
            std::vector<std::string> clap, wet;
            float                    clapScale = 1.0f, wetScale = 1.0f;
        };
        HoleFiles g_holes[3];

        std::string Trim(std::string t)
        {
            while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r')) t.pop_back();
            std::size_t i = 0;
            while (i < t.size() && (t[i] == ' ' || t[i] == '\t')) ++i;
            return t.substr(i);
        }
        // "Sound\\Fx\\ppa\\vagina\\clap*.wav" (TOML escapes) -> the files it names, as "Sound\Fx\ppa\vagina\clap01.wav"
        std::vector<std::string> Glob(const std::string& a_pattern)
        {
            std::string pat;
            for (std::size_t i = 0; i < a_pattern.size(); ++i) {
                if (a_pattern[i] == '\\' && i + 1 < a_pattern.size() && a_pattern[i + 1] == '\\') ++i;
                pat += a_pattern[i] == '/' ? '\\' : a_pattern[i];
            }
            std::vector<std::string> out;
            const auto               cut = pat.rfind('\\');
            if (cut == std::string::npos) return out;
            const std::string dir = pat.substr(0, cut), mask = pat.substr(cut + 1);
            const auto        star = mask.find('*');
            const std::string head = star == std::string::npos ? mask : mask.substr(0, star), tail = star == std::string::npos ? "" : mask.substr(star + 1);
            const auto        lower = [](std::string s) {
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                return s;
            };
            try {
                for (auto& e : std::filesystem::directory_iterator(std::filesystem::path("Data") / dir)) {
                    if (!e.is_regular_file()) continue;
                    const std::string name = e.path().filename().string(), l = lower(name);
                    if (l.size() < head.size() + tail.size() || l.compare(0, head.size(), lower(head)) != 0 ||
                        l.compare(l.size() - tail.size(), tail.size(), lower(tail)) != 0)
                        continue;
                    out.push_back(dir + "\\" + name);
                }
            } catch (const std::exception&) {
            }
            return out;
        }
        void LoadPpaSounds()
        {
            for (auto& h : g_holes) h = HoleFiles{};
            std::ifstream in("Data\\SKSE\\Plugins\\accurate-penetration.toml");
            if (!in) return;
            std::string section, line;
            while (std::getline(in, line)) {
                line = Trim(line);
                if (line.empty() || line[0] == '#') continue;
                if (line[0] == '[') {
                    section = line;
                    continue;
                }
                const int h = section == "[SoundEffects.Vagina]" ? 0 : section == "[SoundEffects.Anus]" ? 1 : section == "[SoundEffects.Mouth]" ? 2 : -1;
                if (h < 0) continue;
                const auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                const std::string key = Trim(line.substr(0, eq)), val = Trim(line.substr(eq + 1));
                auto&             hole = g_holes[h];
                if (key == "ClapSoundVolumeScale") hole.clapScale = std::strtof(val.c_str(), nullptr);
                else if (key == "WetSoundVolumeScale") hole.wetScale = std::strtof(val.c_str(), nullptr);
                else if (key == "ClapSounds" || key == "WetSounds") {
                    auto&       list = key == "ClapSounds" ? hole.clap : hole.wet;
                    std::size_t p = 0;
                    while ((p = val.find('"', p)) != std::string::npos) {
                        const auto q = val.find('"', p + 1);
                        if (q == std::string::npos) break;
                        for (auto& f : Glob(val.substr(p + 1, q - p - 1))) list.push_back(f);
                        p = q + 1;
                    }
                }
            }
            const char* names[3] = { "vagina", "anus", "mouth" };
            for (int h = 0; h < 3; ++h) logger::info("touch: PPA's sounds for her {} - {} impact, {} wet", names[h], g_holes[h].clap.size(), g_holes[h].wet.size());
        }

        void PlayFile(const std::string& a_path, const RE::NiPoint3& a_at, float a_volume)
        {
            auto* mgr = RE::BSAudioManager::GetSingleton();
            if (!mgr || a_volume <= 0.01f) return;
            RE::BSResource::ID id;
            id.GenerateFromPath(a_path.c_str());
            RE::BSSoundHandle h;
            mgr->GetSoundHandleByFile(h, id, 0x1A, 1);   // (the engine's own entry PPA uses: Recoiling Buns watches it)
            if (!h.IsValid()) return;
            h.SetPosition(a_at);
            h.SetVolume(a_volume);
            h.Play();
        }
        void PlayDescriptor(RE::BSISoundDescriptor* a_desc, const RE::NiPoint3* a_at, RE::NiAVObject* a_follow, float a_volume, RE::BSSoundHandle* a_keep)
        {
            auto* mgr = RE::BSAudioManager::GetSingleton();
            if (!mgr || !a_desc || a_volume <= 0.01f) return;
            RE::BSSoundHandle h;
            if (!mgr->GetSoundHandle(h, a_desc, 0x1A) || !h.IsValid()) return;
            if (a_follow) h.SetObjectToFollow(a_follow);
            else if (a_at) h.SetPosition(*a_at);
            h.SetVolume(a_volume);
            h.Play();
            if (a_keep) *a_keep = h;
        }

        // ---------------------------------------------------------------- SexLab
        RE::TESSound* g_sl[4]{};
        RE::TESSound* g_slVoice[8][3]{};   // Female01..08: hot, medium, mild

        // ---------------------------------------------------------------- IVDT
        struct Topic
        {
            const char*   name;
            std::uint32_t slot1, slot2;
        };
        constexpr Topic kTopics[] = {
#include "IvdtTopics.inl"
        };
        constexpr int    kTopicCount = int(std::size(kTopics));
        constexpr int    kSlots = 32, kFirstAddonSlot = 3;
        constexpr auto   kIvdtPlugin = "IntelligentVoicedDirtyTalk.esp";
        constexpr auto   kAddonPlugin = "IVDT Random Voices.esp";
        constexpr std::uint32_t kAddonBase = 0x800;

        RE::BGSSoundDescriptorForm* IvdtForm(int a_slot, int a_topic)
        {
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh || a_topic < 0 || a_topic >= kTopicCount) return nullptr;
            if (a_slot == 1) return dh->LookupForm<RE::BGSSoundDescriptorForm>(kTopics[a_topic].slot1, kIvdtPlugin);
            if (a_slot == 2) return dh->LookupForm<RE::BGSSoundDescriptorForm>(kTopics[a_topic].slot2, kIvdtPlugin);
            return dh->LookupForm<RE::BGSSoundDescriptorForm>(kAddonBase + std::uint32_t(((a_slot - kFirstAddonSlot) * kTopicCount + a_topic) * 2), kAddonPlugin);
        }
        bool HasFiles(RE::BGSSoundDescriptorForm* a_form)
        {
            auto* def = a_form && a_form->soundDescriptor ? skyrim_cast<RE::BGSStandardSoundDef*>(a_form->soundDescriptor) : nullptr;
            return def && !def->soundFiles.empty();
        }
        int TopicIndex(std::string_view a_name)
        {
            for (int i = 0; i < kTopicCount; ++i)
                if (a_name == kTopics[i].name) return i;
            return -1;
        }
        // (IVDT Random Voices' own pick: rendezvous hashing over the slots with sound, so she sounds as in its scenes)
        std::uint64_t Mix(std::uint64_t x)
        {
            x += 0x9E3779B97F4A7C15ull;
            x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
            x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
            return x ^ (x >> 31);
        }
        std::uint32_t g_mask = 0;
        bool          g_maskRead = false;
        RE::FormID    g_slotFor = 0;
        int           g_slot = 0;
        int SlotOf(RE::Actor* a_her)
        {
            if (!g_maskRead) {
                g_maskRead = true, g_mask = 0;
                const int oh = TopicIndex("Oh");
                for (int s = 1; s <= kSlots; ++s)
                    if (HasFiles(IvdtForm(s, oh))) g_mask |= 1u << (s - 1);
                logger::info("touch: IVDT voice slots with sound: {:08X}", g_mask);
            }
            if (g_slotFor == a_her->GetFormID()) return g_slot;
            std::uint64_t key = a_her->GetFormID();
            if (auto* base = a_her->GetActorBase(); base && !a_her->IsPlayerRef()) key = (key << 32) ^ base->GetFormID();
            int           best = 0;
            std::uint64_t bestW = 0;
            for (int s = 1; s <= kSlots; ++s) {
                if (!(g_mask & (1u << (s - 1)))) continue;
                const auto w = Mix(key ^ (std::uint64_t(s) * 0xD6E8FEB86659FD93ull));
                if (!best || w > bestW) best = s, bestW = w;
            }
            g_slotFor = a_her->GetFormID(), g_slot = best;
            logger::info("touch: {}'s voice - IVDT slot {}", a_her->GetName(), best);
            return best;
        }

        RE::BSSoundHandle g_voice;
        RE::TESSound*     g_herVoice[5]{};   // her SexLab voice: mild, medium, hot, climax, muffled
    }

    void SetSexLabVoice(RE::TESSound* a_mild, RE::TESSound* a_medium, RE::TESSound* a_hot, RE::TESSound* a_orgasm, RE::TESSound* a_muffled)
    {
        g_herVoice[0] = a_mild, g_herVoice[1] = a_medium, g_herVoice[2] = a_hot, g_herVoice[3] = a_orgasm, g_herVoice[4] = a_muffled;
        logger::info("touch: her SexLab voice - {}", a_medium || a_mild || a_hot ? "set" : "none");
    }

    void Load()
    {
        LoadPpaSounds();
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) return;
        for (int i = 0; i < 4; ++i) g_sl[i] = dh->LookupForm<RE::TESSound>(0x065A31 + std::uint32_t(i), "SexLab.esm");
        for (int n = 0; n < 8; ++n)
            for (int k = 0; k < 3; ++k) g_slVoice[n][k] = dh->LookupForm<RE::TESSound>(0x067546 + std::uint32_t(n * 3 + k), "SexLab.esm");
        logger::info("touch: SexLab's sounds {}, its voices {}", g_sl[0] ? "found" : "not found", g_slVoice[0][0] ? "found" : "not found");
        g_maskRead = false;
    }

    void Ppa(Hole a_hole, bool a_clap, const RE::NiPoint3& a_at, float a_volume)
    {
        const auto& h = g_holes[int(a_hole)];
        const auto& list = a_clap ? h.clap : h.wet;
        if (list.empty()) {   // (no PPA: SexLab's own - sucking in her mouth, squishing in her, the mixed slap for an impact)
            SexLab(a_hole == Hole::kMouth ? SL::kSuck : a_clap ? SL::kMixed : SL::kSquish, a_at, a_volume * 0.8f);
            return;
        }
        PlayFile(Pick(list), a_at, a_volume * (a_clap ? h.clapScale : h.wetScale));
    }

    void SexLab(SL a_which, const RE::NiPoint3& a_at, float a_volume)
    {
        auto* s = g_sl[int(a_which)];
        if (s && s->descriptor) PlayDescriptor(s->descriptor, &a_at, nullptr, a_volume, nullptr);
    }
    void Descriptor(RE::BGSSoundDescriptorForm* a_desc, const RE::NiPoint3& a_at, float a_volume)
    {
        if (a_desc) PlayDescriptor(a_desc, &a_at, nullptr, a_volume, nullptr);
    }

    bool Voice(RE::Actor* a_her, std::string_view a_topic, float a_volume, bool a_interrupt)
    {
        if (!a_her) return false;
        if (VoicePlaying()) {
            if (!a_interrupt) return false;
            g_voice.Stop();
        }
        auto* root = a_her->Get3D(false);
        auto* head = root ? root->GetObjectByName("NPC Head [Head]") : nullptr;
        const int topic = TopicIndex(a_topic);
        if (const int slot = SlotOf(a_her); slot > 0 && topic >= 0) {
            auto* form = IvdtForm(slot, topic);
            if (HasFiles(form)) {
                PlayDescriptor(form, nullptr, head ? head : root, a_volume, &g_voice);
                return g_voice.IsValid();
            }
        }
        // her SexLab voice (or one of SexLab's eight): mild / medium / hot by what is being said, her climax, muffled
        const std::string_view t = a_topic;
        {
            const int w = t == "Orgasm" ? 3 : t.find("Blowjob") != std::string_view::npos ? 4 :
                          t.find("Intense") != std::string_view::npos || t.find("Near") != std::string_view::npos ? 2 :
                          t.find("Soft") != std::string_view::npos || t == "Oh" || t.find("Breathy") != std::string_view::npos ? 0 : 1;
            RE::TESSound* own = g_herVoice[w] ? g_herVoice[w] : g_herVoice[1] ? g_herVoice[1] : g_herVoice[0];
            if (own && own->descriptor) {
                PlayDescriptor(own->descriptor, nullptr, head ? head : root, a_volume, &g_voice);
                return g_voice.IsValid();
            }
        }
        const int              k = t.find("Intense") != std::string_view::npos || t.find("Orgasm") != std::string_view::npos || t.find("Near") != std::string_view::npos ? 0 :
                                   t.find("Soft") != std::string_view::npos || t == "Oh" || t.find("Breathy") != std::string_view::npos                             ? 2 :
                                                                                                                                                                       1;
        auto* s = g_slVoice[a_her->GetFormID() % 8][k];
        if (!s || !s->descriptor) return false;
        PlayDescriptor(s->descriptor, nullptr, head ? head : root, a_volume, &g_voice);
        return g_voice.IsValid();
    }

    bool VoicePlaying() { return g_voice.IsValid() && g_voice.IsPlaying(); }
    void VoiceStop()
    {
        if (g_voice.IsValid()) g_voice.Stop();
    }
    void VoiceReset()
    {
        VoiceStop();
        g_slotFor = 0;
        for (auto& v : g_herVoice) v = nullptr;
    }
}
