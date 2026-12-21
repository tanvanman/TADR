#pragma once

#include <memory>
#include <vector>

class SingleHook;

class GameTickHook
{
public:
	// Create and Get the instance
	static GameTickHook* GetInstance();
	static GameTickHook* GetExistingInstance() { return m_instance.get(); }
	const SingleHook* Hook() const { return m_hooks.empty() ? nullptr : m_hooks[0].get(); }
	~GameTickHook();

	void addCallback(void (*)(int));
	const std::vector<void (*)(int)> & getCallbacks();

private:
	GameTickHook();

	static std::unique_ptr<GameTickHook> m_instance;
	std::vector<std::shared_ptr<SingleHook> > m_hooks;
	std::vector<void (*)(int)> m_callbacks;
};
