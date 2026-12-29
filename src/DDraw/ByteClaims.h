#pragma once

// Which bytes of a file something has been found at, so that no two things are taken from the same ones: the
// engine turns offsets into pointers in place, and two things in one place would break each other. No engine
// or Windows dependency, so that the offline tests (test/*_file_test.cpp) use it too.
//
// Escalation has picture files of 200 MB and more, nearly all of it pixels that nothing here takes: the marks
// are kept by the page, and only for the pages something is taken in.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

class ByteClaims
{
public:
	enum : std::uint8_t { kFree, kTaken };

	explicit ByteClaims(std::size_t size) : m_size(size), m_pages(size / kPage + 1) {}

	bool Inside(std::uint64_t at, std::uint64_t length) const { return at <= m_size && length <= m_size - at; }

	// Inside, and none of it taken.
	bool Free(std::uint64_t at, std::uint64_t length) const
	{
		if (!Inside(at, length))
			return false;
		return ByPage(at, length, [this](std::size_t page, std::size_t from, std::size_t count)
		{
			const std::uint8_t* const marks = m_pages[page].get();
			return !marks || std::all_of(marks + from, marks + from + count, [](std::uint8_t mark) { return mark == kFree; });
		});
	}

	// Free, and then taken; its first byte marked `start`, which the caller may look for with Mark().
	bool Take(std::uint64_t at, std::uint64_t length, std::uint8_t start = kTaken)
	{
		if (!Free(at, length))
			return false;
		ByPage(at, length, [this](std::size_t page, std::size_t from, std::size_t count)
		{
			if (!m_pages[page])
				m_pages[page] = std::make_unique<std::uint8_t[]>(kPage);
			std::memset(&m_pages[page][from], kTaken, count);
			return true;
		});
		if (length)
			m_pages[static_cast<std::size_t>(at) / kPage][static_cast<std::size_t>(at) % kPage] = start;
		return true;
	}

	std::uint8_t Mark(std::uint64_t at) const
	{
		const std::uint8_t* const page = m_pages[static_cast<std::size_t>(at) / kPage].get();
		return page ? page[static_cast<std::size_t>(at) % kPage] : static_cast<std::uint8_t>(kFree);
	}

private:
	static constexpr std::size_t kPage = 4096;

	// each(page, from where in it, how many bytes), until it gives false.
	template <class Each> static bool ByPage(std::uint64_t at, std::uint64_t length, Each each)
	{
		for (std::size_t from = static_cast<std::size_t>(at), left = static_cast<std::size_t>(length); left; )
		{
			const std::size_t here = (std::min)(left, kPage - from % kPage);
			if (!each(from / kPage, from % kPage, here))
				return false;
			from += here;
			left -= here;
		}
		return true;
	}

	const std::size_t m_size;
	std::vector<std::unique_ptr<std::uint8_t[]>> m_pages;     // null: nothing taken in it
};
