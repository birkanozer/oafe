#pragma once

#include <cstddef>
#include <cstdint>

// TLS allocation failures per calling task (net/TlsMem): an HTTPS session asks for its own task's count, so a failure in
// another task meanwhile (the WiFi supplicant, a parallel session) is not blamed on it ("tlsmem" vs "net"). The total
// stays for the console. Task ids are opaque (a FreeRTOS task handle on the Link); 0 is not a task. Not thread-safe:
// the caller holds a lock.
namespace bridge
{
class TlsFails
{
  public:
    static constexpr size_t kSlots = 8;  // tasks that ever failed an allocation; the least recent one makes room

    void note(uintptr_t task)
    {
        ++total_;
        ++clock_;
        Slot *use = &s_[0];
        for (Slot &s : s_)
        {
            if (s.task == task)
            {
                use = &s;
                break;
            }
            if (s.task == 0 ? use->task != 0 : (use->task != 0 && s.stamp < use->stamp))
                use = &s;  // an empty slot first, else the least recently noted
        }
        if (use->task != task)
            *use = Slot{task, 0, 0};
        ++use->n;
        use->stamp = clock_;
    }

    uint32_t of(uintptr_t task) const
    {
        for (const Slot &s : s_)
            if (s.task == task && task != 0)
                return s.n;
        return 0;
    }

    uint32_t total() const { return total_; }

  private:
    struct Slot
    {
        uintptr_t task;
        uint32_t n;
        uint32_t stamp;
    };
    Slot s_[kSlots]{};
    uint32_t total_ = 0;
    uint32_t clock_ = 0;
};
}  // namespace bridge
