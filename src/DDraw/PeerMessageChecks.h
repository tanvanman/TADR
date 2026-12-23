#pragma once

// Tests on what other players' messages say, kept free of the engine so that they can be run
// offline (test/peer_message_checks_test.cpp).

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>

namespace PeerMessage
{
	// One marker message of the whiteboard, as the recorder hands it over: a count, then records.
	// The copy ends in a zero of its own, so a text without one stops at the message's end.
	class MarkerReader
	{
	public:
		static const std::size_t kCapacity = 100;    // DataShare_::FromAllies

		MarkerReader(const char* message, int length)
			: m_length(length < 0 ? 0 : static_cast<std::size_t>(length) < kCapacity ? length : kCapacity),
			  m_at(m_length ? 1 : 0)
		{
			std::memset(m_bytes, 0, sizeof(m_bytes));
			std::memcpy(m_bytes, message, m_length);
		}

		int Count() const { return static_cast<signed char>(m_bytes[0]); }

		// The type of the next record; 0, which no record has, at the message's end.
		char Type() const { return m_at < m_length ? m_bytes[m_at] : 0; }

		// The next `size` bytes, or null if the message has fewer.
		char* Take(std::size_t size)
		{
			if (size > m_length - m_at) return nullptr;
			char* const record = m_bytes + m_at;
			m_at += size;
			return record;
		}

		// The text after the record just taken. Always terminated.
		char* Text() { return m_bytes + m_at; }

	private:
		char        m_bytes[kCapacity + 1];
		std::size_t m_length;
		std::size_t m_at;
	};

	// The reasons a client puts in a reject vote: 1 from the reject prompt, 6 for a timeout.
	inline bool IsRejectReason(char mask) { return mask == 1 || mask == 6; }

	// Whether to reject a player because a peer says his units have been taken. The peer that takes
	// them claims them first, and can only do so once the player has been silent for the engine's
	// dropout time (30 s or more), so this machine will have missed him too.
	inline bool MayRejectAfterTake(bool targetIsLocal, bool senderAnnouncedTake, bool targetWasSilent)
	{
		return !targetIsLocal && senderAnnouncedTake && targetWasSilent;
	}

	// Lets one request through per window. The answers go to everyone, so whoever repeats the
	// request inside the window has the answer already.
	class RepeatWindow
	{
	public:
		bool Allow(std::uint32_t nowMs, std::uint32_t windowMs)
		{
			if (m_used && nowMs - m_last < windowMs) return false;
			m_used = true;
			m_last = nowMs;
			return true;
		}

	private:
		bool          m_used = false;
		std::uint32_t m_last = 0;
	};

	// Verification requests that wait for the next tick. A client sends each player one per game, so
	// one per sender and game is answered.
	class ChallengeBook
	{
	public:
		typedef std::array<char, 32> Nonce;

		void Request(unsigned sender, const char* nonce)
		{
			std::memcpy(m_waiting[sender].data(), nonce, sizeof(Nonce));
		}

		// True when the clock went back: another game has begun.
		bool Tick(int gameTime)
		{
			const bool another = gameTime < m_lastTime;
			if (another) m_answered.clear();
			m_lastTime = gameTime;
			return another;
		}

		// The next request to answer; false when there is none.
		bool Next(unsigned& sender, Nonce& nonce)
		{
			while (!m_waiting.empty())
			{
				const auto first = m_waiting.begin();
				sender = first->first;
				nonce = first->second;
				m_waiting.erase(first);
				if (m_answered.insert(sender).second) return true;
			}
			return false;
		}

		template <class Predicate> void DropIf(Predicate gone)
		{
			for (auto it = m_waiting.begin(); it != m_waiting.end(); )
				if (gone(it->first)) it = m_waiting.erase(it); else ++it;
		}

		void DropAll() { m_waiting.clear(); }
		std::size_t Waiting() const { return m_waiting.size(); }

	private:
		std::map<unsigned, Nonce> m_waiting;
		std::set<unsigned>        m_answered;
		int                       m_lastTime = 0;
	};
}
