// Fabulous Poser 1.1: the frozen scene - who is held still.
//
// The freeze key (with the show key held) stops the animation of everyone in the scene: each actor's animation step
// (ModifyAnimationUpdateData, the engine's own per-actor hook into its animation update, called through the actor's
// table - tools\vcall_scan.cpp shows it for SE 1.5.97 and AE 1.6.1170) gets a time step of 0, so the pose holds where
// it is while everything else - the posing, physics, faces, the world - goes on. The same key lets it play on.
//
// The animation updates may run on the game's worker threads, all at once: the set is a few atomics, written by the main
// thread, read anywhere without a lock. An actor that isn't in the set plays as always.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace SP
{
    class FrozenSet
    {
    public:
        static constexpr int kMax = 16;   // (a scene has a handful of actors)

        // main thread
        bool Add(std::uint32_t a_id)
        {
            if (!a_id || Has(a_id)) return a_id != 0;
            for (auto& s : slots_) {
                std::uint32_t empty = 0;
                if (s.compare_exchange_strong(empty, a_id)) {
                    any_.store(true, std::memory_order_release);
                    return true;
                }
            }
            return false;   // full: that one plays on
        }
        void Remove(std::uint32_t a_id)
        {
            if (!a_id) return;
            bool left = false;
            for (auto& s : slots_) {
                std::uint32_t v = a_id;
                s.compare_exchange_strong(v, 0);
                left |= s.load(std::memory_order_relaxed) != 0;
            }
            if (!left) any_.store(false, std::memory_order_release);
        }
        void Clear()
        {
            any_.store(false, std::memory_order_release);
            for (auto& s : slots_) s.store(0, std::memory_order_relaxed);
        }
        int Count() const
        {
            int n = 0;
            for (auto& s : slots_) n += s.load(std::memory_order_relaxed) != 0;
            return n;
        }
        std::uint32_t Slot(int a_i) const { return a_i >= 0 && a_i < kMax ? slots_[std::size_t(a_i)].load(std::memory_order_relaxed) : 0; }

        // any thread (the animation update): is this actor held still?
        bool Any() const { return any_.load(std::memory_order_acquire); }
        bool Has(std::uint32_t a_id) const
        {
            if (!a_id || !Any()) return false;
            for (auto& s : slots_)
                if (s.load(std::memory_order_relaxed) == a_id) return true;
            return false;
        }

    private:
        std::array<std::atomic<std::uint32_t>, kMax> slots_{};
        std::atomic<bool>                            any_{ false };
    };

    // Every frame (main thread): a freeze holds only while posing is on and the player is in the scene, and only on who
    // is still in it - the player, or an actor a_inScene(id) says is still posable there (not letting go). Returns how
    // many it let go (all of them when the player left or posing went off).
    template <class InScene>
    int SyncFrozen(FrozenSet& a_set, bool a_posingOn, bool a_playerInScene, std::uint32_t a_player, InScene&& a_inScene)
    {
        if (!a_set.Any()) return 0;
        if (!a_posingOn || !a_playerInScene) {
            const int n = a_set.Count();
            a_set.Clear();
            return n;
        }
        int n = 0;
        for (int i = 0; i < FrozenSet::kMax; ++i) {
            const std::uint32_t id = a_set.Slot(i);
            if (!id || id == a_player || a_inScene(id)) continue;
            a_set.Remove(id);
            ++n;
        }
        return n;
    }
}
