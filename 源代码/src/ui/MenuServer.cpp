// ===========================================================================
// ui/MenuServer.cpp —— 菜单·服务器联机页：服务器地址 / 房间号的自动读取与校验
//
// 只做纯字符串 / 文件 / 剪贴板解析（不画界面、不点击）：
//   · 地址合法性与提取（host:port、编号片段）
//   · 地址自动刷新：环境变量 PINGPONG_SERVER_ADDR → server_addr.txt → 剪贴板
// 状态（srvAddr / srvCode / srvAddrTouched ...）定义在 ui/Menu.cpp，经 MenuInternal.h 共享
// ===========================================================================
#include "MenuInternal.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

// ---------------------------------------------------------------------------
// 服务器地址自动读取
// 地址来源优先级：环境变量 PINGPONG_SERVER_ADDR → exe 同目录 server_addr.txt
//                  → 当前目录 server_addr.txt → 剪贴板里的 host:port
// 一键开房脚本拿到 cpolar 公网地址后会写进 server_addr.txt；客机把房主发来的
// 地址（可以连房间号一起）复制到剪贴板，打开服务器联机页也会自动填好。
// ---------------------------------------------------------------------------
bool srvHostChar(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
		|| c == '.' || c == '-' || c == '_';
}
// 参数：s —— const char*，待检查的 host:port
// 返回：bool，true = 主机部分合法且端口在 1~65535 之间
bool srvAddrValid(const char* s)
{
	if (s == NULL || s[0] == '\0') return false;
	const char* colon = strrchr(s, ':');
	if (colon == NULL || colon == s || colon[1] == '\0') return false;
	for (const char* p = s; p < colon; ++p) {
		if (!srvHostChar(*p)) return false;
	}
	int port = 0, digits = 0;
	for (const char* p = colon + 1; *p != '\0'; ++p) {
		if (*p < '0' || *p > '9') return false;
		if (++digits > 5) return false;
		port = port * 10 + (*p - '0');
	}
	return digits > 0 && port >= 1 && port <= 65535;
}
// 从一段文字里找出第一个形如 host:port 的地址片段
// 参数：text —— const char*，文件内容 / 剪贴板文字
//       out  —— char*，找到后写进这里；cap —— int，out 缓冲区大小
// 返回：bool，true = 找到了合法地址
bool srvExtractAddr(const char* text, char* out, int cap)
{
	if (text == NULL || out == NULL || cap < 8) return false;
	for (const char* p = text; *p != '\0'; ++p) {
		if (!srvHostChar(*p)) continue;
		if (p > text && srvHostChar(p[-1])) continue;	// 从一段主机名的开头找起
		const char* q = p;
		bool hasDot = false;
		while (*q != '\0' && srvHostChar(*q) && (q - p) < 63) {
			if (*q == '.') hasDot = true;
			++q;
		}
		if (q == p || *q != ':' || !hasDot) continue;
		const char* d = q + 1;
		int digits = 0, port = 0;
		while (*d >= '0' && *d <= '9' && digits < 6) {
			port = port * 10 + (*d - '0');
			++digits;
			++d;
		}
		if (digits < 1 || digits > 5 || port < 1 || port > 65535) continue;
		if (*d != '\0' && (srvHostChar(*d) || *d == ':')) continue;
		int len = (int)(d - p);
		if (len >= cap) continue;
		memcpy(out, p, (size_t)len);
		out[len] = '\0';
		return true;
	}
	return false;
}
// 从剪贴板文字里找 6 位房间号（形如「房间号：ABC234」或整段文字就只有 6 位字母数字）
// 参数：text —— const char*，剪贴板文字；out —— char*，输出；cap —— int，out 大小
// 返回：bool，true = 找到了
bool srvExtractCode(const char* text, char* out, int cap)
{
	if (text == NULL || out == NULL || cap < 7) return false;
	const char* key = "\xE6\x88\xBF\xE9\x97\xB4\xE5\x8F\xB7";	// UTF-8「房间号」
	const char* p = strstr(text, key);
	if (p != NULL) {
		p += strlen(key);
		for (int k = 0; k < 16 && *p != '\0'; ++k) {
			bool alnum = (*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z');
			if (alnum) break;
			++p;
		}
	}
	else {
		// 不是「房间号：xxxx」的整段输入时，只接受整段恰好 6 位字母数字
		const char* s = text;
		while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
		size_t n = strlen(s);
		while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) --n;
		if (n != 6) return false;
		p = s;
	}
	char tmp[8];
	int n = 0;
	while (n < 6 && *p != '\0') {
		char c = *p;
		if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
		bool alnum = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z');
		if (!alnum) break;
		tmp[n++] = c;
		++p;
	}
	if (n != 6) return false;
	if (*p != '\0') {
		char c = *p;
		if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return false;
	}
	memcpy(out, tmp, 6);
	out[6] = '\0';
	return true;
}
// 读一个文本文件里的服务器地址
bool srvReadAddrFile(const char* path, char* out, int cap)
{
#ifdef _WIN32
	wchar_t wpath[MAX_PATH * 2];
	MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, MAX_PATH * 2);
	FILE* f = _wfopen(wpath, L"rb");
