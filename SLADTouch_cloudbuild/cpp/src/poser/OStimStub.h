// TKL: SLADTouch is built without OStim's plugin interface. These are only the names the poser's code uses, so it
// compiles unchanged; the interface is never asked for (no ConnectOStim call), so none of this is ever called and
// `threads` stays null.
#pragma once

#include <cstdint>

namespace OStim
{
    struct Node
    {
        virtual const char* getNodeID() = 0;
    };
    struct ThreadActor
    {
        virtual void* getGameActor() = 0;
    };
    struct Thread
    {
        virtual std::int32_t  getThreadID() = 0;
        virtual std::uint32_t getActorCount() = 0;
        virtual ThreadActor*  getActor(std::uint32_t a_index) = 0;
        virtual Node*         getCurrentNode() = 0;
    };
    struct ThreadEventListener
    {
        virtual void listen(Thread* a_thread) = 0;
    };
    struct ThreadInterface
    {
        static constexpr const char* NAME = "Threads";
        virtual std::uint32_t getVersion() = 0;
        virtual ThreadActor*  getActor(void* a_actor) = 0;
        virtual void          registerThreadStartListener(ThreadEventListener*) = 0;
        virtual void          registerNodeChangedListener(ThreadEventListener*) = 0;
        virtual void          registerThreadStopListener(ThreadEventListener*) = 0;
    };
    struct InterfaceMap
    {
        virtual void* queryInterface(const char* a_name) = 0;
    };
    struct InterfaceExchangeMessage
    {
        static constexpr std::uint32_t MESSAGE_TYPE = 0;
        InterfaceMap*                  interfaceMap = nullptr;
    };
}
