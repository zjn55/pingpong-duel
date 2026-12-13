#pragma once
// ===========================================================================
// net/NetNull.h —— 离线桩：联机被编译掉或没开局时用的空会话
//
// 作用只有一个：让上层永远有个非空指针可以调，不用到处写 if (net != NULL)。
// 所有函数都是空实现，任何输入都发不出去、也收不进来。
// ===========================================================================

#include "INetSession.h"

class NetNull : public INetSession
{
public:
	void update() {}
	bool ready() const { return false; }
	int  localSide() const { return 0; }
	void submit(uint32_t, const NetInput&, uint32_t, uint32_t) {}
	bool remoteInput(uint32_t, NetInput& out, uint32_t& hash)
	{
		out.mx = 0; out.mz = 0; out.serve = 0; out.swing = 0;
		hash = 0;
		return false;
	}
	void sendBegin() {}
	bool polledBegin() { return false; }
	void close() {}
	int  statusCode() const { return 0; }
};