#else
	FILE* f = fopen(path, "rb");
#endif
	if (f == NULL) return false;
	char buf[1024];
	size_t n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = '\0';
	return srvExtractAddr(buf, out, cap);
}
// 取当前 exe 所在目录（Windows 下用 GetModuleFileNameA；其它平台退回当前目录）
void srvExeDir(char* out, int cap)
{
#ifdef _WIN32
	wchar_t wpath[MAX_PATH * 2];
	DWORD n = GetModuleFileNameW(NULL, wpath, MAX_PATH * 2);
	if (n > 0 && n < MAX_PATH * 2) {
		wpath[n] = L'\0';
		wchar_t* slash = wcsrchr(wpath, L'\\');
		if (slash != NULL) {
			*slash = L'\0';
			WideCharToMultiByte(CP_UTF8, 0, wpath, -1, out, cap, NULL, NULL);
			return;
		}
	}
#endif
	snprintf(out, (size_t)cap, ".");
}
// 自动刷新服务器地址（以及空着时的房间号）
// 参数：readClipboard —— bool，true = 本地文件都没有时读剪贴板
//       forceAddr —— bool，true = 即使玩家手动改过/正在编辑，也强制用读取结果覆盖（仅点「刷新」且地址为空时用）
void srvAutoRefresh(bool readClipboard, bool forceAddr)
{
	char found[64] = "";
	const char* env = getenv("PINGPONG_SERVER_ADDR");
	if (env != NULL && srvAddrValid(env)) {
		snprintf(found, sizeof(found), "%s", env);
	}
	if (found[0] == '\0') {
		char dir[512];
		srvExeDir(dir, (int)sizeof(dir));
		char path[640];
		snprintf(path, sizeof(path), "%s/server_addr.txt", dir);
		if (!srvReadAddrFile(path, found, (int)sizeof(found))) {
			srvReadAddrFile("server_addr.txt", found, (int)sizeof(found));
		}
	}

	const char* clip = NULL;
	if (readClipboard && gWindow != NULL) clip = glfwGetClipboardString(gWindow);
	if (found[0] == '\0' && clip != NULL) srvExtractAddr(clip, found, (int)sizeof(found));

	// 玩家手动输入 / 正在编辑地址框时，别让后台自动读取把字覆盖掉
	bool canFillAddr = forceAddr || (!srvAddrTouched && srvFocus != 0);
	if (found[0] != '\0' && canFillAddr && strcmp(found, srvAddr) != 0) {
		snprintf(srvAddr, sizeof(srvAddr), "%s", found);
		srvFresh[0] = false;
		std::cout << "[服务器联机] 已自动读取服务器地址：" << srvAddr << std::endl;
	}
	if (clip != NULL && srvCode[0] == '\0') {
		char code[8];
		if (srvExtractCode(clip, code, (int)sizeof(code))) {
			snprintf(srvCode, sizeof(srvCode), "%s", code);
			srvFresh[1] = false;
			srvCodeBad = false;
		}
	}
}
