#pragma once

// What a guard has logged, by file: the engine reads many files again and again, and each damaged one is told
// of the first time only.

#include <set>
#include <string>

class TellOnce
{
public:
	// True the first time `key` is given.
	bool First(const std::string& key) { return m_told.insert(key).second; }

private:
	std::set<std::string> m_told;
};
