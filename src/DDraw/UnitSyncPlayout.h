#pragma once

// When a message that came over the network is taken in, so that a sender's unit state messages (0x2C), each a step of
// all his units, are taken in evenly. See UnitSyncPace.h. Without the engine, so that test/unit_sync_playout_test.cpp can run it.

#include <algorithm>
#include <cstddef>
#include <deque>
#include <utility>
#include <vector>

#include "LeBytes.h"

namespace UnitPlayout
{
	// The tick of ours in which a sender's tick is played. His ticks do not come evenly. All are held back until nearly the
	// latest of them would have come, and so are played one a tick. A recording's may wait longer: nobody plays against it.
	class Clock
	{
	public:
		enum
		{
			kWindow = 128,          // his ticks looked back on: about four seconds
			kLateOnes = 2,          // of those, how many may come too late
			kQuiet = 64,            // so many in a row want less before a tick of waiting is given up,
			kQuietAgain = 16,       // and so many more before the next
			kMostHeld = 8,          // ticks a message may wait beyond the soonest one: older versions send six at a time.
			kSoon = 8,              // The soonest of the last ticks in which any came: his game may have stood still, and go on behind
			kMostHeldRecorded = 30, // a replayer sends as many together as the speed asks for, on top of how they once came
			kNewStart = 60,         // so far off, he has skipped or stopped: begin again
		};

		explicit Clock(bool recorded = false) : m_mostHeld(recorded ? kMostHeldRecorded : kMostHeld), m_lateOnes(recorded ? 0 : kLateOnes) {}

		int Due(int ours, int theirs)
		{
			const long long late = static_cast<long long>(ours) - theirs;
			if (m_late.empty() || late - m_hold > kNewStart || m_hold - late > kNewStart)
			{
				m_late.clear();
				m_hold = late + 1;
				m_quiet = 0;
			}
			m_late.push_back({ ours, late });
			if (m_late.size() > kWindow)
				m_late.pop_front();

			std::vector<long long> sorted;
			long long soonest = late;
			int came = 0, last = ours;
			for (size_t i = m_late.size(); i-- > 0; )
			{
				sorted.push_back(m_late[i].late);
				came += m_late[i].ours != last;
				last = m_late[i].ours;
				if (came < kSoon)
					soonest = (std::min)(soonest, m_late[i].late);
			}
			std::sort(sorted.begin(), sorted.end());
			const size_t tooLate = sorted.size() * m_lateOnes / kWindow;
			const long long most = soonest + m_mostHeld;
			const long long wanted = (std::min)(sorted[sorted.size() - 1 - tooLate], most);
			m_hold = (std::max)(m_hold, wanted);
			m_quiet = wanted < m_hold ? m_quiet + 1 : 0;
			if (m_quiet > kQuiet)
			{
				--m_hold;
				m_quiet = kQuiet - kQuietAgain;
			}
			m_hold = (std::min)(m_hold, most);
			return ours + static_cast<int>(m_hold - late);
		}

	private:
		struct Came { int ours; long long late; };      // late: ours less his
		int m_mostHeld, m_lateOnes;
		std::deque<Came> m_late;
		long long m_hold = 0;
		int m_quiet = 0;
	};

	struct Message
	{
		unsigned to;
		std::vector<unsigned char> bytes;
		int due;
		bool step;                          // a 0x2C
	};

	// One sender's messages, in the order they came.
	class Queue
	{
	public:
		enum { kCatchUp = 2 };              // steps a tick while behind, more only when far behind

		explicit Queue(bool recorded = false) : m_clock(recorded) {}

		void Add(int ours, unsigned to, const unsigned char* bytes, size_t size)
		{
			Message m;
			m.to = to;
			m.bytes.assign(bytes, bytes + size);
			m.step = size >= 7 && bytes[0] == 0x2C;
			m.due = m_messages.empty() ? ours : m_messages.back().due;
			if (m.step)
			{
				const int theirs = static_cast<int>(LeBytes::Read32(bytes + 3));
				m.due = (std::max)(m.due, m_clock.Due(ours, theirs));
				++m_steps;
			}
			m_messages.push_back(std::move(m));
		}

		// The message to take in now, or null. `all`: whatever is there.
		const Message* Next(int ours, bool all)
		{
			if (m_messages.empty())
				return nullptr;
			if (ours != m_tick)
			{
				m_tick = ours;
				m_left = (std::max)(static_cast<int>(kCatchUp), m_steps / 4);
			}
			const Message& m = m_messages.front();
			if (!all && (m.due > ours || (m.step && m_left <= 0)))
				return nullptr;
			return &m;
		}

		void Pop()
		{
			if (m_messages.front().step)
			{
				--m_steps;
				--m_left;
			}
			m_messages.pop_front();
		}

		// What is here is due by now.
		void Release(int ours)
		{
			for (Message& m : m_messages)
				m.due = (std::min)(m.due, ours);
			m_left = m_steps;
			m_tick = ours;
		}

		bool Empty() const { return m_messages.empty(); }

	private:
		std::deque<Message> m_messages;
		Clock m_clock;
		int m_steps = 0, m_tick = -1, m_left = 0;
	};
}
