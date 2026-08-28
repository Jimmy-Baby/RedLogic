#include "RedLogicCore/SimulationEvent.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace RedLogic
{
    EventSequence DeterministicEventQueue::Push(SimulationEvent event)
    {
        if (SequenceExhausted_)
        {
            throw std::overflow_error("Simulation event sequence exhausted");
        }

        event.Sequence = NextSequence_;

        if (NextSequence_ == std::numeric_limits<EventSequence>::max())
        {
            SequenceExhausted_ = true;
        }
        else
        {
            ++NextSequence_;
        }

        const EventSequence assignedSequence = event.Sequence;
        Heap_.push_back(std::move(event));
        std::push_heap(Heap_.begin(), Heap_.end(), LaterEvent {});

        return assignedSequence;
    }

    const SimulationEvent* DeterministicEventQueue::Peek() const noexcept
    {
        if (Heap_.empty())
        {
            return nullptr;
        }

        return &Heap_.front();
    }

    std::optional<SimulationEvent> DeterministicEventQueue::Pop()
    {
        if (Heap_.empty())
        {
            return std::nullopt;
        }

        std::pop_heap(Heap_.begin(), Heap_.end(), LaterEvent {});
        SimulationEvent event = std::move(Heap_.back());
        Heap_.pop_back();

        return event;
    }

    bool DeterministicEventQueue::Empty() const noexcept
    {
        return Heap_.empty();
    }

    std::size_t DeterministicEventQueue::Size() const noexcept
    {
        return Heap_.size();
    }

    void DeterministicEventQueue::Clear() noexcept
    {
        Heap_.clear();
        NextSequence_ = 1;
        SequenceExhausted_ = false;
    }

    bool DeterministicEventQueue::LaterEvent::operator()(const SimulationEvent& left,
        const SimulationEvent& right) const noexcept
    {
        if (left.ScheduledTick != right.ScheduledTick)
        {
            return left.ScheduledTick > right.ScheduledTick;
        }

        return left.Sequence > right.Sequence;
    }
}
